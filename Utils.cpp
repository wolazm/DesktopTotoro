#include "Utils.hpp"
#include <windows.h>
#include <wininet.h>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <iterator>
#include <vector>

std::string getCurrentTimeString() {
    auto now = std::chrono::system_clock::now();
    std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
    std::tm localTime;
    localtime_s(&localTime, &nowTime);

    std::ostringstream ss;
    ss << std::put_time(&localTime, "%I:%M %p");
    return ss.str();
}

std::string loadWeatherApiKey(const std::string& keyFilePath) {
    if (const char* envKey = std::getenv("OPENWEATHER_API_KEY"); envKey && *envKey) {
        return envKey;
    }

    std::ifstream file(keyFilePath);
    std::string key;
    file >> key; // First whitespace-delimited token; tolerates trailing newlines
    return key;
}

std::string urlEncode(const std::string& value) {
    static const char HEX[] = "0123456789ABCDEF";
    std::string encoded;
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded += static_cast<char>(c);
        } else {
            encoded += '%';
            encoded += HEX[c >> 4];
            encoded += HEX[c & 0x0F];
        }
    }
    return encoded;
}

std::string fetchURL(const std::string& host, const std::string& path) {
    HINTERNET hInternet = ::InternetOpenA("TotoroCompanion/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInternet) return "";

    HINTERNET hConnect = ::InternetConnectA(hInternet, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!hConnect) { ::InternetCloseHandle(hInternet); return ""; }

    HINTERNET hRequest = ::HttpOpenRequestA(hConnect, "GET", path.c_str(), NULL, NULL, NULL, INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD, 0);
    if (!hRequest) { ::InternetCloseHandle(hConnect); ::InternetCloseHandle(hInternet); return ""; }

    std::string response;
    if (::HttpSendRequestA(hRequest, NULL, 0, NULL, 0)) {
        char buffer[4096];
        DWORD bytesRead = 0;
        while (::InternetReadFile(hRequest, buffer, sizeof(buffer), &bytesRead) && bytesRead > 0) {
            response.append(buffer, bytesRead);
        }
    }

    ::InternetCloseHandle(hRequest);
    ::InternetCloseHandle(hConnect);
    ::InternetCloseHandle(hInternet);
    return response;
}

bool parseIsRaining(const std::string& json) {
    if (json.empty()) return false;
    return (json.find("\"main\":\"Rain\"") != std::string::npos ||
            json.find("\"main\":\"Drizzle\"") != std::string::npos ||
            json.find("\"main\":\"Thunderstorm\"") != std::string::npos ||
            json.find("\"main\":\"Snow\"") != std::string::npos);
}

float parseTemperature(const std::string& json) {
    if (json.empty()) return 82.0f;
    size_t pos = json.find("\"temp\":");
    if (pos != std::string::npos) {
        try {
            size_t start = pos + 7;
            size_t end = json.find_first_of(",}", start);
            return std::stof(json.substr(start, end - start));
        } catch (...) {}
    }
    return 82.0f;
}

std::string parseWeatherCondition(const std::string& json) {
    if (json.empty()) return "Sunny";
    size_t pos = json.find("\"main\":\"");
    if (pos != std::string::npos) {
        size_t start = pos + 8;
        size_t end = json.find("\"", start);
        if (end != std::string::npos) {
            std::string mainCond = json.substr(start, end - start);
            if (mainCond == "Clear") return "Sunny";
            return mainCond;
        }
    }
    return "Sunny";
}

void sendMediaKey(MediaKey key) {
    WORD vk = VK_MEDIA_PLAY_PAUSE;
    if (key == MediaKey::Next)     vk = VK_MEDIA_NEXT_TRACK;
    if (key == MediaKey::Previous) vk = VK_MEDIA_PREV_TRACK;

    INPUT inputs[2] = {};
    inputs[0].type   = INPUT_KEYBOARD;
    inputs[0].ki.wVk = vk;
    inputs[1]            = inputs[0];
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}

namespace {
    std::string toUtf8(const std::wstring& wide) {
        if (wide.empty()) return "";
        int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
        std::string utf8(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), utf8.data(), size, nullptr, nullptr);
        return utf8;
    }

    std::wstring processExeName(HWND hwnd) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return L"";

        wchar_t path[MAX_PATH];
        DWORD length = MAX_PATH;
        std::wstring name;
        if (QueryFullProcessImageNameW(process, 0, path, &length)) {
            name.assign(path, length);
            name = name.substr(name.find_last_of(L"\\/") + 1);
        }
        CloseHandle(process);
        return name;
    }

    struct NowPlayingSearch {
        std::wstring spotify; // Highest priority
        std::wstring youtube;
    };

    BOOL CALLBACK collectNowPlaying(HWND hwnd, LPARAM param) {
        auto* search = reinterpret_cast<NowPlayingSearch*>(param);
        if (!IsWindowVisible(hwnd)) return TRUE;

        wchar_t buffer[512];
        int length = GetWindowTextW(hwnd, buffer, static_cast<int>(std::size(buffer)));
        if (length <= 0) return TRUE;
        const std::wstring title(buffer, length);

        // Browser tab: "Song - YouTube - Google Chrome" / "Song - YouTube Music - ..."
        const std::size_t youtubePos = title.find(L" - YouTube");
        if (search->youtube.empty() && youtubePos != std::wstring::npos && youtubePos > 0) {
            search->youtube = title.substr(0, youtubePos);
            return TRUE;
        }

        // Spotify shows "Artist - Song" while playing and "Spotify ..." when paused
        if (search->spotify.empty() && title.rfind(L"Spotify", 0) != 0 &&
            _wcsicmp(processExeName(hwnd).c_str(), L"Spotify.exe") == 0) {
            search->spotify = title;
        }
        return TRUE;
    }
}

