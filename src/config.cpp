#include "config.h"

#include <windows.h>
#include <algorithm>

namespace {

constexpr wchar_t kSection[] = L"AutoDDC";
constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"AutoDDCBrightness";

int ClampInt(int v, int lo, int hi) {
    return std::max(lo, std::min(hi, v));
}

std::wstring GetExeDirectory() {
    wchar_t path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return L".";
    std::wstring s(path, len);
    size_t pos = s.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : s.substr(0, pos);
}

void WriteIniInt(const std::wstring& path, const wchar_t* section, const wchar_t* key, int val) {
    wchar_t buf[32];
    wsprintfW(buf, L"%d", val);
    WritePrivateProfileStringW(section, key, buf, path.c_str());
}

} // namespace

MonitorCalibration AppConfig::GetOrDefaultMonitor(const std::wstring& key, bool isPrimary) const {
    for (const auto& m : monitors) {
        if (m.key == key) return m;
    }
    MonitorCalibration def;
    def.key = key;
    def.maxNits = isPrimary ? 350 : 250;
    def.minNits = isPrimary ? 35 : 25;
    def.offsetPercent = 0;
    return def;
}

void AppConfig::SetMonitorCalibration(const MonitorCalibration& cal) {
    MonitorCalibration clean = cal;
    clean.maxNits = ClampInt(clean.maxNits, 80, 1500);
    clean.minNits = ClampInt(clean.minNits, 0, clean.maxNits - 20);
    clean.offsetPercent = ClampInt(clean.offsetPercent, -25, 25);

    for (auto& m : monitors) {
        if (m.key == clean.key) {
            m = clean;
            return;
        }
    }
    monitors.push_back(clean);
}

std::wstring ConfigManager::GetConfigPath() {
    return GetExeDirectory() + L"\\autoddc.ini";
}

AppConfig ConfigManager::Load() {
    AppConfig cfg;
    std::wstring path = GetConfigPath();

    cfg.minBrightness = ClampInt(
        GetPrivateProfileIntW(kSection, L"MinBrightness", cfg.minBrightness, path.c_str()), 0, 100);
    cfg.maxBrightness = ClampInt(
        GetPrivateProfileIntW(kSection, L"MaxBrightness", cfg.maxBrightness, path.c_str()), 0, 100);
    if (cfg.minBrightness > cfg.maxBrightness) {
        std::swap(cfg.minBrightness, cfg.maxBrightness);
    }

    cfg.brightnessOffset = ClampInt(
        static_cast<int>(GetPrivateProfileIntW(kSection, L"BrightnessOffset", cfg.brightnessOffset, path.c_str())),
        -30, 30);
    cfg.sampleIntervalMs = ClampInt(
        GetPrivateProfileIntW(kSection, L"SampleIntervalMs", cfg.sampleIntervalMs, path.c_str()), 500, 10000);
    cfg.smoothingPercent = ClampInt(
        GetPrivateProfileIntW(kSection, L"SmoothingPercent", cfg.smoothingPercent, path.c_str()), 10, 95);
    cfg.deadbandPercent = ClampInt(
        GetPrivateProfileIntW(kSection, L"DeadbandPercent", cfg.deadbandPercent, path.c_str()), 1, 15);

    cfg.useExposureComp = GetPrivateProfileIntW(kSection, L"UseExposureComp", 1, path.c_str()) != 0;
    cfg.syncByNits = GetPrivateProfileIntW(kSection, L"SyncByNits", 1, path.c_str()) != 0;
    cfg.startMinimized = GetPrivateProfileIntW(kSection, L"StartMinimized", 0, path.c_str()) != 0;
    cfg.paused = GetPrivateProfileIntW(kSection, L"Paused", 0, path.c_str()) != 0;
    cfg.startWithWindows = IsAutoStartEnabled();

    wchar_t langBuf[16] = {};
    GetPrivateProfileStringW(kSection, L"Language", L"en", langBuf, 16, path.c_str());
    cfg.language = (_wcsicmp(langBuf, L"vi") == 0) ? AppLanguage::Vi : AppLanguage::En;

    wchar_t camBuf[512] = {};
    GetPrivateProfileStringW(kSection, L"CameraLink", L"", camBuf, 512, path.c_str());
    cfg.cameraSymbolicLink = camBuf;

    // Load per-monitor calibrations
    int monCount = ClampInt(
        GetPrivateProfileIntW(kSection, L"MonitorCalCount", 0, path.c_str()), 0, 16);
    for (int i = 0; i < monCount; ++i) {
        std::wstring sec = L"Monitor_" + std::to_wstring(i);
        wchar_t keyBuf[64] = {};
        GetPrivateProfileStringW(sec.c_str(), L"Key", L"", keyBuf, 64, path.c_str());
        if (keyBuf[0] == L'\0') continue;

        MonitorCalibration cal;
        cal.key = keyBuf;
        cal.maxNits = ClampInt(GetPrivateProfileIntW(sec.c_str(), L"MaxNits", 300, path.c_str()), 80, 1500);
        cal.minNits = ClampInt(GetPrivateProfileIntW(sec.c_str(), L"MinNits", 30, path.c_str()), 0, cal.maxNits - 20);
        cal.offsetPercent = ClampInt(
            static_cast<int>(GetPrivateProfileIntW(sec.c_str(), L"OffsetPercent", 0, path.c_str())), -25, 25);
        cfg.monitors.push_back(cal);
    }

    return cfg;
}

