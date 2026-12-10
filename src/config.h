#pragma once

#include "i18n.h"

#include <string>
#include <vector>

struct MonitorCalibration {
    std::wstring key;       // Stable key, e.g. L"DISPLAY1"
    int maxNits = 350;      // 80..1500 nits (at 100% DDC)
    int minNits = 35;       // 0..200 nits (at 0% DDC)
    int offsetPercent = 0;  // -25..+25% fine visual offset
};

struct AppConfig {
    int minBrightness = 10;          // 0..100
    int maxBrightness = 100;         // 0..100
    int brightnessOffset = 0;        // -30..30
    int sampleIntervalMs = 1500;     // 500..10000 ms
    int smoothingPercent = 65;       // 10..95 (higher = smoother/slower)
    int deadbandPercent = 3;         // 1..15 (hysteresis threshold)
    bool useExposureComp = true;     // Compensate for webcam auto-exposure
    bool syncByNits = true;          // Match physical luminance (nits) across monitors
    bool startMinimized = false;     // Start hidden in system tray
    bool startWithWindows = false;   // HKCU\...\Run entry
    bool paused = false;             // Start paused or active
    AppLanguage language = AppLanguage::En; // Default: English
    std::wstring cameraSymbolicLink; // Empty = first available camera
    std::vector<MonitorCalibration> monitors;

    MonitorCalibration GetOrDefaultMonitor(const std::wstring& key, bool isPrimary) const;
    void SetMonitorCalibration(const MonitorCalibration& cal);
};

class ConfigManager {
public:
    static std::wstring GetConfigPath();
    static AppConfig Load();
    static void Save(const AppConfig& cfg);

    static bool IsAutoStartEnabled();
    static bool SetAutoStart(bool enable);
};
