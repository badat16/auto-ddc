#pragma once

#include "camera_sensor.h"
#include "config.h"
#include "ddc_controller.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct EngineSnapshot {
    bool running = false;
    bool paused = false;
    bool displayOff = false;
    bool cameraOpen = false;
    bool hasReading = false;
    bool hasExposure = false;
    long exposureEv = 0;
    double rawLumaPercent = 0.0;
    double rawAmbientPercent = 0.0;
    double smoothedAmbientPercent = 0.0;
    int targetBrightness = 50;
    int appliedBrightness = -1;
    double targetNits = 0.0;
    int monitorCount = 0;
    std::wstring monitorSummary;
    std::vector<MonitorStatus> monitorStatuses;
    std::wstring cameraFormatInfo;
    EngineStatusCode statusCode = EngineStatusCode::Initializing;
};

class BrightnessEngine {
public:
    BrightnessEngine();
    ~BrightnessEngine();

    BrightnessEngine(const BrightnessEngine&) = delete;
    BrightnessEngine& operator=(const BrightnessEngine&) = delete;

    void Start(const AppConfig& initialCfg);
    void Stop();

    void UpdateConfig(const AppConfig& cfg);
    void SetPaused(bool paused);
    void SetDisplayOff(bool off);
    void ForceApplyNow();
    void RequestRefreshDevices();

    EngineSnapshot GetSnapshot();
    std::vector<CameraDeviceInfo> GetCameraList();

private:
    void WorkerLoop();
    int MapAmbientToBrightness(double ambientPercent, const AppConfig& cfg) const;

    DdcController ddc_;
    CameraLightSensor camera_;

    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable cv_;

    bool stopRequested_ = false;
    bool forceApplyRequested_ = false;
    bool refreshDevicesRequested_ = false;
    bool displayOff_ = false;
    bool cameraChanged_ = false;

    AppConfig config_;
    EngineSnapshot snapshot_;
    std::vector<CameraDeviceInfo> cameras_;
};
