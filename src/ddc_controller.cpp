#include "ddc_controller.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace {

// Query Windows DisplayConfig to map GDI device name (e.g. "\\.\DISPLAY1")
// to the real EDID monitor model name (e.g. "DELL U2723QE").
std::map<std::wstring, std::wstring> BuildEdidFriendlyNameMap() {
    std::map<std::wstring, std::wstring> result;

    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || pathCount == 0) {
        return result;
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS) {
        return result;
    }

    for (UINT32 i = 0; i < pathCount; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME srcName = {};
        srcName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        srcName.header.size = sizeof(srcName);
        srcName.header.adapterId = paths[i].sourceInfo.adapterId;
        srcName.header.id = paths[i].sourceInfo.id;

        if (DisplayConfigGetDeviceInfo(&srcName.header) != ERROR_SUCCESS) continue;

        DISPLAYCONFIG_TARGET_DEVICE_NAME tgtName = {};
        tgtName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        tgtName.header.size = sizeof(tgtName);
        tgtName.header.adapterId = paths[i].targetInfo.adapterId;
        tgtName.header.id = paths[i].targetInfo.id;

        if (DisplayConfigGetDeviceInfo(&tgtName.header) != ERROR_SUCCESS) continue;

        if (srcName.viewGdiDeviceName[0] != L'\0' && tgtName.monitorFriendlyDeviceName[0] != L'\0') {
            result[srcName.viewGdiDeviceName] = tgtName.monitorFriendlyDeviceName;
        }
    }

    return result;
}

std::wstring SanitizeDeviceKey(const std::wstring& gdiDevice, size_t fallbackIndex) {
    // Convert "\\.\DISPLAY1" -> "DISPLAY1"
    size_t pos = gdiDevice.find_last_of(L'\\');
    std::wstring clean = (pos == std::wstring::npos) ? gdiDevice : gdiDevice.substr(pos + 1);
    if (clean.empty()) {
        clean = L"MONITOR" + std::to_wstring(fallbackIndex + 1);
    }
    return clean;
}

} // namespace

DdcController::~DdcController() {
    std::lock_guard<std::mutex> lock(mutex_);
    ClearMonitorsLocked();
}

void DdcController::ClearMonitorsLocked() {
    for (auto& m : monitors_) {
        if (m.handle) {
            DestroyPhysicalMonitor(m.handle);
            m.handle = nullptr;
        }
    }
    monitors_.clear();
}

