#include "Tray.hpp"
#include "SettingsWindow.hpp"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {
    constexpr UINT WM_TRAY_ICON      = WM_APP + 1; // Tray icon mouse events
    constexpr UINT WM_TRAY_HOTKEYS   = WM_APP + 2; // Re-register hotkeys after a settings change
    constexpr UINT WM_TRAY_SETTINGS  = WM_APP + 3; // Open the settings window (sent by a second launch)
    constexpr UINT TRAY_ICON_ID      = 1;
    constexpr wchar_t WINDOW_CLASS[] = L"DesktopTotoroTray";
    constexpr wchar_t TOOLTIP[]      = L"Totoro Companion";

    constexpr wchar_t RUN_KEY[]   = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr wchar_t RUN_VALUE[] = L"DesktopTotoro";

    enum MenuId : UINT {
        ID_PLAY_PAUSE = 1, ID_NEXT, ID_PREVIOUS,
        ID_SOURCE_SYSTEM, ID_SOURCE_LOCAL,
        ID_SHOW_TOTORO, ID_SHOW_CATBUS, ID_RESET_POSITIONS,
        ID_START_WITH_WINDOWS, ID_EDIT_SETTINGS, ID_QUIT
    };

    // Each hotkey id is also its Command bit, so WM_HOTKEY maps straight onto m_commands
    struct HotkeyBinding { int id; unsigned int TrayController::Hotkeys::*key; const char* action; };
    const HotkeyBinding HOTKEY_BINDINGS[] = {
        { TrayController::CmdPlayPause,    &TrayController::Hotkeys::playPause,    "play/pause" },
        { TrayController::CmdNext,         &TrayController::Hotkeys::next,         "next track" },
        { TrayController::CmdPrevious,     &TrayController::Hotkeys::previous,     "previous track" },
        { TrayController::CmdToggleSource, &TrayController::Hotkeys::toggleSource, "switch music source" },
    };

    LRESULT CALLBACK trayWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* tray = reinterpret_cast<TrayController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (tray) return static_cast<LRESULT>(tray->handleMessage(hwnd, msg, wParam, lParam));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    std::wstring exeCommandLine() {
        std::vector<wchar_t> path(32768);
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        return L"\"" + std::wstring(path.data(), length) + L"\"";
    }

    std::wstring menuLabel(const wchar_t* text, unsigned int hotkey) {
        std::wstring label = text;
        if (hotkey) {
            label += L"\tCtrl+Alt+";
            label += static_cast<wchar_t>(hotkey);
        }
        return label;
    }

    // Shrinks the visible part of a sprite frame into a square 32x32 alpha icon.
    // Area-averages so the large sprite stays recognizable at tray size.
    HICON createIconFromFrame(const sf::Image& sheet, sf::IntRect frame, sf::Color key) {
        constexpr int SIZE = 32;
        const int width  = static_cast<int>(sheet.getSize().x);
        const int height = static_cast<int>(sheet.getSize().y);
        const std::uint8_t* pixels = sheet.getPixelsPtr();
        if (!pixels) return nullptr;

        const int fx0 = std::clamp(frame.position.x, 0, width);
        const int fy0 = std::clamp(frame.position.y, 0, height);
        const int fx1 = std::clamp(frame.position.x + frame.size.x, 0, width);
        const int fy1 = std::clamp(frame.position.y + frame.size.y, 0, height);

        auto isOpaque = [&](int x, int y) {
            if (x < fx0 || y < fy0 || x >= fx1 || y >= fy1) return false;
            const std::uint8_t* p = pixels + 4 * (static_cast<std::size_t>(y) * width + x);
            return p[3] > 0 && !(p[0] == key.r && p[1] == key.g && p[2] == key.b);
        };

        // Crop to the character itself, then center it in a square
        int minX = fx1, minY = fy1, maxX = fx0 - 1, maxY = fy0 - 1;
        for (int y = fy0; y < fy1; ++y) {
            for (int x = fx0; x < fx1; ++x) {
                if (!isOpaque(x, y)) continue;
                minX = std::min(minX, x); maxX = std::max(maxX, x);
                minY = std::min(minY, y); maxY = std::max(maxY, y);
            }
        }
        if (maxX < minX) return nullptr;

        const int side = std::max(maxX - minX + 1, maxY - minY + 1);
        const int left = minX - (side - (maxX - minX + 1)) / 2;
        const int top  = minY - (side - (maxY - minY + 1)) / 2;

        std::vector<std::uint32_t> bgra(SIZE * SIZE, 0);
        for (int dy = 0; dy < SIZE; ++dy) {
            const int sy0 = top + dy * side / SIZE;
            const int sy1 = std::max(sy0 + 1, top + (dy + 1) * side / SIZE);
            for (int dx = 0; dx < SIZE; ++dx) {
                const int sx0 = left + dx * side / SIZE;
                const int sx1 = std::max(sx0 + 1, left + (dx + 1) * side / SIZE);

                std::uint64_t r = 0, g = 0, b = 0, opaque = 0, total = 0;
                for (int y = sy0; y < sy1; ++y) {
                    for (int x = sx0; x < sx1; ++x) {
                        ++total;
                        if (!isOpaque(x, y)) continue;
                        const std::uint8_t* p = pixels + 4 * (static_cast<std::size_t>(y) * width + x);
                        r += p[0]; g += p[1]; b += p[2];
                        ++opaque;
                    }
                }
                if (opaque == 0) continue;
                const std::uint32_t a = static_cast<std::uint32_t>(opaque * 255 / total);
                bgra[dy * SIZE + dx] = (a << 24) |
                                       (static_cast<std::uint32_t>(r / opaque) << 16) |
                                       (static_cast<std::uint32_t>(g / opaque) << 8) |
                                        static_cast<std::uint32_t>(b / opaque);
            }
        }

        BITMAPINFO info{};
        info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth       = SIZE;
        info.bmiHeader.biHeight      = -SIZE; // Top-down rows
        info.bmiHeader.biPlanes      = 1;
        info.bmiHeader.biBitCount    = 32;
        info.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HBITMAP color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!color) return nullptr;
        std::memcpy(bits, bgra.data(), bgra.size() * sizeof(std::uint32_t));

        const std::vector<BYTE> maskBits(SIZE * SIZE / 8, 0); // Alpha channel does the masking
        HBITMAP mask = CreateBitmap(SIZE, SIZE, 1, 1, maskBits.data());

        ICONINFO iconInfo{};
        iconInfo.fIcon    = TRUE;
        iconInfo.hbmMask  = mask;
        iconInfo.hbmColor = color;
        HICON icon = CreateIconIndirect(&iconInfo);

        DeleteObject(mask);
        DeleteObject(color);
        return icon;
    }
}

