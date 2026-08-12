#include "Utils.hpp"
#include <windows.h>
#include <wininet.h>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <vector>
#include <queue>

#pragma comment(lib, "wininet.lib")

std::string getCurrentTimeString() {
    auto now = std::chrono::system_clock::now();
    std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
    std::tm localTime;
    localtime_s(&localTime, &nowTime);

    std::ostringstream ss;
    ss << std::put_time(&localTime, "%I:%M %p");
    return ss.str();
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
        char buffer[1024];
        DWORD bytesRead = 0;
        while (::InternetReadFile(hRequest, buffer, sizeof(buffer) - 1, &bytesRead) && bytesRead > 0) {
            buffer[bytesRead] = '\0';
            response += buffer;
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

    std::vector<std::vector<bool>> visited(size.x, std::vector<bool>(size.y, false));
    std::queue<sf::Vector2u> searchQueue;

    for (unsigned int x = 0; x < size.x; ++x) {
        searchQueue.push({x, 0});
        searchQueue.push({x, size.y - 1});
        visited[x][0] = true;
        visited[x][size.y - 1] = true;
    }
    for (unsigned int y = 0; y < size.y; ++y) {
        searchQueue.push({0, y});
        searchQueue.push({size.x - 1, y});
        visited[0][y] = true;
        visited[size.x - 1][y] = true;
    }

    const int dx[] = { 1, -1, 0, 0 };
    const int dy[] = { 0, 0, 1, -1 };

    while (!searchQueue.empty()) {
        const sf::Vector2u current = searchQueue.front();
        searchQueue.pop();

        sf::Color pixel = image.getPixel(current);

        bool isWhiteOrGrayBg   = (pixel.r > 180 && pixel.g > 180 && pixel.b > 180);
        bool isCheckerboardGray = (pixel.r == 204 && pixel.g == 204 && pixel.b == 204) ||
                                 (pixel.r == 153 && pixel.g == 153 && pixel.b == 153);

        if (isWhiteOrGrayBg || isCheckerboardGray) {
            image.setPixel(current, fillKey);

            for (int i = 0; i < 4; ++i) {
                int nx = static_cast<int>(current.x) + dx[i];
                int ny = static_cast<int>(current.y) + dy[i];

                if (nx >= 0 && nx < static_cast<int>(size.x) &&
                    ny >= 0 && ny < static_cast<int>(size.y)) {
                    if (!visited[nx][ny]) {
                        visited[nx][ny] = true;
                        searchQueue.push({static_cast<unsigned int>(nx), static_cast<unsigned int>(ny)});
                    }
                }
            }
        }
    }
}