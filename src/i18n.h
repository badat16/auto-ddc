#pragma once

#include <string>

enum class AppLanguage : int {
    En = 0,
    Vi = 1
};

enum class EngineStatusCode : int {
    Initializing = 0,
    Active,
    ActiveNoDdc,
    Paused,
    DisplayOff,
    CameraUnavailable,
    CameraSignalLost,
    CameraNotOpen,
    CameraBufferError,
    CameraLumaError
};

struct UiStrings {
    const wchar_t* windowTitle;
    const wchar_t* grpStatus;
    const wchar_t* grpCamera;
    const wchar_t* grpMonitorCal;
    const wchar_t* grpTuning;

    const wchar_t* lblStatusPrefix;
    const wchar_t* lblAmbientEmpty;
    const wchar_t* lblAmbientFmtEv;
    const wchar_t* lblAmbientFmtNoEv;
    const wchar_t* lblTargetNitsFmt;
    const wchar_t* lblBrightnessFmt;
    const wchar_t* lblBrightnessEmptyFmt;
    const wchar_t* lblMonitorsPrefixFmt;
    const wchar_t* lblNoDdcMonitor;
    const wchar_t* lblNoCamera;
    const wchar_t* lblPrimaryTag;

    const wchar_t* btnRefresh;
    const wchar_t* chkSyncNits;
    const wchar_t* lblMaxNit;
    const wchar_t* lblMinNit;
    const wchar_t* lblMonOffset;
    const wchar_t* btnSaveMon;

    const wchar_t* lblMinBright;
    const wchar_t* lblMaxBright;
    const wchar_t* lblOffset;
    const wchar_t* lblInterval;
    const wchar_t* lblSmooth;
    const wchar_t* lblDeadband;

    const wchar_t* chkExposure;
    const wchar_t* chkAutoStart;
    const wchar_t* chkStartMin;
    const wchar_t* lblLanguage;

    const wchar_t* btnPause;
    const wchar_t* btnResume;
    const wchar_t* btnApply;
    const wchar_t* btnHide;

    const wchar_t* trayTipDefault;
    const wchar_t* trayTipPaused;
    const wchar_t* trayTipActiveFmt;
    const wchar_t* trayTipStatusFmt;
    const wchar_t* trayMenuOpen;
    const wchar_t* trayMenuPause;
    const wchar_t* trayMenuResume;
    const wchar_t* trayMenuRefresh;
    const wchar_t* trayMenuAutoStart;
    const wchar_t* trayMenuExit;

    const wchar_t* osdOffsetFmt;
};