std::string getNowPlayingTitle() {
    NowPlayingSearch search;
    EnumWindows(collectNowPlaying, reinterpret_cast<LPARAM>(&search));
    return toUtf8(!search.spotify.empty() ? search.spotify : search.youtube);
}

void enablePerMonitorDpiAwareness() {
    // Windows 10 1703+: Per-Monitor v2 (DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = -4)
    using SetContextFn = BOOL(WINAPI*)(HANDLE);
    auto setContext = reinterpret_cast<SetContextFn>(reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")));
    if (setContext && setContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) return;

    // Windows 8.1+: Per-Monitor v1 (PROCESS_PER_MONITOR_DPI_AWARE = 2)
    if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
        using SetAwarenessFn = HRESULT(WINAPI*)(int);
        auto setAwareness = reinterpret_cast<SetAwarenessFn>(reinterpret_cast<void*>(
            GetProcAddress(shcore, "SetProcessDpiAwareness")));
        const bool ok = setAwareness && SUCCEEDED(setAwareness(2));
        FreeLibrary(shcore);
        if (ok) return;
    }

    SetProcessDPIAware(); // Vista+: system DPI aware
}

unsigned int getDpiForPoint(sf::Vector2i screenPoint) {
    // GetDpiForMonitor lives in shcore.dll (Windows 8.1+); loaded once, kept loaded
    using GetDpiFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static const GetDpiFn getDpiForMonitor = [] {
        HMODULE shcore = LoadLibraryW(L"shcore.dll");
        return shcore ? reinterpret_cast<GetDpiFn>(reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor")))
                      : nullptr;
    }();

    if (getDpiForMonitor) {
        HMONITOR monitor = MonitorFromPoint({screenPoint.x, screenPoint.y}, MONITOR_DEFAULTTONEAREST);
        UINT dpiX = 0, dpiY = 0;
        if (SUCCEEDED(getDpiForMonitor(monitor, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)) && dpiX > 0) {
            return dpiX;
        }
    }

    HDC screen = GetDC(nullptr);
    const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    return dpi > 0 ? static_cast<unsigned int>(dpi) : 96u;
}

sf::IntRect getWorkAreaAt(sf::Vector2i screenPoint) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    HMONITOR monitor = MonitorFromPoint({screenPoint.x, screenPoint.y}, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoW(monitor, &info)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &info.rcWork, 0);
    }
    const RECT& r = info.rcWork;
    return sf::IntRect({r.left, r.top}, {r.right - r.left, r.bottom - r.top});
}

void applyWin32TransparentStyle(sf::WindowHandle handle, sf::Color keyColor) {
    HWND hwnd = static_cast<HWND>(handle);

    LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
    SetWindowLongPtr(hwnd, GWL_STYLE, style | WS_POPUP);

    LONG_PTR exStyle = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, exStyle | WS_EX_LAYERED | WS_EX_TOPMOST);

    COLORREF chromaKey = RGB(keyColor.r, keyColor.g, keyColor.b);
    SetLayeredWindowAttributes(hwnd, chromaKey, 0, LWA_COLORKEY);

    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
}

void replaceBackgroundWithChromaKey(sf::Image& image, sf::Color fillKey) {
    const sf::Vector2u size = image.getSize();
    if (size.x == 0 || size.y == 0) return;

    const unsigned int width  = size.x;
    const unsigned int height = size.y;

    // Flat row-major visited bitmap and an explicit stack: far cheaper than
    // vector<vector<bool>> + std::queue on multi-megapixel sprite sheets
    std::vector<std::uint8_t> visited(static_cast<std::size_t>(width) * height, 0);
    std::vector<sf::Vector2u> stack;
    stack.reserve(static_cast<std::size_t>(width + height) * 2);

    auto seed = [&](unsigned int x, unsigned int y) {
        std::uint8_t& v = visited[static_cast<std::size_t>(y) * width + x];
        if (!v) {
            v = 1;
            stack.push_back({x, y});
        }
    };

    for (unsigned int x = 0; x < width; ++x) {
        seed(x, 0);
        seed(x, height - 1);
    }
    for (unsigned int y = 0; y < height; ++y) {
        seed(0, y);
        seed(width - 1, y);
    }

    while (!stack.empty()) {
        const sf::Vector2u current = stack.back();
        stack.pop_back();

        const sf::Color pixel = image.getPixel(current);

        // Near-white/light-gray backgrounds; also covers 204-gray checkerboards
        bool isWhiteOrGrayBg    = (pixel.r > 180 && pixel.g > 180 && pixel.b > 180);
        bool isCheckerboardGray = (pixel.r == 153 && pixel.g == 153 && pixel.b == 153);
        if (!isWhiteOrGrayBg && !isCheckerboardGray) continue;

        image.setPixel(current, fillKey);

        if (current.x + 1 < width)  seed(current.x + 1, current.y);
        if (current.x > 0)          seed(current.x - 1, current.y);
        if (current.y + 1 < height) seed(current.x, current.y + 1);
        if (current.y > 0)          seed(current.x, current.y - 1);
    }
}
