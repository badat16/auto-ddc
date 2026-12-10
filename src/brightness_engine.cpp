#include "brightness_engine.h"

#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <cmath>

BrightnessEngine::BrightnessEngine() = default;

BrightnessEngine::~BrightnessEngine() {
    Stop();
}

void BrightnessEngine::Start(const AppConfig& initialCfg) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (worker_.joinable()) return;
        config_ = initialCfg;
        stopRequested_ = false;
        refreshDevicesRequested_ = true;
        snapshot_.running = true;
        snapshot_.paused = initialCfg.paused;
    }
    worker_ = std::thread(&BrightnessEngine::WorkerLoop, this);
}

void BrightnessEngine::Stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopRequested_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot_.running = false;
}

void BrightnessEngine::UpdateConfig(const AppConfig& cfg) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cfg.cameraSymbolicLink != config_.cameraSymbolicLink) {
            cameraChanged_ = true;
        }
        config_ = cfg;
        snapshot_.paused = cfg.paused;
    }
    cv_.notify_all();
}

void BrightnessEngine::SetPaused(bool paused) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        config_.paused = paused;
        snapshot_.paused = paused;
    }
    cv_.notify_all();
}

void BrightnessEngine::SetDisplayOff(bool off) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        displayOff_ = off;
        snapshot_.displayOff = off;
    }
    cv_.notify_all();
}

void BrightnessEngine::ForceApplyNow() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        forceApplyRequested_ = true;
    }
    cv_.notify_all();
}

void BrightnessEngine::RequestRefreshDevices() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        refreshDevicesRequested_ = true;
    }
    cv_.notify_all();
}