inline const UiStrings& GetStrings(AppLanguage lang) {
    static constexpr UiStrings kEn = {
        L"AutoDDC — Ambient Screen Brightness",
        L"Live Status",
        L"Camera Sensor",
        L"Per-Monitor Luminance Matching (nits)",
        L"Auto-Brightness Tuning",

        L"Status: ",
        L"Ambient light: --%",
        L"Ambient light: %.0f%% (smoothed: %.0f%% | EV: %ld)",
        L"Ambient light: %.0f%% (smoothed: %.0f%%)",
        L"Target luminance: ~%.0f nit  (level: %d%% -> %d%%)",
        L"Screen brightness (DDC): %d%%  (target: %d%%)",
        L"Screen brightness (DDC): --%%  (target: %d%%)",
        L"DDC/CI monitors (%d): ",
        L"No DDC/CI monitors detected",
        L"(No camera detected)",
        L" (Primary)",

        L"Rescan",
        L"Sync by nits (ceiling = brightest monitor)",
        L"Max nit:",
        L"Min nit:",
        L"Offset:",
        L"Save",

        L"Min brightness:",
        L"Max brightness:",
        L"Brightness offset:",
        L"Sample interval (s):",
        L"Smoothing:",
        L"Deadband (anti-flicker):",

        L"Camera auto-exposure compensation (recommended)",
        L"Start with Windows",
        L"Start minimized to tray",
        L"Language:",

        L"Pause",
        L"Resume",
        L"Apply Now",
        L"Hide to Tray",

        L"AutoDDC — Ambient Screen Brightness",
        L"AutoDDC — Paused",
        L"AutoDDC — Ambient: %.0f%% -> Screen: %d%%",
        L"AutoDDC — %ls",
        L"Open Control Panel",
        L"Pause Auto-Brightness",
        L"Resume Auto-Brightness",
        L"Rescan Monitors && Cameras",
        L"Start with Windows",
        L"Exit",

        L"AutoDDC  •  Offset: %+d%%"
    };

    static constexpr UiStrings kVi = {
        L"AutoDDC — Độ sáng màn hình tự động",
        L"Trạng thái trực tiếp",
        L"Cảm biến Camera",
        L"Cân bằng độ sáng từng màn hình (nit)",
        L"Tinh chỉnh tự động",

        L"Trạng thái: ",
        L"Ánh sáng môi trường: --%",
        L"Ánh sáng môi trường: %.0f%% (mượt: %.0f%% | EV: %ld)",
        L"Ánh sáng môi trường: %.0f%% (mượt: %.0f%%)",
        L"Độ sáng mục tiêu: ~%.0f nit  (mức chung: %d%% -> %d%%)",
        L"Độ sáng màn hình (DDC): %d%%  (mục tiêu: %d%%)",
        L"Độ sáng màn hình (DDC): --%%  (mục tiêu: %d%%)",
        L"Màn hình DDC/CI (%d): ",
        L"Không tìm thấy màn hình hỗ trợ DDC/CI",
        L"(Không tìm thấy camera)",
        L" (Chính)",

        L"Quét lại",
        L"Đồng bộ theo nit (khóa trần theo màn sáng nhất)",
        L"Max nit:",
        L"Min nit:",
        L"Bù (%):",
        L"Lưu màn",

        L"Độ sáng tối thiểu (Min):",
        L"Độ sáng tối đa (Max):",
        L"Bù độ sáng (Offset):",
        L"Chu kỳ lấy mẫu (giây):",
        L"Độ mượt chuyển đổi:",
        L"Chống nhấp nháy:",

        L"Bù phơi sáng tự động của camera (chính xác hơn)",
        L"Khởi động cùng Windows",
        L"Thu gọn xuống Tray khi mở",
        L"Ngôn ngữ:",

        L"Tạm dừng",
        L"Tiếp tục",
        L"Áp dụng ngay",
        L"Ẩn xuống Tray",

        L"AutoDDC — Độ sáng màn hình tự động",
        L"AutoDDC — Tạm dừng",
        L"AutoDDC — Ánh sáng: %.0f%% -> Màn hình: %d%%",
        L"AutoDDC — %ls",
        L"Mở bảng điều khiển",
        L"Tạm dừng tự động",
        L"Tiếp tục tự động",
        L"Quét lại màn hình && camera",
        L"Khởi động cùng Windows",
        L"Thoát",

        L"AutoDDC  •  Bù độ sáng: %+d%%"
    };

    return (lang == AppLanguage::Vi) ? kVi : kEn;
}

inline const wchar_t* GetStatusText(AppLanguage lang, EngineStatusCode code) {
    if (lang == AppLanguage::Vi) {
        switch (code) {
        case EngineStatusCode::Initializing:      return L"Đang khởi tạo...";
        case EngineStatusCode::Active:            return L"Đang hoạt động";
        case EngineStatusCode::ActiveNoDdc:       return L"Đang đo ánh sáng (chưa có màn hình DDC/CI)";
        case EngineStatusCode::Paused:            return L"Đang tạm dừng";
        case EngineStatusCode::DisplayOff:        return L"Màn hình đang tắt (chờ)";
        case EngineStatusCode::CameraUnavailable: return L"Không mở được camera (đang bận hoặc chưa cắm) — thử lại sau 4s";
        case EngineStatusCode::CameraSignalLost:  return L"Mất tín hiệu camera (có thể ứng dụng khác đang dùng)";
        case EngineStatusCode::CameraNotOpen:     return L"Camera chưa mở";
        case EngineStatusCode::CameraBufferError: return L"Lỗi đọc bộ đệm khung hình";
        case EngineStatusCode::CameraLumaError:   return L"Không thể tính độ sáng khung hình";
        }
    }
    switch (code) {
    case EngineStatusCode::Initializing:      return L"Initializing...";
    case EngineStatusCode::Active:            return L"Active";
    case EngineStatusCode::ActiveNoDdc:       return L"Measuring light (no DDC/CI monitors)";
    case EngineStatusCode::Paused:            return L"Paused";
    case EngineStatusCode::DisplayOff:        return L"Display off (standby)";
    case EngineStatusCode::CameraUnavailable: return L"Cannot open camera (busy or unplugged) — retrying in 4s";
    case EngineStatusCode::CameraSignalLost:  return L"Camera signal lost (may be in use by another app)";
    case EngineStatusCode::CameraNotOpen:     return L"Camera not open";
    case EngineStatusCode::CameraBufferError: return L"Frame buffer read error";
    case EngineStatusCode::CameraLumaError:   return L"Failed to compute frame luminance";
    }
    return L"";
}