// =============================================================================
// Lifecycle
// =============================================================================

TrayController::~TrayController() {
    stop();
}

bool TrayController::start(const sf::Image& iconSheet, sf::IntRect iconFrame, sf::Color chromaKey,
                           const Hotkeys& hotkeys, std::filesystem::path settingsPath) {
    if (m_thread.joinable()) return true;

    m_icon         = createIconFromFrame(iconSheet, iconFrame, chromaKey);
    m_hotkeys      = hotkeys;
    m_settingsPath = std::move(settingsPath);

    std::promise<bool> ready;
    std::future<bool> started = ready.get_future();
    m_thread = std::thread(&TrayController::run, this, std::move(ready));

    // Wait until the window exists so stop()/setHotkeys() always have a target
    return started.get();
}

void TrayController::stop() {
    if (m_thread.joinable()) {
        if (HWND hwnd = static_cast<HWND>(m_hwnd.load())) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
        m_thread.join();
    }
    m_hwnd = nullptr;

    if (m_icon) {
        DestroyIcon(static_cast<HICON>(m_icon));
        m_icon = nullptr;
    }
}

void TrayController::run(std::promise<bool> ready) {
    HINSTANCE instance = GetModuleHandleW(nullptr);

    // The settings window's folder picker is a COM object
    const bool comReady = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));

    WNDCLASSEXW windowClass{};
    windowClass.cbSize        = sizeof(windowClass);
    windowClass.lpfnWndProc   = trayWindowProc;
    windowClass.hInstance     = instance;
    windowClass.lpszClassName = WINDOW_CLASS;
    RegisterClassExW(&windowClass); // Fails harmlessly if already registered

    // Explorer broadcasts this after it restarts; the tray icon must be re-added
    m_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    // A hidden top-level window (not HWND_MESSAGE) so it receives that broadcast
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, WINDOW_CLASS, TOOLTIP, WS_POPUP,
                                0, 0, 0, 0, nullptr, nullptr, instance, this);
    if (!hwnd) {
        std::cerr << "[Warning] Could not create the tray icon window; tray and hotkeys disabled." << std::endl;
        if (comReady) CoUninitialize();
        ready.set_value(false);
        return;
    }
    m_hwnd = hwnd;

    registerHotkeys();
    addIcon();
    ready.set_value(true);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (SettingsWindow::preTranslateMessage(&msg)) continue; // Tab/Enter/Esc in the form
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (comReady) CoUninitialize();
}

