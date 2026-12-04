#pragma once
#include <SFML/Graphics/Image.hpp>
#include <SFML/Graphics/Rect.hpp>
#include <SFML/Graphics/Color.hpp>
#include <atomic>
#include <filesystem>
#include <future>
#include <mutex>
#include <thread>

// ============================================================================
// System Tray Icon & Global Hotkeys
// ============================================================================
// Runs a hidden window on its own thread that owns the tray icon, its menu, and
// the Ctrl+Alt hotkeys. User actions are queued as Command bits for the main
// loop to apply, so the SFML windows are only ever touched from the main thread.
class TrayController {
public:
    enum Command : unsigned int {
        CmdPlayPause      = 1u << 0,
        CmdNext           = 1u << 1,
        CmdPrevious       = 1u << 2,
        CmdToggleSource   = 1u << 3,
        CmdSourceSystem   = 1u << 4,
        CmdSourceLocal    = 1u << 5,
        CmdToggleTotoro   = 1u << 6,
        CmdToggleCatbus   = 1u << 7,
        CmdResetPositions = 1u << 8,
        CmdQuit           = 1u << 9
    };

    // Ctrl+Alt+<key> virtual-key codes; 0 disables that hotkey
    struct Hotkeys {
        unsigned int playPause    = 0;
        unsigned int next         = 0;
        unsigned int previous     = 0;
        unsigned int toggleSource = 0;
        bool operator==(const Hotkeys& o) const {
            return playPause == o.playPause && next == o.next &&
                   previous == o.previous && toggleSource == o.toggleSource;
        }
        bool operator!=(const Hotkeys& o) const { return !(*this == o); }
    };

    TrayController() = default;
    ~TrayController();
    TrayController(const TrayController&) = delete;
    TrayController& operator=(const TrayController&) = delete;

    // icon: frame of a chroma-keyed sprite sheet to shrink into the tray icon
    bool start(const sf::Image& iconSheet, sf::IntRect iconFrame, sf::Color chromaKey,
               const Hotkeys& hotkeys, std::filesystem::path settingsPath);
    void stop();

    void setHotkeys(const Hotkeys& hotkeys);
    void setMenuState(bool localSource, bool totoroVisible, bool catbusVisible);
    unsigned int takeCommands() { return m_commands.exchange(0); }

    // "Start with Windows" (HKCU Run key)
    static bool isStartWithWindowsEnabled();
    static bool setStartWithWindows(bool enabled);
    static void refreshStartWithWindowsPath(); // Keeps the entry valid if the exe moved

    // Asks an already-running copy to show its settings window (second launch)
    static bool openSettingsInRunningInstance();

    // Internal: the tray window's message handler (tray thread only). Win32 types
    // are spelled out as plain integers so this header stays free of <windows.h>.
    long long handleMessage(void* hwnd, unsigned int msg, unsigned long long wParam, long long lParam);

private:
    void run(std::promise<bool> ready);
    void addIcon();
    void showMenu();
    void registerHotkeys();
    void unregisterHotkeys();
    void onMenuCommand(unsigned int id);

    std::thread              m_thread;
    std::atomic<void*>       m_hwnd{nullptr};
    void*                    m_icon = nullptr;    // HICON
    unsigned int             m_taskbarCreatedMsg = 0;
    std::filesystem::path    m_settingsPath;

    std::mutex               m_hotkeyMutex;
    Hotkeys                  m_hotkeys;           // Guarded by m_hotkeyMutex

    std::atomic<bool>        m_localSource{false};
    std::atomic<bool>        m_totoroVisible{true};
    std::atomic<bool>        m_catbusVisible{true};
    std::atomic<unsigned int> m_commands{0};
};
