#include "ui_window.h"

#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

constexpr wchar_t kWindowClass[] = L"AutoDDCMainWindowClass";
constexpr wchar_t kOsdWindowClass[] = L"AutoDDCOsdPopupClass";
constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT WM_TRAY_WHEEL = WM_APP + 2;
constexpr UINT_PTR kTimerUiRefresh = 1;
constexpr UINT_PTR kTimerHoverWatch = 2;
constexpr UINT_PTR kTimerWheelApply = 3;
constexpr UINT_PTR kTimerOsdHide = 4;
constexpr int kWheelOffsetStep = 3; // +/- 3% per mouse wheel notch

enum ControlId : int {
    IDC_COMBO_CAMERA = 101,
    IDC_BTN_REFRESH,
    IDC_CHK_SYNCNITS,
    IDC_COMBO_MONITOR,
    IDC_EDIT_MAXNITS,
    IDC_EDIT_MINNITS,
    IDC_EDIT_MONOFFSET,
    IDC_BTN_SAVEMON,
    IDC_SLD_MIN,
    IDC_SLD_MAX,
    IDC_SLD_OFFSET,
    IDC_SLD_INTERVAL,
    IDC_SLD_SMOOTH,
    IDC_SLD_DEADBAND,
    IDC_CHK_EXPOSURE,
    IDC_CHK_AUTOSTART,
    IDC_CHK_STARTMIN,
    IDC_COMBO_LANGUAGE,
    IDC_BTN_PAUSE,
    IDC_BTN_APPLY,
    IDC_BTN_HIDE,

    IDM_TRAY_OPEN = 201,
    IDM_TRAY_PAUSE,
    IDM_TRAY_REFRESH,
    IDM_TRAY_AUTOSTART,
    IDM_TRAY_EXIT
};

// GUID_CONSOLE_DISPLAY_STATE: {6FE69556-704A-47A0-8F24-C28D936FDA47}
constexpr GUID kGuidConsoleDisplayState = {
    0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}
};

} // namespace

MainWindow* MainWindow::s_hookInstance_ = nullptr;

MainWindow::MainWindow(HINSTANCE hInst, BrightnessEngine& engine, AppConfig cfg)
    : hInst_(hInst), engine_(engine), config_(std::move(cfg)) {}

MainWindow::~MainWindow() {
    StopTrayHoverHook();
    if (osdHwnd_) {
        DestroyWindow(osdHwnd_);
        osdHwnd_ = nullptr;
    }
    RemoveTrayIcon();
    if (powerNotify_) UnregisterPowerSettingNotification(powerNotify_);
    if (font_) DeleteObject(font_);
    if (fontBold_) DeleteObject(fontBold_);
    if (iconBig_) DestroyIcon(iconBig_);
    if (iconSmall_) DestroyIcon(iconSmall_);
    if (trayIcon_) DestroyIcon(trayIcon_);
}

int MainWindow::S(int px) const {
    return MulDiv(px, dpi_, 96);
}

HICON MainWindow::CreateAppIcon(int size) {
    BITMAPV5HEADER bi = {};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = size;
    bi.bV5Height = -size; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    HBITMAP hMask = CreateBitmap(size, size, 1, 1, nullptr);
    ReleaseDC(nullptr, hdc);

    if (!hColor || !hMask || !bits) {
        if (hColor) DeleteObject(hColor);
        if (hMask) DeleteObject(hMask);
        return LoadIconW(nullptr, IDI_APPLICATION);
    }

    auto* px = static_cast<DWORD*>(bits);
    double cx = (size - 1) * 0.5;
    double cy = (size - 1) * 0.5;
    double rOuter = size * 0.44;
    double rInner = size * 0.23;

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            double dx = x - cx;
            double dy = y - cy;
            double dist = std::sqrt(dx * dx + dy * dy);
            DWORD col = 0x00000000; // transparent

            if (dist <= rOuter) {
                // Deep slate-blue badge background
                col = 0xFF1E293B;
                // Crisp sun core in center
                if (dist <= rInner) {
                    col = 0xFFFBBF24; // warm amber
                } else if (dist >= rInner + size * 0.06 && dist <= rOuter - size * 0.07) {
                    // 8 sun rays
                    double angle = std::atan2(dy, dx);
                    double sector = std::fmod(angle + 3.14159265, 3.14159265 / 4.0);
                    double diff = std::abs(sector - 3.14159265 / 8.0);
                    if (diff < 0.17) {
                        col = 0xFFFDE68A;
                    }
                }
                // Subtle ring border
                if (dist >= rOuter - 1.2) {
                    col = 0xFF38BDF8;
                }
            }
            px[y * size + x] = col;
        }
    }

    ICONINFO ii = {};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(hColor);
    DeleteObject(hMask);
    return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}