void DdcController::EnumerateLocked() {
    struct EnumCtx {
        std::vector<InternalMonitor>* list;
        std::map<std::wstring, std::wstring> edidNames;
    } ctx{&monitors_, BuildEdidFriendlyNameMap()};

    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hMonitor, HDC, LPRECT, LPARAM lParam) -> BOOL {
        auto* c = reinterpret_cast<EnumCtx*>(lParam);

        MONITORINFOEXW mi = {};
        mi.cbSize = sizeof(mi);
        std::wstring gdiName;
        bool isPrimary = false;
        if (GetMonitorInfoW(hMonitor, &mi)) {
            gdiName = mi.szDevice;
            isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        }

        DWORD count = 0;
        if (!GetNumberOfPhysicalMonitorsFromHMONITOR(hMonitor, &count) || count == 0) {
            return TRUE;
        }

        std::vector<PHYSICAL_MONITOR> phys(count);
        if (!GetPhysicalMonitorsFromHMONITOR(hMonitor, count, phys.data())) {
            return TRUE;
        }

        std::wstring edidName;
        auto it = c->edidNames.find(gdiName);
        if (it != c->edidNames.end()) {
            edidName = it->second;
        }

        for (DWORD i = 0; i < count; ++i) {
            InternalMonitor info;
            info.handle = phys[i].hPhysicalMonitor;
            info.isPrimary = isPrimary;
            info.key = SanitizeDeviceKey(gdiName, c->list->size());
            if (count > 1) {
                info.key += L"_" + std::to_wstring(i + 1);
            }

            if (!edidName.empty()) {
                info.name = edidName;
            } else if (phys[i].szPhysicalMonitorDescription[0] != L'\0') {
                info.name = phys[i].szPhysicalMonitorDescription;
            } else {
                info.name = L"Màn hình #" + std::to_wstring(c->list->size() + 1);
            }

            DWORD minB = 0, curB = 0, maxB = 100;
            if (GetMonitorBrightness(info.handle, &minB, &curB, &maxB) && maxB > minB) {
                info.minVal = minB;
                info.maxVal = maxB;
                info.supported = true;
                double pct = static_cast<double>(curB - minB) * 100.0 / static_cast<double>(maxB - minB);
                info.lastAppliedPercent = std::clamp(static_cast<int>(std::lround(pct)), 0, 100);
                c->list->push_back(std::move(info));
            } else {
                DestroyPhysicalMonitor(info.handle);
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    // Keep primary monitor first for consistent display ordering.
    std::stable_sort(monitors_.begin(), monitors_.end(), [](const InternalMonitor& a, const InternalMonitor& b) {
        return a.isPrimary && !b.isPrimary;
    });
}

int DdcController::RefreshMonitors() {
    std::lock_guard<std::mutex> lock(mutex_);
    ClearMonitorsLocked();
    EnumerateLocked();
    return static_cast<int>(monitors_.size());
}

int DdcController::ComputeMonitorPercent(int refPercent, double targetNits, const MonitorCalibration& cal, bool syncByNits) {
    if (!syncByNits) {
        return std::clamp(refPercent + cal.offsetPercent, 0, 100);
    }

    int span = std::max(1, cal.maxNits - cal.minNits);
    double pct = (targetNits - static_cast<double>(cal.minNits)) * 100.0 / static_cast<double>(span);
    return std::clamp(static_cast<int>(std::lround(pct)) + cal.offsetPercent, 0, 100);
}

int DdcController::SetAllBrightnessMatched(int refPercent, const AppConfig& cfg, bool force, double* outTargetNits) {
    refPercent = std::clamp(refPercent, 0, 100);

    std::lock_guard<std::mutex> lock(mutex_);
    if (monitors_.empty()) return 0;

    // Determine reference nit range across active DDC monitors:
    // Ceiling = brightest monitor's maxNits (e.g., 350 nit), floor = lowest minNits.
    int refMaxNits = 0;
    int refMinNits = 10000;
    for (const auto& m : monitors_) {
        MonitorCalibration cal = cfg.GetOrDefaultMonitor(m.key, m.isPrimary);
        refMaxNits = std::max(refMaxNits, cal.maxNits);
        refMinNits = std::min(refMinNits, cal.minNits);
    }
    if (refMaxNits <= refMinNits) {
        refMinNits = 0;
        refMaxNits = 350;
    }

    double targetNits = static_cast<double>(refMinNits) +
                        (static_cast<double>(refPercent) / 100.0) * static_cast<double>(refMaxNits - refMinNits);
    if (outTargetNits) {
        *outTargetNits = targetNits;
    }

    auto applyToAll = [&](bool forceWrite) -> std::pair<int, bool> {
        int ok = 0;
        bool failedAny = false;
        for (auto& m : monitors_) {
            if (!m.supported || !m.handle) continue;
            MonitorCalibration cal = cfg.GetOrDefaultMonitor(m.key, m.isPrimary);
            int monPct = ComputeMonitorPercent(refPercent, targetNits, cal, cfg.syncByNits);

            if (!forceWrite && m.lastAppliedPercent == monPct) {
                ++ok;
                continue;
            }

            DWORD target = m.minVal + static_cast<DWORD>(
                std::lround(static_cast<double>(monPct) * static_cast<double>(m.maxVal - m.minVal) / 100.0));
            target = std::clamp(target, m.minVal, m.maxVal);

            if (SetMonitorBrightness(m.handle, target)) {
                m.lastAppliedPercent = monPct;
                ++ok;
            } else {
                failedAny = true;
            }
        }
        return {ok, failedAny};
    };

    auto [updated, needsRefresh] = applyToAll(force);
    if (needsRefresh) {
        ClearMonitorsLocked();
        EnumerateLocked();
        auto [retryUpdated, _] = applyToAll(true);
        updated = retryUpdated;
    }
    return updated;
}

int DdcController::GetCurrentAverageBrightness() {
    std::lock_guard<std::mutex> lock(mutex_);
    int sum = 0;
    int count = 0;
    for (const auto& m : monitors_) {
        if (!m.supported || m.lastAppliedPercent < 0) continue;
        sum += m.lastAppliedPercent;
        ++count;
    }
    return (count > 0) ? (sum / count) : -1;
}

std::vector<MonitorStatus> DdcController::GetMonitorStatuses() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<MonitorStatus> out;
    out.reserve(monitors_.size());
    for (const auto& m : monitors_) {
        if (!m.supported) continue;
        MonitorStatus st;
        st.key = m.key;
        st.name = m.name;
        st.isPrimary = m.isPrimary;
        st.currentPercent = m.lastAppliedPercent;
        out.push_back(std::move(st));
    }
    return out;
}

std::wstring DdcController::GetMonitorSummary() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (monitors_.empty()) {
        return L"Không tìm thấy màn hình hỗ trợ DDC/CI";
    }
    std::wstring s;
    for (size_t i = 0; i < monitors_.size(); ++i) {
        if (i > 0) s += L"  |  ";
        s += monitors_[i].name;
        if (monitors_[i].isPrimary) s += L" (Chính)";
        if (monitors_[i].lastAppliedPercent >= 0) {
            s += L": " + std::to_wstring(monitors_[i].lastAppliedPercent) + L"%";
        }
    }
    return s;
}

int DdcController::GetSupportedCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int>(monitors_.size());
}