// =============================================================================
// Tray Window Messages (tray thread)
// =============================================================================

long long TrayController::handleMessage(void* window, unsigned int msg, unsigned long long wParam, long long lParam) {
    HWND hwnd = static_cast<HWND>(window);

    switch (msg) {
        case WM_TRAY_ICON:
            // Legacy (version 0) callback: lParam is the mouse message
            if (lParam == WM_LBUTTONUP || lParam == WM_RBUTTONUP) showMenu();
            return 0;

        case WM_HOTKEY:
            m_commands.fetch_or(static_cast<unsigned int>(wParam));
            return 0;

        case WM_TRAY_HOTKEYS:
            unregisterHotkeys();
            registerHotkeys();
            return 0;

        case WM_TRAY_SETTINGS:
            SettingsWindow::open(m_settingsPath, m_icon);
            return 0;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY: {
            SettingsWindow::close();
            NOTIFYICONDATAW data{};
            data.cbSize = sizeof(data);
            data.hWnd   = hwnd;
            data.uID    = TRAY_ICON_ID;
            Shell_NotifyIconW(NIM_DELETE, &data);
            unregisterHotkeys();
            PostQuitMessage(0);
            return 0;
        }

        default:
            if (msg == m_taskbarCreatedMsg && m_taskbarCreatedMsg != 0) {
                addIcon();
                return 0;
            }
            break;
    }

    return DefWindowProcW(hwnd, msg, static_cast<WPARAM>(wParam), static_cast<LPARAM>(lParam));
}

void TrayController::addIcon() {
    NOTIFYICONDATAW data{};
    data.cbSize           = sizeof(data);
    data.hWnd             = static_cast<HWND>(m_hwnd.load());
    data.uID              = TRAY_ICON_ID;
    data.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    data.uCallbackMessage = WM_TRAY_ICON;
    data.hIcon            = m_icon ? static_cast<HICON>(m_icon) : LoadIconW(nullptr, MAKEINTRESOURCEW(32512)) /* IDI_APPLICATION */;
    wcsncpy_s(data.szTip, TOOLTIP, _TRUNCATE);

    if (!Shell_NotifyIconW(NIM_ADD, &data)) {
        Shell_NotifyIconW(NIM_MODIFY, &data); // Already present (e.g. duplicate TaskbarCreated)
    }
}

void TrayController::registerHotkeys() {
    Hotkeys keys;
    {
        std::lock_guard<std::mutex> lock(m_hotkeyMutex);
        keys = m_hotkeys;
    }

    HWND hwnd = static_cast<HWND>(m_hwnd.load());
    for (const auto& binding : HOTKEY_BINDINGS) {
        const unsigned int key = keys.*binding.key;
        if (key == 0) continue;
        if (!RegisterHotKey(hwnd, binding.id, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, key)) {
            std::cerr << "[Warning] Ctrl+Alt+" << static_cast<char>(key) << " (" << binding.action
                      << ") is already in use; that global hotkey is disabled." << std::endl;
        }
    }
}

void TrayController::unregisterHotkeys() {
    HWND hwnd = static_cast<HWND>(m_hwnd.load());
    for (const auto& binding : HOTKEY_BINDINGS) {
        UnregisterHotKey(hwnd, binding.id);
    }
}