HICON MainWindow::CreateOffsetTrayIcon(int offset, bool paused) {
    int size = std::max(16, MulDiv(16, dpi_, 96));

    BITMAPV5HEADER bi = {};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = size;
    bi.bV5Height = -size;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    HBITMAP hColor = CreateDIBSection(screenDc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    HBITMAP hMask = CreateBitmap(size, size, 1, 1, nullptr);
    ReleaseDC(nullptr, screenDc);

    if (!memDc || !hColor || !hMask || !bits) {
        if (memDc) DeleteDC(memDc);
        if (hColor) DeleteObject(hColor);
        if (hMask) DeleteObject(hMask);
        return iconSmall_;
    }

    HGDIOBJ oldBmp = SelectObject(memDc, hColor);

    COLORREF bgCol = paused ? RGB(71, 85, 105) : RGB(20, 30, 48);
    COLORREF borderCol = paused
        ? RGB(148, 163, 184)
        : (offset > 0 ? RGB(245, 158, 11) : (offset < 0 ? RGB(56, 189, 248) : RGB(100, 116, 139)));
    COLORREF textCol = paused
        ? RGB(203, 213, 225)
        : (offset > 0 ? RGB(253, 224, 71) : (offset < 0 ? RGB(125, 211, 252) : RGB(248, 250, 252)));

    RECT rc = {0, 0, size, size};
    HBRUSH bgBrush = CreateSolidBrush(bgCol);
    HBRUSH borderBrush = CreateSolidBrush(borderCol);
    FillRect(memDc, &rc, bgBrush);
    FrameRect(memDc, &rc, borderBrush);
    DeleteObject(bgBrush);
    DeleteObject(borderBrush);

    wchar_t text[12];
    if (offset == 0) {
        wcscpy_s(text, L"0");
    } else {
        swprintf(text, 12, L"%+d", offset);
    }

    int len = static_cast<int>(wcslen(text));
    int fontHeight = (len == 1)
        ? MulDiv(size, 82, 100)
        : ((len == 2) ? MulDiv(size, 68, 100) : MulDiv(size, 56, 100));

    HFONT numFont = CreateFontW(
        -fontHeight, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(memDc, numFont);

    SetBkMode(memDc, TRANSPARENT);
    SetTextColor(memDc, textCol);
    DrawTextW(memDc, text, len, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);

    SelectObject(memDc, oldFont);
    DeleteObject(numFont);
    SelectObject(memDc, oldBmp);
    DeleteDC(memDc);

    // GDI text drawing clears the alpha channel; restore full opacity inside the badge
    // and round the 4 outer corner pixels for a clean modern look.
    auto* px = static_cast<DWORD*>(bits);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            bool isCorner = (x == 0 || x == size - 1) && (y == 0 || y == size - 1);
            if (isCorner) {
                px[y * size + x] = 0x00000000;
            } else {
                px[y * size + x] |= 0xFF000000;
            }
        }
    }

    ICONINFO ii = {};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(hColor);
    DeleteObject(hMask);
    return icon ? icon : iconSmall_;
}

bool MainWindow::Create(bool startHidden) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInst_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kWindowClass;

    iconBig_ = CreateAppIcon(32);
    iconSmall_ = CreateAppIcon(16);
    wc.hIcon = iconBig_;
    wc.hIconSm = iconSmall_;

    if (!RegisterClassExW(&wc)) return false;

    WNDCLASSEXW osdWc = {};
    osdWc.cbSize = sizeof(osdWc);
    osdWc.lpfnWndProc = OsdWndProc;
    osdWc.hInstance = hInst_;
    osdWc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    osdWc.hbrBackground = nullptr;
    osdWc.lpszClassName = kOsdWindowClass;
    RegisterClassExW(&osdWc);

    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");

    HDC hdc = GetDC(nullptr);
    dpi_ = GetDeviceCaps(hdc, LOGPIXELSX);
    if (dpi_ <= 0) dpi_ = 96;
    ReleaseDC(nullptr, hdc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = {0, 0, S(460), S(675)};
    AdjustWindowRectEx(&rc, style, FALSE, 0);

    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    int posX = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int posY = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    hwnd_ = CreateWindowExW(
        0,
        kWindowClass,
        GetStrings(config_.language).windowTitle,
        style,
        posX, posY, winW, winH,
        nullptr, nullptr, hInst_, this);

    if (!hwnd_) return false;

    powerNotify_ = RegisterPowerSettingNotification(
        hwnd_, &kGuidConsoleDisplayState, DEVICE_NOTIFY_WINDOW_HANDLE);

    AddTrayIcon();

    if (!startHidden) {
        ShowWindowToFront();
    }
    return true;
}

void MainWindow::ShowWindowToFront() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, SW_SHOW);
    ShowWindow(hwnd_, SW_RESTORE);
    SetForegroundWindow(hwnd_);
    RefreshLiveStatus();
    SetTimer(hwnd_, kTimerUiRefresh, 500, nullptr);
}

void MainWindow::HideToTray() {
    if (!hwnd_) return;
    KillTimer(hwnd_, kTimerUiRefresh);
    ShowWindow(hwnd_, SW_HIDE);
}

