#include "brightness_engine.h"
#include "config.h"
#include "ui_window.h"

#include <windows.h>
#include <commctrl.h>
#include <cstring>

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR lpCmdLine, int) {
    // Enforce single instance so multiple copies don't fight over the webcam & DDC bus.
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\AutoDDCBrightnessSingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"AutoDDCMainWindowClass", nullptr);
        if (existing) {
            ShowWindow(existing, SW_SHOW);
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icc);

    AppConfig cfg = ConfigManager::Load();

    bool argMinimized = (lpCmdLine && wcsstr(lpCmdLine, L"--minimized") != nullptr);
    bool startHidden = argMinimized || cfg.startMinimized;

    BrightnessEngine engine;
    engine.Start(cfg);

    MainWindow window(hInst, engine, cfg);
    if (!window.Create(startHidden)) {
        engine.Stop();
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    engine.Stop();
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