void TrayController::showMenu() {
    HWND hwnd = static_cast<HWND>(m_hwnd.load());

    Hotkeys keys;
    {
        std::lock_guard<std::mutex> lock(m_hotkeyMutex);
        keys = m_hotkeys;
    }

    HMENU sourceMenu = CreatePopupMenu();
    AppendMenuW(sourceMenu, MF_STRING, ID_SOURCE_SYSTEM, L"System (Spotify, YouTube, any app)");
    AppendMenuW(sourceMenu, MF_STRING, ID_SOURCE_LOCAL, L"Local playlist");
    CheckMenuRadioItem(sourceMenu, ID_SOURCE_SYSTEM, ID_SOURCE_LOCAL,
                       m_localSource ? ID_SOURCE_LOCAL : ID_SOURCE_SYSTEM, MF_BYCOMMAND);

    auto checked = [](bool on) { return MF_STRING | (on ? MF_CHECKED : MF_UNCHECKED); };

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, ID_PLAY_PAUSE, menuLabel(L"Play / Pause", keys.playPause).c_str());
    AppendMenuW(menu, MF_STRING, ID_NEXT,       menuLabel(L"Next track", keys.next).c_str());
    AppendMenuW(menu, MF_STRING, ID_PREVIOUS,   menuLabel(L"Previous track", keys.previous).c_str());
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sourceMenu), L"Music source");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, checked(m_totoroVisible), ID_SHOW_TOTORO, L"Show Totoro");
    AppendMenuW(menu, checked(m_catbusVisible), ID_SHOW_CATBUS, L"Show Catbus clock");
    AppendMenuW(menu, MF_STRING, ID_RESET_POSITIONS, L"Reset window positions");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, checked(isStartWithWindowsEnabled()), ID_START_WITH_WINDOWS, L"Start with Windows");
    AppendMenuW(menu, MF_STRING, ID_EDIT_SETTINGS, L"Settings...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_QUIT, L"Quit");

    // Foreground + WM_NULL make the menu close when the user clicks elsewhere
    POINT cursor;
    GetCursorPos(&cursor);
    SetForegroundWindow(hwnd);
    const UINT id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                   cursor.x, cursor.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu); // Also destroys the attached submenu

    if (id != 0) onMenuCommand(id);
}

void TrayController::onMenuCommand(unsigned int id) {
    switch (id) {
        case ID_PLAY_PAUSE:      m_commands.fetch_or(CmdPlayPause);      break;
        case ID_NEXT:            m_commands.fetch_or(CmdNext);           break;
        case ID_PREVIOUS:        m_commands.fetch_or(CmdPrevious);       break;
        case ID_SOURCE_SYSTEM:   m_commands.fetch_or(CmdSourceSystem);   break;
        case ID_SOURCE_LOCAL:    m_commands.fetch_or(CmdSourceLocal);    break;
        case ID_SHOW_TOTORO:     m_commands.fetch_or(CmdToggleTotoro);   break;
        case ID_SHOW_CATBUS:     m_commands.fetch_or(CmdToggleCatbus);   break;
        case ID_RESET_POSITIONS: m_commands.fetch_or(CmdResetPositions); break;
        case ID_QUIT:            m_commands.fetch_or(CmdQuit);           break;

        case ID_START_WITH_WINDOWS:
            setStartWithWindows(!isStartWithWindowsEnabled());
            break;

        case ID_EDIT_SETTINGS:
            SettingsWindow::open(m_settingsPath, m_icon);
            break;
    }
}

bool TrayController::openSettingsInRunningInstance() {
    HWND tray = FindWindowW(WINDOW_CLASS, nullptr);
    if (!tray) return false;
    AllowSetForegroundWindow(ASFW_ANY); // Let the running copy bring its window to the front
    return PostMessageW(tray, WM_TRAY_SETTINGS, 0, 0) != FALSE;
}

// =============================================================================
// Main-Thread API
// =============================================================================

void TrayController::setHotkeys(const Hotkeys& hotkeys) {
    {
        std::lock_guard<std::mutex> lock(m_hotkeyMutex);
        if (m_hotkeys == hotkeys) return;
        m_hotkeys = hotkeys;
    }
    if (HWND hwnd = static_cast<HWND>(m_hwnd.load())) {
        PostMessageW(hwnd, WM_TRAY_HOTKEYS, 0, 0);
    }
}

void TrayController::setMenuState(bool localSource, bool totoroVisible, bool catbusVisible) {
    m_localSource   = localSource;
    m_totoroVisible = totoroVisible;
    m_catbusVisible = catbusVisible;
}

// =============================================================================
// Start With Windows (HKCU\...\Run)
// =============================================================================

bool TrayController::isStartWithWindowsEnabled() {
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ,
                        nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

bool TrayController::setStartWithWindows(bool enabled) {
    LSTATUS status;
    if (enabled) {
        const std::wstring command = exeCommandLine();
        status = RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, REG_SZ, command.c_str(),
                                 static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
        status = RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE);
        if (status == ERROR_FILE_NOT_FOUND) status = ERROR_SUCCESS;
    }

    if (status != ERROR_SUCCESS) {
        std::cerr << "[Warning] Could not update the Start with Windows setting (error " << status << ")" << std::endl;
        return false;
    }
    return true;
}

void TrayController::refreshStartWithWindowsPath() {
    std::vector<wchar_t> current(32768);
    DWORD size = static_cast<DWORD>(current.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ,
                     nullptr, current.data(), &size) != ERROR_SUCCESS) {
        return; // Not enabled
    }
    if (exeCommandLine() != current.data()) {
        setStartWithWindows(true);
    }
}
