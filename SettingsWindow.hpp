#pragma once
#include <filesystem>

// ============================================================================
// Settings Window (native Win32, runs on the tray thread)
// ============================================================================
// Edits settings.ini through a form. Saving writes the file, and the main
// thread's settings watcher applies the change, exactly like a manual edit.
namespace SettingsWindow {
    // Opens the window, or brings it to the front if it's already open.
    // icon: HICON for the title bar (may be null)
    void open(const std::filesystem::path& settingsPath, void* icon);

    // Keyboard navigation (Tab, Enter, Esc); call from the thread's message
    // loop with a MSG*. Returns true if the message was consumed.
    bool preTranslateMessage(void* msg);

    void close();

    // Opens settings.ini in the user's text editor
    void openSettingsFile(const std::filesystem::path& settingsPath);
}