void MainWindow::CreateControls() {
    font_ = CreateFontW(
        -MulDiv(9, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    fontBold_ = CreateFontW(
        -MulDiv(9, dpi_, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    int pad = S(12);
    int fullW = S(460) - pad * 2;
    int y = pad;

    const UiStrings& tr = GetStrings(config_.language);

    // 1. Live Status GroupBox
    grpStatus_ = CreateWindowExW(0, L"BUTTON", tr.grpStatus,
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        pad, y, fullW, S(136), hwnd_, nullptr, hInst_, nullptr);

    int gx = pad + S(12);
    int gw = fullW - S(24);
    int gy = y + S(20);

    lblStatus_ = CreateWindowExW(0, L"STATIC", GetStatusText(config_.language, EngineStatusCode::Initializing),
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
        gx, gy, gw, S(18), hwnd_, nullptr, hInst_, nullptr);
    gy += S(22);

    lblAmbient_ = CreateWindowExW(0, L"STATIC", tr.lblAmbientEmpty,
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        gx, gy, gw, S(16), hwnd_, nullptr, hInst_, nullptr);
    gy += S(17);

    barAmbient_ = CreateWindowExW(0, PROGRESS_CLASSW, nullptr,
        WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        gx, gy, gw, S(12), hwnd_, nullptr, hInst_, nullptr);
    SendMessageW(barAmbient_, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    gy += S(18);

    lblBrightness_ = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        gx, gy, gw, S(16), hwnd_, nullptr, hInst_, nullptr);
    gy += S(17);

    barBrightness_ = CreateWindowExW(0, PROGRESS_CLASSW, nullptr,
        WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        gx, gy, gw, S(12), hwnd_, nullptr, hInst_, nullptr);
    SendMessageW(barBrightness_, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    gy += S(16);

    lblMonitors_ = CreateWindowExW(0, L"STATIC", tr.lblNoDdcMonitor,
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
        gx, gy, gw, S(16), hwnd_, nullptr, hInst_, nullptr);

    y += S(144);

    // 2. Device Selection GroupBox
    grpCamera_ = CreateWindowExW(0, L"BUTTON", tr.grpCamera,
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        pad, y, fullW, S(56), hwnd_, nullptr, hInst_, nullptr);

    gy = y + S(22);
    comboCamera_ = CreateWindowExW(0, L"COMBOBOX", nullptr,
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        gx, gy, gw - S(92), S(160), hwnd_, reinterpret_cast<HMENU>(IDC_COMBO_CAMERA), hInst_, nullptr);

    btnRefresh_ = CreateWindowExW(0, L"BUTTON", tr.btnRefresh,
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        gx + gw - S(84), gy - S(1), S(84), S(24), hwnd_, reinterpret_cast<HMENU>(IDC_BTN_REFRESH), hInst_, nullptr);

    y += S(64);

    // 2b. Per-Monitor Nit Matching GroupBox
    grpMonitorCal_ = CreateWindowExW(0, L"BUTTON", tr.grpMonitorCal,
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        pad, y, fullW, S(94), hwnd_, nullptr, hInst_, nullptr);

    gy = y + S(19);
    chkSyncNits_ = CreateWindowExW(0, L"BUTTON", tr.chkSyncNits,
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        gx, gy, gw, S(19), hwnd_, reinterpret_cast<HMENU>(IDC_CHK_SYNCNITS), hInst_, nullptr);
    gy += S(22);

    comboMonitor_ = CreateWindowExW(0, L"COMBOBOX", nullptr,
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        gx, gy, gw, S(140), hwnd_, reinterpret_cast<HMENU>(IDC_COMBO_MONITOR), hInst_, nullptr);
    gy += S(27);

    lblMaxNit_ = CreateWindowExW(0, L"STATIC", tr.lblMaxNit,
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        gx, gy + S(3), S(48), S(18), hwnd_, nullptr, hInst_, nullptr);
    editMaxNits_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"350",
        WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_RIGHT,
        gx + S(50), gy, S(48), S(22), hwnd_, reinterpret_cast<HMENU>(IDC_EDIT_MAXNITS), hInst_, nullptr);

    lblMinNit_ = CreateWindowExW(0, L"STATIC", tr.lblMinNit,
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        gx + S(108), gy + S(3), S(45), S(18), hwnd_, nullptr, hInst_, nullptr);
    editMinNits_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"35",
        WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_RIGHT,
        gx + S(155), gy, S(42), S(22), hwnd_, reinterpret_cast<HMENU>(IDC_EDIT_MINNITS), hInst_, nullptr);

    lblMonOffset_ = CreateWindowExW(0, L"STATIC", tr.lblMonOffset,
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        gx + S(207), gy + S(3), S(44), S(18), hwnd_, nullptr, hInst_, nullptr);
    editMonOffset_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_RIGHT,
        gx + S(253), gy, S(42), S(22), hwnd_, reinterpret_cast<HMENU>(IDC_EDIT_MONOFFSET), hInst_, nullptr);

    btnSaveMon_ = CreateWindowExW(0, L"BUTTON", tr.btnSaveMon,
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        gx + gw - S(84), gy - S(1), S(84), S(24), hwnd_, reinterpret_cast<HMENU>(IDC_BTN_SAVEMON), hInst_, nullptr);

    y += S(102);

    // 3. Tuning Sliders GroupBox
    grpTuning_ = CreateWindowExW(0, L"BUTTON", tr.grpTuning,
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        pad, y, fullW, S(202), hwnd_, nullptr, hInst_, nullptr);

    auto addSliderRow = [&](int rowY, const wchar_t* label, int id, int minV, int maxV, HWND& outLbl, HWND& outSlider, HWND& outVal) {
        outLbl = CreateWindowExW(0, L"STATIC", label,
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            gx, rowY + S(3), S(165), S(18), hwnd_, nullptr, hInst_, nullptr);

        outSlider = CreateWindowExW(0, TRACKBAR_CLASSW, nullptr,
            WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
            gx + S(168), rowY, gw - S(224), S(24), hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(outSlider, TBM_SETRANGE, TRUE, MAKELPARAM(minV, maxV));

        outVal = CreateWindowExW(0, L"STATIC", L"--",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            gx + gw - S(52), rowY + S(3), S(52), S(18), hwnd_, nullptr, hInst_, nullptr);
    };

    gy = y + S(22);
    addSliderRow(gy, tr.lblMinBright, IDC_SLD_MIN, 0, 100, lblMin_, sldMin_, valMin_);
    gy += S(29);
    addSliderRow(gy, tr.lblMaxBright, IDC_SLD_MAX, 0, 100, lblMax_, sldMax_, valMax_);
    gy += S(29);
    addSliderRow(gy, tr.lblOffset, IDC_SLD_OFFSET, -30, 30, lblOffset_, sldOffset_, valOffset_);
    gy += S(29);
    addSliderRow(gy, tr.lblInterval, IDC_SLD_INTERVAL, 5, 100, lblInterval_, sldInterval_, valInterval_);
    gy += S(29);
    addSliderRow(gy, tr.lblSmooth, IDC_SLD_SMOOTH, 10, 95, lblSmooth_, sldSmooth_, valSmooth_);
    gy += S(29);
    addSliderRow(gy, tr.lblDeadband, IDC_SLD_DEADBAND, 1, 15, lblDeadband_, sldDeadband_, valDeadband_);

    y += S(210);

    // 4. Options Checkboxes + Language Selector
    chkExposure_ = CreateWindowExW(0, L"BUTTON", tr.chkExposure,
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        pad + S(4), y, fullW - S(8), S(20), hwnd_, reinterpret_cast<HMENU>(IDC_CHK_EXPOSURE), hInst_, nullptr);
    y += S(23);

    chkAutoStart_ = CreateWindowExW(0, L"BUTTON", tr.chkAutoStart,
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        pad + S(4), y, S(200), S(20), hwnd_, reinterpret_cast<HMENU>(IDC_CHK_AUTOSTART), hInst_, nullptr);

    chkStartMin_ = CreateWindowExW(0, L"BUTTON", tr.chkStartMin,
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        pad + S(210), y, fullW - S(214), S(20), hwnd_, reinterpret_cast<HMENU>(IDC_CHK_STARTMIN), hInst_, nullptr);

    y += S(27);
    lblLanguage_ = CreateWindowExW(0, L"STATIC", tr.lblLanguage,
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        pad + S(4), y + S(3), S(75), S(18), hwnd_, nullptr, hInst_, nullptr);

    comboLanguage_ = CreateWindowExW(0, L"COMBOBOX", nullptr,
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
        pad + S(82), y, S(130), S(90), hwnd_, reinterpret_cast<HMENU>(IDC_COMBO_LANGUAGE), hInst_, nullptr);
    SendMessageW(comboLanguage_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"English"));
    SendMessageW(comboLanguage_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Tiếng Việt"));

    y += S(33);

    // 5. Action Buttons
    int btnW = (fullW - S(16)) / 3;
    btnPause_ = CreateWindowExW(0, L"BUTTON", tr.btnPause,
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        pad, y, btnW, S(30), hwnd_, reinterpret_cast<HMENU>(IDC_BTN_PAUSE), hInst_, nullptr);

    btnApply_ = CreateWindowExW(0, L"BUTTON", tr.btnApply,
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        pad + btnW + S(8), y, btnW, S(30), hwnd_, reinterpret_cast<HMENU>(IDC_BTN_APPLY), hInst_, nullptr);

    btnHide_ = CreateWindowExW(0, L"BUTTON", tr.btnHide,
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        pad + (btnW + S(8)) * 2, y, btnW, S(30), hwnd_, reinterpret_cast<HMENU>(IDC_BTN_HIDE), hInst_, nullptr);

    ApplyFontToChildren();
    SyncControlsFromConfig();
}

void MainWindow::ApplyLanguage() {
    const UiStrings& tr = GetStrings(config_.language);
    SetWindowTextW(hwnd_, tr.windowTitle);
    SetWindowTextW(grpStatus_, tr.grpStatus);
    SetWindowTextW(grpCamera_, tr.grpCamera);
    SetWindowTextW(grpMonitorCal_, tr.grpMonitorCal);
    SetWindowTextW(grpTuning_, tr.grpTuning);

    SetWindowTextW(btnRefresh_, tr.btnRefresh);
    SetWindowTextW(chkSyncNits_, tr.chkSyncNits);
    SetWindowTextW(lblMaxNit_, tr.lblMaxNit);
    SetWindowTextW(lblMinNit_, tr.lblMinNit);
    SetWindowTextW(lblMonOffset_, tr.lblMonOffset);
    SetWindowTextW(btnSaveMon_, tr.btnSaveMon);

    SetWindowTextW(lblMin_, tr.lblMinBright);
    SetWindowTextW(lblMax_, tr.lblMaxBright);
    SetWindowTextW(lblOffset_, tr.lblOffset);
    SetWindowTextW(lblInterval_, tr.lblInterval);
    SetWindowTextW(lblSmooth_, tr.lblSmooth);
    SetWindowTextW(lblDeadband_, tr.lblDeadband);

    SetWindowTextW(chkExposure_, tr.chkExposure);
    SetWindowTextW(chkAutoStart_, tr.chkAutoStart);
    SetWindowTextW(chkStartMin_, tr.chkStartMin);
    SetWindowTextW(lblLanguage_, tr.lblLanguage);

    SetWindowTextW(btnPause_, config_.paused ? tr.btnResume : tr.btnPause);
    SetWindowTextW(btnApply_, tr.btnApply);
    SetWindowTextW(btnHide_, tr.btnHide);

    // Force dropdown labels ("Primary"/"Chính", "No camera") to refresh in new language
    cachedCameras_.clear();
    cachedMonitors_.clear();
    RefreshLiveStatus();
}

void MainWindow::ApplyFontToChildren() {
    EnumChildWindows(hwnd_, [](HWND child, LPARAM lp) -> BOOL {
        SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
        return TRUE;
    }, reinterpret_cast<LPARAM>(font_));

    if (lblStatus_ && fontBold_) {
        SendMessageW(lblStatus_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBold_), TRUE);
    }
}

void MainWindow::SyncControlsFromConfig() {
    updatingControls_ = true;

    SendMessageW(sldMin_, TBM_SETPOS, TRUE, config_.minBrightness);
    SendMessageW(sldMax_, TBM_SETPOS, TRUE, config_.maxBrightness);
    SendMessageW(sldOffset_, TBM_SETPOS, TRUE, config_.brightnessOffset);
    SendMessageW(sldInterval_, TBM_SETPOS, TRUE, config_.sampleIntervalMs / 100);
    SendMessageW(sldSmooth_, TBM_SETPOS, TRUE, config_.smoothingPercent);
    SendMessageW(sldDeadband_, TBM_SETPOS, TRUE, config_.deadbandPercent);

    wchar_t buf[32];
    swprintf(buf, 32, L"%d%%", config_.minBrightness);
    SetWindowTextW(valMin_, buf);
    swprintf(buf, 32, L"%d%%", config_.maxBrightness);
    SetWindowTextW(valMax_, buf);
    swprintf(buf, 32, L"%+d%%", config_.brightnessOffset);
    SetWindowTextW(valOffset_, buf);
    swprintf(buf, 32, L"%.1fs", config_.sampleIntervalMs / 1000.0);
    SetWindowTextW(valInterval_, buf);
    swprintf(buf, 32, L"%d%%", config_.smoothingPercent);
    SetWindowTextW(valSmooth_, buf);
    swprintf(buf, 32, L"%d%%", config_.deadbandPercent);
    SetWindowTextW(valDeadband_, buf);

    SendMessageW(chkSyncNits_, BM_SETCHECK, config_.syncByNits ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkExposure_, BM_SETCHECK, config_.useExposureComp ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkAutoStart_, BM_SETCHECK, config_.startWithWindows ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkStartMin_, BM_SETCHECK, config_.startMinimized ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(comboLanguage_, CB_SETCURSEL, (config_.language == AppLanguage::Vi) ? 1 : 0, 0);

    const UiStrings& tr = GetStrings(config_.language);
    SetWindowTextW(btnPause_, config_.paused ? tr.btnResume : tr.btnPause);

    updatingControls_ = false;
}

void MainWindow::PopulateCameraDropdown() {
    auto list = engine_.GetCameraList();
    if (list.size() == cachedCameras_.size()) {
        bool same = true;
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i].symbolicLink != cachedCameras_[i].symbolicLink) {
                same = false;
                break;
            }
        }
        if (same && SendMessageW(comboCamera_, CB_GETCOUNT, 0, 0) > 0) return;
    }

    cachedCameras_ = std::move(list);
    updatingControls_ = true;
    SendMessageW(comboCamera_, CB_RESETCONTENT, 0, 0);

    if (cachedCameras_.empty()) {
        SendMessageW(comboCamera_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(GetStrings(config_.language).lblNoCamera));
        SendMessageW(comboCamera_, CB_SETCURSEL, 0, 0);
    } else {
        int selIdx = 0;
        for (size_t i = 0; i < cachedCameras_.size(); ++i) {
            SendMessageW(comboCamera_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(cachedCameras_[i].friendlyName.c_str()));
            if (!config_.cameraSymbolicLink.empty() && cachedCameras_[i].symbolicLink == config_.cameraSymbolicLink) {
                selIdx = static_cast<int>(i);
            }
        }
        SendMessageW(comboCamera_, CB_SETCURSEL, selIdx, 0);
    }
    updatingControls_ = false;
}

