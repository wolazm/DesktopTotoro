#include "DesktopCompanion.hpp"
#include "Utils.hpp"
#include <windows.h>
#include <iostream>
#include <vector>

namespace {
    // Assets load relative to the working directory. Launched from the Run key,
    // a shortcut, or another folder, that isn't the exe's folder, so fix it up.
    void useExeFolderAsWorkingDirectory() {
        std::vector<wchar_t> path(32768);
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0 || length >= path.size()) return;

        std::wstring folder(path.data(), length);
        const auto slash = folder.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            folder.resize(slash);
            SetCurrentDirectoryW(folder.c_str());
        }
    }
}

// ============================================================================
// Program Entry Point
// ============================================================================
int main() {
    // One companion per user session: a second copy would fight over the
    // global hotkeys and add a duplicate tray icon
    HANDLE instanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\DesktopTotoro.SingleInstance");
    if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        // Launching again (e.g. from the Start menu) opens the running copy's settings
        TrayController::openSettingsInRunningInstance();
        std::cout << "[Info] Totoro Companion is already running; opened its settings." << std::endl;
        CloseHandle(instanceMutex);
        return 0;
    }

    useExeFolderAsWorkingDirectory();

    // Draw at the monitor's real resolution instead of letting Windows scale us
    enablePerMonitorDpiAwareness();

    int exitCode = 0;
    {
        DesktopCompanion app;
        if (app.initialize()) {
            app.run();
        } else {
            exitCode = -1;
        }
    }

    if (instanceMutex) CloseHandle(instanceMutex);
    return exitCode;
}