void ConfigManager::Save(const AppConfig& cfg) {
    std::wstring path = GetConfigPath();
    WriteIniInt(path, kSection, L"MinBrightness", cfg.minBrightness);
    WriteIniInt(path, kSection, L"MaxBrightness", cfg.maxBrightness);
    WriteIniInt(path, kSection, L"BrightnessOffset", cfg.brightnessOffset);
    WriteIniInt(path, kSection, L"SampleIntervalMs", cfg.sampleIntervalMs);
    WriteIniInt(path, kSection, L"SmoothingPercent", cfg.smoothingPercent);
    WriteIniInt(path, kSection, L"DeadbandPercent", cfg.deadbandPercent);
    WriteIniInt(path, kSection, L"UseExposureComp", cfg.useExposureComp ? 1 : 0);
    WriteIniInt(path, kSection, L"SyncByNits", cfg.syncByNits ? 1 : 0);
    WriteIniInt(path, kSection, L"StartMinimized", cfg.startMinimized ? 1 : 0);
    WriteIniInt(path, kSection, L"Paused", cfg.paused ? 1 : 0);
    WritePrivateProfileStringW(kSection, L"Language", (cfg.language == AppLanguage::Vi) ? L"vi" : L"en", path.c_str());
    WritePrivateProfileStringW(kSection, L"CameraLink", cfg.cameraSymbolicLink.c_str(), path.c_str());

    WriteIniInt(path, kSection, L"MonitorCalCount", static_cast<int>(cfg.monitors.size()));
    for (size_t i = 0; i < cfg.monitors.size(); ++i) {
        std::wstring sec = L"Monitor_" + std::to_wstring(i);
        WritePrivateProfileStringW(sec.c_str(), L"Key", cfg.monitors[i].key.c_str(), path.c_str());
        WriteIniInt(path, sec.c_str(), L"MaxNits", cfg.monitors[i].maxNits);
        WriteIniInt(path, sec.c_str(), L"MinNits", cfg.monitors[i].minNits);
        WriteIniInt(path, sec.c_str(), L"OffsetPercent", cfg.monitors[i].offsetPercent);
    }
}

bool ConfigManager::IsAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    LONG res = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(hKey);
    return (res == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > 0);
}

bool ConfigManager::SetAutoStart(bool enable) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_WRITE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    LONG res = ERROR_SUCCESS;
    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) {
            RegCloseKey(hKey);
            return false;
        }
        std::wstring cmd = L"\"";
        cmd += exePath;
        cmd += L"\" --minimized";
        res = RegSetValueExW(
            hKey,
            kRunValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        res = RegDeleteValueW(hKey, kRunValueName);
        if (res == ERROR_FILE_NOT_FOUND) res = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return res == ERROR_SUCCESS;
}