void MainWindow::PopulateMonitorDropdown(const std::vector<MonitorStatus>& monitors) {
    bool changed = (monitors.size() != cachedMonitors_.size());
    if (!changed) {
        for (size_t i = 0; i < monitors.size(); ++i) {
            if (monitors[i].key != cachedMonitors_[i].key || monitors[i].name != cachedMonitors_[i].name) {
                changed = true;
                break;
            }
        }
    }
    if (!changed && SendMessageW(comboMonitor_, CB_GETCOUNT, 0, 0) > 0) return;

    int prevSel = static_cast<int>(SendMessageW(comboMonitor_, CB_GETCURSEL, 0, 0));
    cachedMonitors_ = monitors;
    updatingControls_ = true;
    SendMessageW(comboMonitor_, CB_RESETCONTENT, 0, 0);

    const UiStrings& tr = GetStrings(config_.language);
    if (cachedMonitors_.empty()) {
        SendMessageW(comboMonitor_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(tr.lblNoDdcMonitor));
        SendMessageW(comboMonitor_, CB_SETCURSEL, 0, 0);
    } else {
        for (size_t i = 0; i < cachedMonitors_.size(); ++i) {
            const auto& m = cachedMonitors_[i];
            MonitorCalibration cal = config_.GetOrDefaultMonitor(m.key, m.isPrimary);
            std::wstring label = std::to_wstring(i + 1) + L". " + m.name;
            if (m.isPrimary) label += tr.lblPrimaryTag;
            label += L" — " + std::to_wstring(cal.maxNits) + L" nit";
            SendMessageW(comboMonitor_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        int sel = (prevSel >= 0 && prevSel < static_cast<int>(cachedMonitors_.size())) ? prevSel : 0;
        SendMessageW(comboMonitor_, CB_SETCURSEL, sel, 0);
    }
    updatingControls_ = false;
    LoadSelectedMonitorFields();
}

void MainWindow::LoadSelectedMonitorFields() {
    int sel = static_cast<int>(SendMessageW(comboMonitor_, CB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(cachedMonitors_.size())) return;

    const auto& m = cachedMonitors_[sel];
    MonitorCalibration cal = config_.GetOrDefaultMonitor(m.key, m.isPrimary);

    wchar_t buf[32];
    swprintf(buf, 32, L"%d", cal.maxNits);
    SetWindowTextW(editMaxNits_, buf);
    swprintf(buf, 32, L"%d", cal.minNits);
    SetWindowTextW(editMinNits_, buf);
    swprintf(buf, 32, L"%d", cal.offsetPercent);
    SetWindowTextW(editMonOffset_, buf);
}

void MainWindow::SaveSelectedMonitorFields() {
    int sel = static_cast<int>(SendMessageW(comboMonitor_, CB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(cachedMonitors_.size())) return;

    const auto& m = cachedMonitors_[sel];
    wchar_t buf[32] = {};

    MonitorCalibration cal;
    cal.key = m.key;

    GetWindowTextW(editMaxNits_, buf, 32);
    cal.maxNits = _wtoi(buf);
    GetWindowTextW(editMinNits_, buf, 32);
    cal.minNits = _wtoi(buf);
    GetWindowTextW(editMonOffset_, buf, 32);
    cal.offsetPercent = _wtoi(buf);

    config_.SetMonitorCalibration(cal);
    SaveAndPushConfig();

    // Update dropdown label with new maxNits and immediately re-apply DDC brightness
    cachedMonitors_.clear();
    PopulateMonitorDropdown(engine_.GetSnapshot().monitorStatuses);
    SendMessageW(comboMonitor_, CB_SETCURSEL, sel, 0);
    LoadSelectedMonitorFields();
    engine_.ForceApplyNow();
}

void MainWindow::RefreshLiveStatus() {
    const UiStrings& tr = GetStrings(config_.language);
    EngineSnapshot snap = engine_.GetSnapshot();
    PopulateCameraDropdown();
    PopulateMonitorDropdown(snap.monitorStatuses);

    std::wstring statusLine = std::wstring(tr.lblStatusPrefix) + GetStatusText(config_.language, snap.statusCode);
    if (!snap.cameraFormatInfo.empty()) {
        statusLine += L"  [" + snap.cameraFormatInfo + L"]";
    }
    SetWindowTextW(lblStatus_, statusLine.c_str());

    wchar_t buf[160];
    if (snap.hasReading) {
        if (snap.hasExposure) {
            swprintf(buf, 160, tr.lblAmbientFmtEv,
                     snap.rawAmbientPercent, snap.smoothedAmbientPercent, snap.exposureEv);
        } else {
            swprintf(buf, 160, tr.lblAmbientFmtNoEv,
                     snap.rawAmbientPercent, snap.smoothedAmbientPercent);
        }
        SetWindowTextW(lblAmbient_, buf);
        SendMessageW(barAmbient_, PBM_SETPOS, static_cast<WPARAM>(std::lround(snap.smoothedAmbientPercent)), 0);
    } else {
        SetWindowTextW(lblAmbient_, tr.lblAmbientEmpty);
        SendMessageW(barAmbient_, PBM_SETPOS, 0, 0);
    }

    if (snap.appliedBrightness >= 0) {
        if (config_.syncByNits && snap.targetNits > 0.0) {
            swprintf(buf, 160, tr.lblTargetNitsFmt,
                     snap.targetNits, snap.appliedBrightness, snap.targetBrightness);
        } else {
            swprintf(buf, 160, tr.lblBrightnessFmt,
                     snap.appliedBrightness, snap.targetBrightness);
        }
        SetWindowTextW(lblBrightness_, buf);
        SendMessageW(barBrightness_, PBM_SETPOS, snap.appliedBrightness, 0);
    } else {
        swprintf(buf, 160, tr.lblBrightnessEmptyFmt, snap.targetBrightness);
        SetWindowTextW(lblBrightness_, buf);
        SendMessageW(barBrightness_, PBM_SETPOS, 0, 0);
    }

    swprintf(buf, 160, tr.lblMonitorsPrefixFmt, snap.monitorCount);
    std::wstring monLine = buf;
    if (snap.monitorStatuses.empty()) {
        monLine += tr.lblNoDdcMonitor;
    } else {
        for (size_t i = 0; i < snap.monitorStatuses.size(); ++i) {
            if (i > 0) monLine += L"  |  ";
            monLine += snap.monitorStatuses[i].name;
            if (snap.monitorStatuses[i].isPrimary) monLine += tr.lblPrimaryTag;
            if (snap.monitorStatuses[i].currentPercent >= 0) {
                monLine += L": " + std::to_wstring(snap.monitorStatuses[i].currentPercent) + L"%";
            }
        }
    }
    SetWindowTextW(lblMonitors_, monLine.c_str());

    SetWindowTextW(btnPause_, snap.paused ? tr.btnResume : tr.btnPause);
    UpdateTrayTooltip(snap);
}

void MainWindow::OnSliderChanged(HWND slider) {
    if (updatingControls_) return;

    int pos = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
    if (slider == sldMin_) {
        config_.minBrightness = pos;
        if (config_.minBrightness > config_.maxBrightness) {
            config_.maxBrightness = config_.minBrightness;
        }
    } else if (slider == sldMax_) {
        config_.maxBrightness = pos;
        if (config_.maxBrightness < config_.minBrightness) {
            config_.minBrightness = config_.maxBrightness;
        }
    } else if (slider == sldOffset_) {
        config_.brightnessOffset = pos;
    } else if (slider == sldInterval_) {
        config_.sampleIntervalMs = pos * 100;
    } else if (slider == sldSmooth_) {
        config_.smoothingPercent = pos;
    } else if (slider == sldDeadband_) {
        config_.deadbandPercent = pos;
    }

    SyncControlsFromConfig();
    SaveAndPushConfig();
    if (slider == sldOffset_) {
        UpdateTrayIcon();
    }
}

void MainWindow::SaveAndPushConfig() {
    ConfigManager::Save(config_);
    engine_.UpdateConfig(config_);
}

void MainWindow::AddTrayIcon() {
    if (trayAdded_ || !hwnd_) return;

    if (trayIcon_) {
        DestroyIcon(trayIcon_);
        trayIcon_ = nullptr;
    }
    trayIcon_ = CreateOffsetTrayIcon(config_.brightnessOffset, config_.paused);
    lastTrayIconOffset_ = config_.brightnessOffset;
    lastTrayIconPaused_ = config_.paused;

    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = hwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = WM_TRAYICON;
    nid_.hIcon = trayIcon_ ? trayIcon_ : iconSmall_;
    wcscpy_s(nid_.szTip, GetStrings(config_.language).trayTipDefault);

    if (Shell_NotifyIconW(NIM_ADD, &nid_)) {
        trayAdded_ = true;
    }
}

void MainWindow::UpdateTrayIcon() {
    if (!trayAdded_) return;
    if (config_.brightnessOffset == lastTrayIconOffset_ && config_.paused == lastTrayIconPaused_) {
        return;
    }

    HICON newIcon = CreateOffsetTrayIcon(config_.brightnessOffset, config_.paused);
    if (!newIcon) return;

    HICON oldIcon = trayIcon_;
    trayIcon_ = newIcon;
    lastTrayIconOffset_ = config_.brightnessOffset;
    lastTrayIconPaused_ = config_.paused;

    nid_.uFlags = NIF_ICON;
    nid_.hIcon = trayIcon_;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);

    if (oldIcon && oldIcon != iconSmall_) {
        DestroyIcon(oldIcon);
    }
}

void MainWindow::UpdateTrayTooltip(const EngineSnapshot& snap) {
    if (!trayAdded_) return;
    const UiStrings& tr = GetStrings(config_.language);
    wchar_t tip[128];
    if (snap.paused) {
        swprintf(tip, 128, L"%ls", tr.trayTipPaused);
    } else if (snap.hasReading && snap.appliedBrightness >= 0) {
        swprintf(tip, 128, tr.trayTipActiveFmt,
                 snap.smoothedAmbientPercent, snap.appliedBrightness);
    } else {
        swprintf(tip, 128, tr.trayTipStatusFmt, GetStatusText(config_.language, snap.statusCode));
    }
    nid_.uFlags = NIF_TIP;
    wcsncpy_s(nid_.szTip, tip, _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void MainWindow::RemoveTrayIcon() {
    StopTrayHoverHook();
    if (!trayAdded_) return;
    Shell_NotifyIconW(NIM_DELETE, &nid_);
    trayAdded_ = false;
}

void MainWindow::StartTrayHoverHook() {
    if (!trayAdded_ || !hwnd_) return;

    NOTIFYICONIDENTIFIER nii = {};
    nii.cbSize = sizeof(nii);
    nii.hWnd = hwnd_;
    nii.uID = nid_.uID;
    RECT rc = {};
    if (FAILED(Shell_NotifyIconGetRect(&nii, &rc)) || IsRectEmpty(&rc)) {
        // Fallback: small 32x32 box around current cursor position
        POINT pt = {};
        GetCursorPos(&pt);
        rc = {pt.x - 16, pt.y - 16, pt.x + 16, pt.y + 16};
    }
    // Expand hit area slightly by 4px for comfortable scrolling
    InflateRect(&rc, 4, 4);
    trayIconRect_ = rc;

    if (!mouseHook_) {
        s_hookInstance_ = this;
        mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, hInst_, 0);
    }
    if (mouseHook_) {
        SetTimer(hwnd_, kTimerHoverWatch, 250, nullptr);
    }
}

void MainWindow::StopTrayHoverHook() {
    if (hwnd_) {
        KillTimer(hwnd_, kTimerHoverWatch);
    }
    if (mouseHook_) {
        UnhookWindowsHookEx(mouseHook_);
        mouseHook_ = nullptr;
    }
    if (s_hookInstance_ == this) {
        s_hookInstance_ = nullptr;
    }
}

LRESULT CALLBACK MainWindow::LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && wParam == WM_MOUSEWHEEL && s_hookInstance_ && s_hookInstance_->hwnd_) {
        const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        if (PtInRect(&s_hookInstance_->trayIconRect_, ms->pt)) {
            short delta = static_cast<short>(HIWORD(ms->mouseData));
            PostMessageW(s_hookInstance_->hwnd_, WM_TRAY_WHEEL, static_cast<WPARAM>(delta), 0);
            return 1; // Consume wheel event so background windows don't scroll
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

void MainWindow::HandleTrayWheel(int delta) {
    if (delta == 0) return;
    int notches = delta / WHEEL_DELTA;
    if (notches == 0) notches = (delta > 0) ? 1 : -1;

    int newOffset = std::clamp(config_.brightnessOffset + notches * kWheelOffsetStep, -30, 30);
    bool changed = (newOffset != config_.brightnessOffset);
    config_.brightnessOffset = newOffset;

    if (IsWindowVisible(hwnd_)) {
        SyncControlsFromConfig();
    }

    wchar_t buf[96];
    swprintf(buf, 96, GetStrings(config_.language).osdOffsetFmt, config_.brightnessOffset);
    ShowOffsetOsd(buf);

    if (changed) {
        UpdateTrayIcon();
        // Debounce DDC write & INI save slightly so fast scrolling stays buttery smooth
        SetTimer(hwnd_, kTimerWheelApply, 140, nullptr);
    }
}

void MainWindow::ShowOffsetOsd(const std::wstring& text) {
    osdText_ = text;
    int osdW = S(215);
    int osdH = S(34);

    if (!osdHwnd_) {
        osdHwnd_ = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            kOsdWindowClass,
            nullptr,
            WS_POPUP,
            0, 0, osdW, osdH,
            hwnd_, nullptr, hInst_, this);
    }
    if (!osdHwnd_) return;

    // Position neatly above (or near) the tray icon, clamped to screen bounds
    int cx = (trayIconRect_.left + trayIconRect_.right) / 2;
    int x = cx - osdW / 2;
    int y = trayIconRect_.top - osdH - S(8);

    RECT workArea = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    int scrW = GetSystemMetrics(SM_CXSCREEN);
    if (x + osdW > scrW - S(8)) x = scrW - osdW - S(8);
    if (x < S(8)) x = S(8);
    if (y < S(8)) y = trayIconRect_.bottom + S(8);

    SetWindowPos(osdHwnd_, HWND_TOPMOST, x, y, osdW, osdH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(osdHwnd_, nullptr, TRUE);
    SetTimer(hwnd_, kTimerOsdHide, 1300, nullptr);
}

void MainWindow::HideOffsetOsd() {
    if (hwnd_) {
        KillTimer(hwnd_, kTimerOsdHide);
    }
    if (osdHwnd_) {
        ShowWindow(osdHwnd_, SW_HIDE);
    }
}

LRESULT CALLBACK MainWindow::OsdWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (msg == WM_PAINT && self) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);

        // Clean dark pill matching Windows 11 taskbar flyout style
        HBRUSH bg = CreateSolidBrush(RGB(30, 41, 59));
        HBRUSH border = CreateSolidBrush(RGB(56, 189, 248));
        FillRect(hdc, &rc, bg);
        FrameRect(hdc, &rc, border);
        DeleteObject(bg);
        DeleteObject(border);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(248, 250, 252));
        HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, self->fontBold_ ? self->fontBold_ : self->font_));
        DrawTextW(hdc, self->osdText_.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (oldFont) SelectObject(hdc, oldFont);

        EndPaint(hwnd, &ps);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void MainWindow::ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    const UiStrings& tr = GetStrings(config_.language);
    EngineSnapshot snap = engine_.GetSnapshot();
    AppendMenuW(menu, MF_STRING, IDM_TRAY_OPEN, tr.trayMenuOpen);
    SetMenuDefaultItem(menu, IDM_TRAY_OPEN, FALSE);
    AppendMenuW(menu, MF_STRING | (snap.paused ? MF_CHECKED : 0), IDM_TRAY_PAUSE,
                snap.paused ? tr.trayMenuResume : tr.trayMenuPause);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_REFRESH, tr.trayMenuRefresh);
    AppendMenuW(menu, MF_STRING | (config_.startWithWindows ? MF_CHECKED : 0), IDM_TRAY_AUTOSTART,
                tr.trayMenuAutoStart);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, tr.trayMenuExit);

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