EngineSnapshot BrightnessEngine::GetSnapshot() {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

std::vector<CameraDeviceInfo> BrightnessEngine::GetCameraList() {
    std::lock_guard<std::mutex> lock(mutex_);
    return cameras_;
}

int BrightnessEngine::MapAmbientToBrightness(double ambientPercent, const AppConfig& cfg) const {
    double x = std::clamp(ambientPercent / 100.0, 0.0, 1.0);
    // Gentle perceptual curve (gamma 0.78) so low-light changes feel natural to human eyes.
    double curved = std::pow(x, 0.78);

    double minB = static_cast<double>(cfg.minBrightness);
    double maxB = static_cast<double>(std::max(cfg.minBrightness, cfg.maxBrightness));
    double target = minB + curved * (maxB - minB) + static_cast<double>(cfg.brightnessOffset);

    return std::clamp(static_cast<int>(std::lround(target)), cfg.minBrightness, std::max(cfg.minBrightness, cfg.maxBrightness));
}

void BrightnessEngine::WorkerLoop() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    camera_.InitMF();

    bool hasSmoothed = false;
    double smoothedAmbient = 50.0;
    int lastApplied = -1;

    while (true) {
        AppConfig cfg;
        bool doRefresh = false;
        bool doForce = false;
        bool doCamChange = false;
        bool isPaused = false;
        bool isDisplayOff = false;

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopRequested_) break;
            cfg = config_;
            doRefresh = refreshDevicesRequested_;
            refreshDevicesRequested_ = false;
            doForce = forceApplyRequested_;
            forceApplyRequested_ = false;
            doCamChange = cameraChanged_;
            cameraChanged_ = false;
            isPaused = cfg.paused;
            isDisplayOff = displayOff_;
        }

        // Handle device refresh (monitors + camera list)
        if (doRefresh) {
            int monCount = ddc_.RefreshMonitors();
            int curB = ddc_.GetCurrentAverageBrightness();
            std::wstring summary = ddc_.GetMonitorSummary();
            auto statuses = ddc_.GetMonitorStatuses();
            auto camList = CameraLightSensor::EnumerateCameras();

            if (curB >= 0 && lastApplied < 0) {
                lastApplied = curB;
            }

            {
                std::lock_guard<std::mutex> lock(mutex_);
                cameras_ = std::move(camList);
                snapshot_.monitorCount = monCount;
                snapshot_.monitorSummary = std::move(summary);
                snapshot_.monitorStatuses = std::move(statuses);
                if (snapshot_.appliedBrightness < 0 && curB >= 0) {
                    snapshot_.appliedBrightness = curB;
                }
            }

            if (camera_.IsOpen()) {
                camera_.Close();
            }
        }

        // If paused or display is off, release camera so LED turns off and CPU/RAM drop to zero.
        if (isPaused || isDisplayOff) {
            if (camera_.IsOpen()) {
                camera_.Close();
            }
            {
                std::lock_guard<std::mutex> lock(mutex_);
                snapshot_.cameraOpen = false;
                snapshot_.cameraFormatInfo.clear();
                snapshot_.statusText = isDisplayOff ? L"Màn hình đang tắt (chờ)" : L"Đang tạm dừng";
            }

            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [&]() {
                return stopRequested_ || refreshDevicesRequested_ ||
                       (!config_.paused && !displayOff_);
            });
            continue;
        }

        if (doCamChange && camera_.IsOpen()) {
            camera_.Close();
            hasSmoothed = false;
        }

        // Ensure camera is open
        if (!camera_.IsOpen()) {
            if (!camera_.Open(cfg.cameraSymbolicLink)) {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    snapshot_.cameraOpen = false;
                    snapshot_.cameraFormatInfo.clear();
                    snapshot_.statusText = L"Không mở được camera (đang bận hoặc chưa cắm) — thử lại sau 4s";
                }
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait_for(lock, std::chrono::seconds(4), [&]() {
                    return stopRequested_ || refreshDevicesRequested_ || cameraChanged_ || config_.paused || displayOff_;
                });
                continue;
            } else {
                std::lock_guard<std::mutex> lock(mutex_);
                snapshot_.cameraOpen = true;
                snapshot_.cameraFormatInfo = camera_.GetActiveFormatInfo();
            }
        }

        // Read one live ambient light sample
        AmbientReading reading = camera_.ReadSample(cfg.useExposureComp);
        if (!reading.valid) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                snapshot_.cameraOpen = camera_.IsOpen();
                snapshot_.statusText = reading.statusText;
            }
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, std::chrono::seconds(3), [&]() {
                return stopRequested_ || refreshDevicesRequested_ || cameraChanged_ || config_.paused || displayOff_;
            });
            continue;
        }

        // Exponential Moving Average (EMA) smoothing
        // smoothingPercent: 10 (fast) .. 95 (very smooth)
        double alpha = 1.0 - (static_cast<double>(cfg.smoothingPercent) / 100.0);
        alpha = std::clamp(alpha, 0.05, 0.90);

        if (!hasSmoothed || doForce) {
            smoothedAmbient = reading.ambientPercent;
            hasSmoothed = true;
        } else {
            smoothedAmbient = alpha * reading.ambientPercent + (1.0 - alpha) * smoothedAmbient;
        }

        int targetBrightness = MapAmbientToBrightness(smoothedAmbient, cfg);
        int currentApplied = (lastApplied >= 0) ? lastApplied : ddc_.GetCurrentAverageBrightness();
        if (currentApplied < 0) currentApplied = targetBrightness;

        int diff = targetBrightness - currentApplied;
        bool shouldApply = doForce || (std::abs(diff) >= cfg.deadbandPercent) || (lastApplied < 0);

        double appliedNits = 0.0;
        if (shouldApply && ddc_.GetSupportedCount() > 0) {
            int nextBrightness = targetBrightness;
            if (!doForce && lastApplied >= 0 && std::abs(diff) > 5) {
                // Smooth step towards target to avoid jarring jumps
                int step = std::max(2, std::abs(diff) / 3);
                step = std::min(step, 8);
                nextBrightness = currentApplied + ((diff > 0) ? step : -step);
            }

            if (ddc_.SetAllBrightnessMatched(nextBrightness, cfg, doForce, &appliedNits) > 0) {
                lastApplied = nextBrightness;
            }
        }

        auto statuses = ddc_.GetMonitorStatuses();
        std::wstring summary = ddc_.GetMonitorSummary();

        {
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot_.hasReading = true;
            snapshot_.hasExposure = reading.hasExposure;
            snapshot_.exposureEv = reading.exposureEv;
            snapshot_.rawLumaPercent = reading.rawLumaPercent;
            snapshot_.rawAmbientPercent = reading.ambientPercent;
            snapshot_.smoothedAmbientPercent = smoothedAmbient;
            snapshot_.targetBrightness = targetBrightness;
            snapshot_.appliedBrightness = (lastApplied >= 0) ? lastApplied : snapshot_.appliedBrightness;
            if (appliedNits > 0.0) {
                snapshot_.targetNits = appliedNits;
            }
            snapshot_.monitorSummary = std::move(summary);
            snapshot_.monitorStatuses = std::move(statuses);
            snapshot_.cameraOpen = true;
            snapshot_.statusText = (ddc_.GetSupportedCount() > 0)
                ? L"Đang hoạt động"
                : L"Đang đo ánh sáng (chưa có màn hình DDC/CI)";
        }

        // Sleep until next sample (or shorter ramp interval if still stepping toward target).
        int waitMs = cfg.sampleIntervalMs;
        if (lastApplied >= 0 && std::abs(targetBrightness - lastApplied) >= cfg.deadbandPercent && ddc_.GetSupportedCount() > 0) {
            waitMs = std::min(waitMs, 350);
        }

        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait_for(lock, std::chrono::milliseconds(waitMs), [&]() {
            return stopRequested_ || forceApplyRequested_ || refreshDevicesRequested_ ||
                   cameraChanged_ || config_.paused || displayOff_;
        });
    }

    camera_.Close();
    camera_.ShutdownMF();
    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
}
