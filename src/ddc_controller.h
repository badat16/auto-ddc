#pragma once

#include "config.h"

#include <windows.h>
#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>

#include <mutex>
#include <string>
#include <vector>

struct MonitorStatus {
    std::wstring key;         // e.g. L"DISPLAY1"
    std::wstring name;        // EDID friendly name, e.g. L"DELL U2723QE"
    bool isPrimary = false;
    int currentPercent = -1;  // Last applied/read DDC % (0..100)
};

class DdcController {
public:
    DdcController() = default;
    ~DdcController();

    DdcController(const DdcController&) = delete;
    DdcController& operator=(const DdcController&) = delete;

    // Re-enumerate all physical monitors and probe DDC/CI brightness support.
    int RefreshMonitors();

    // Apply brightness across all DDC/CI monitors.
    // When cfg.syncByNits is true, refPercent (0..100) maps onto [refMinNits, refMaxNits]
    // where refMaxNits is the brightest monitor's maxNits (e.g. 350 nit ceiling),
    // and each monitor receives the exact DDC% needed to match that physical luminance.
    int SetAllBrightnessMatched(int refPercent, const AppConfig& cfg, bool force = false, double* outTargetNits = nullptr);

    // Get current average brightness (0..100%) across supported monitors, or -1 if none.
    int GetCurrentAverageBrightness();

    // Snapshot of all detected DDC/CI monitors for UI display.
    std::vector<MonitorStatus> GetMonitorStatuses();

    // Summary string of detected DDC/CI monitors.
    std::wstring GetMonitorSummary();

    int GetSupportedCount();

private:
    struct InternalMonitor {
        HANDLE handle = nullptr;
        std::wstring key;
        std::wstring name;
        bool isPrimary = false;
        DWORD minVal = 0;
        DWORD maxVal = 100;
        int lastAppliedPercent = -1;
        bool supported = false;
    };

    void ClearMonitorsLocked();
    void EnumerateLocked();
    static int ComputeMonitorPercent(int refPercent, double targetNits, const MonitorCalibration& cal, bool syncByNits);

    std::mutex mutex_;
    std::vector<InternalMonitor> monitors_;
};