LRESULT CALLBACK MainWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->WndProc(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        trayAdded_ = false;
        AddTrayIcon();
        return 0;
    }

    switch (msg) {
    case WM_CREATE:
        CreateControls();
        return 0;

    case WM_TIMER:
        if (wParam == kTimerUiRefresh && IsWindowVisible(hwnd_)) {
            RefreshLiveStatus();
        } else if (wParam == kTimerHoverWatch) {
            POINT pt = {};
            GetCursorPos(&pt);
            if (!PtInRect(&trayIconRect_, pt)) {
                StopTrayHoverHook();
            }
        } else if (wParam == kTimerWheelApply) {
            KillTimer(hwnd_, kTimerWheelApply);
            SaveAndPushConfig();
            engine_.ForceApplyNow();
            UpdateTrayTooltip(engine_.GetSnapshot());
        } else if (wParam == kTimerOsdHide) {
            HideOffsetOsd();
        }
        return 0;

    case WM_TRAY_WHEEL:
        HandleTrayWheel(static_cast<short>(wParam));
        return 0;

    case WM_HSCROLL:
        if (lParam != 0) {
            OnSliderChanged(reinterpret_cast<HWND>(lParam));
        }
        return 0;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == IDC_COMBO_CAMERA && code == CBN_SELCHANGE && !updatingControls_) {
            int sel = static_cast<int>(SendMessageW(comboCamera_, CB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < static_cast<int>(cachedCameras_.size())) {
                config_.cameraSymbolicLink = cachedCameras_[sel].symbolicLink;
                SaveAndPushConfig();
            }
        } else if (id == IDC_BTN_REFRESH || id == IDM_TRAY_REFRESH) {
            engine_.RequestRefreshDevices();
        } else if (id == IDC_CHK_SYNCNITS && !updatingControls_) {
            config_.syncByNits = (SendMessageW(chkSyncNits_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SaveAndPushConfig();
            engine_.ForceApplyNow();
        } else if (id == IDC_COMBO_MONITOR && code == CBN_SELCHANGE && !updatingControls_) {
            LoadSelectedMonitorFields();
        } else if (id == IDC_BTN_SAVEMON) {
            SaveSelectedMonitorFields();
        } else if (id == IDC_CHK_EXPOSURE && !updatingControls_) {
            config_.useExposureComp = (SendMessageW(chkExposure_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SaveAndPushConfig();
        } else if (id == IDC_CHK_STARTMIN && !updatingControls_) {
            config_.startMinimized = (SendMessageW(chkStartMin_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SaveAndPushConfig();
        } else if (id == IDC_COMBO_LANGUAGE && code == CBN_SELCHANGE && !updatingControls_) {
            int sel = static_cast<int>(SendMessageW(comboLanguage_, CB_GETCURSEL, 0, 0));
            config_.language = (sel == 1) ? AppLanguage::Vi : AppLanguage::En;
            SaveAndPushConfig();
            ApplyLanguage();
        } else if ((id == IDC_CHK_AUTOSTART && !updatingControls_) || id == IDM_TRAY_AUTOSTART) {
            bool enable = (id == IDM_TRAY_AUTOSTART)
                ? !config_.startWithWindows
                : (SendMessageW(chkAutoStart_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            if (ConfigManager::SetAutoStart(enable)) {
                config_.startWithWindows = enable;
                SyncControlsFromConfig();
            }
        } else if (id == IDC_BTN_PAUSE || id == IDM_TRAY_PAUSE) {
            config_.paused = !config_.paused;
            SaveAndPushConfig();
            SyncControlsFromConfig();
            UpdateTrayIcon();
            RefreshLiveStatus();
        } else if (id == IDC_BTN_APPLY) {
            if (config_.paused) {
                config_.paused = false;
                SaveAndPushConfig();
                SyncControlsFromConfig();
                UpdateTrayIcon();
            }
            engine_.ForceApplyNow();
        } else if (id == IDC_BTN_HIDE) {
            HideToTray();
        } else if (id == IDM_TRAY_OPEN) {
            ShowWindowToFront();
        } else if (id == IDM_TRAY_EXIT) {
            DestroyWindow(hwnd_);
        }
        return 0;
    }

    case WM_TRAYICON:
        if (lParam == WM_MOUSEMOVE) {
            StartTrayHoverHook();
        } else if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
            StopTrayHoverHook();
            if (IsWindowVisible(hwnd_)) {
                HideToTray();
            } else {
                ShowWindowToFront();
            }
        } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            StopTrayHoverHook();
            ShowTrayMenu();
        }
        return 0;

    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) {
            HideToTray();
            return 0;
        }
        break;

    case WM_CLOSE:
        // Clicking X hides to System Tray; use Tray -> Thoát to exit.
        HideToTray();
        return 0;

    case WM_DISPLAYCHANGE:
        engine_.RequestRefreshDevices();
        return 0;

    case WM_POWERBROADCAST:
        if (wParam == PBT_APMSUSPEND) {
            engine_.SetDisplayOff(true);
        } else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
            engine_.SetDisplayOff(false);
            engine_.RequestRefreshDevices();
        } else if (wParam == PBT_POWERSETTINGCHANGE && lParam != 0) {
            auto* ps = reinterpret_cast<POWERBROADCAST_SETTING*>(lParam);
            if (IsEqualGUID(ps->PowerSetting, kGuidConsoleDisplayState) && ps->DataLength >= sizeof(DWORD)) {
                DWORD state = *reinterpret_cast<DWORD*>(ps->Data);
                // 0 = display off, 1 = on, 2 = dimmed
                engine_.SetDisplayOff(state == 0);
                if (state == 1) {
                    engine_.RequestRefreshDevices();
                }
            }
        }
        return TRUE;

    case WM_DESTROY:
        KillTimer(hwnd_, kTimerUiRefresh);
        KillTimer(hwnd_, kTimerHoverWatch);
        KillTimer(hwnd_, kTimerWheelApply);
        HideOffsetOsd();
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}
