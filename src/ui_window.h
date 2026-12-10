#pragma once

#include "brightness_engine.h"
#include "config.h"

#include <windows.h>
#include <shellapi.h>

#include <vector>

class MainWindow {
public:
    MainWindow(HINSTANCE hInst, BrightnessEngine& engine, AppConfig cfg);
    ~MainWindow();

    bool Create(bool startHidden);
    void ShowWindowToFront();
    void HideToTray();

    HWND GetHwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    void CreateControls();
    void ApplyFontToChildren();
    void ApplyLanguage();
    void SyncControlsFromConfig();
    void RefreshLiveStatus();
    void PopulateCameraDropdown();
    void PopulateMonitorDropdown(const std::vector<MonitorStatus>& monitors);
    void LoadSelectedMonitorFields();
    void SaveSelectedMonitorFields();
    void OnSliderChanged(HWND slider);
    void SaveAndPushConfig();

    void AddTrayIcon();
    void UpdateTrayIcon();
    void UpdateTrayTooltip(const EngineSnapshot& snap);
    void RemoveTrayIcon();
    void ShowTrayMenu();

    void StartTrayHoverHook();
    void StopTrayHoverHook();
    void HandleTrayWheel(int delta);
    void ShowOffsetOsd(const std::wstring& text);
    void HideOffsetOsd();
    static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK OsdWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HICON CreateAppIcon(int size);
    HICON CreateOffsetTrayIcon(int offset, bool paused);
    int S(int px) const;

    HINSTANCE hInst_ = nullptr;
    BrightnessEngine& engine_;
    AppConfig config_;

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT fontBold_ = nullptr;
    HICON iconBig_ = nullptr;
    HICON iconSmall_ = nullptr;
    HICON trayIcon_ = nullptr;
    int lastTrayIconOffset_ = 9999;
    bool lastTrayIconPaused_ = false;
    HPOWERNOTIFY powerNotify_ = nullptr;
    UINT taskbarCreatedMsg_ = 0;

    NOTIFYICONDATAW nid_ = {};
    bool trayAdded_ = false;
    bool updatingControls_ = false;
    int dpi_ = 96;

    // On-demand tray hover scroll hook (installed ONLY while hovering tray icon)
    HHOOK mouseHook_ = nullptr;
    RECT trayIconRect_ = {};
    HWND osdHwnd_ = nullptr;
    std::wstring osdText_;
    static MainWindow* s_hookInstance_;

    // GroupBoxes & Static Labels (for live language switching)
    HWND grpStatus_ = nullptr;
    HWND grpCamera_ = nullptr;
    HWND grpMonitorCal_ = nullptr;
    HWND grpTuning_ = nullptr;

    HWND lblStatus_ = nullptr;
    HWND lblAmbient_ = nullptr;
    HWND barAmbient_ = nullptr;
    HWND lblBrightness_ = nullptr;
    HWND barBrightness_ = nullptr;
    HWND lblMonitors_ = nullptr;

    HWND comboCamera_ = nullptr;
    HWND btnRefresh_ = nullptr;

    HWND chkSyncNits_ = nullptr;
    HWND comboMonitor_ = nullptr;
    HWND lblMaxNit_ = nullptr;
    HWND editMaxNits_ = nullptr;
    HWND lblMinNit_ = nullptr;
    HWND editMinNits_ = nullptr;
    HWND lblMonOffset_ = nullptr;
    HWND editMonOffset_ = nullptr;
    HWND btnSaveMon_ = nullptr;

    HWND lblMin_ = nullptr, sldMin_ = nullptr, valMin_ = nullptr;
    HWND lblMax_ = nullptr, sldMax_ = nullptr, valMax_ = nullptr;
    HWND lblOffset_ = nullptr, sldOffset_ = nullptr, valOffset_ = nullptr;
    HWND lblInterval_ = nullptr, sldInterval_ = nullptr, valInterval_ = nullptr;
    HWND lblSmooth_ = nullptr, sldSmooth_ = nullptr, valSmooth_ = nullptr;
    HWND lblDeadband_ = nullptr, sldDeadband_ = nullptr, valDeadband_ = nullptr;

    HWND chkExposure_ = nullptr;
    HWND chkAutoStart_ = nullptr;
    HWND chkStartMin_ = nullptr;
    HWND lblLanguage_ = nullptr;
    HWND comboLanguage_ = nullptr;

    HWND btnPause_ = nullptr;
    HWND btnApply_ = nullptr;
    HWND btnHide_ = nullptr;

    std::vector<CameraDeviceInfo> cachedCameras_;
    std::vector<MonitorStatus> cachedMonitors_;
};
