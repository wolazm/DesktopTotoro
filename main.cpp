#include <SFML/Graphics.hpp>
#include <SFML/Audio.hpp>
#include <windows.h>
#include <wininet.h>
#include <iostream>
#include <queue>
#include <vector>
#include <string>
#include <optional>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <algorithm>
#include <random>
#include <thread>
#include <atomic>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

#pragma comment(lib, "wininet.lib")

namespace fs = std::filesystem;

// ============================================================================
// Application Configuration Parameters
// ============================================================================
namespace Config {
    const std::string SPRITE_SHEET_PATH       = "assets/animations/totoro_idle.png"; 
    const std::string RAIN_SPRITE_SHEET_PATH  = "assets/animations/totoro_rain.png"; 
    const std::string CATBUS_SPRITE_PATH      = "assets/animations/catbus_clock.png"; 

    const std::string MUSIC_DIR               = "assets/music/";            
    const std::string SINGLE_AUDIO_FALLBACK   = "assets/studio_ghibli.mp3"; 
    const std::string FONT_PATH               = "assets/fonts/Comfortaa.ttf"; 
    const sf::Color CHROMA_KEY                = sf::Color(255, 0, 255);     
    
    // Weather API Settings
    const std::string WEATHER_API_KEY         = "YOUR_OPENWEATHERMAP_API_KEY"; 
    const std::string CITY_NAME               = "Austin,US";      
    const std::string DISPLAY_CITY_NAME       = "Austin, TX";    
    constexpr int WEATHER_UPDATE_INTERVAL_SEC = 900; 
    
    constexpr int GRID_COLS                   = 4;     
    constexpr int GRID_ROWS                   = 2;     
    constexpr float FRAME_TIME_SEC            = 5.0f;  
    constexpr float SCALE_FACTOR              = 0.5f;  
    constexpr float TOP_PADDING               = 45.0f; 
    constexpr unsigned int TARGET_FPS         = 60;    
    constexpr float SCROLL_SPEED              = 45.0f; 
    constexpr float BOTTOM_ROW_Y_OFFSET       = 16.0f; 
    constexpr float CATBUS_STANDALONE_WIDTH   = 260.0f; 
}

enum class PomodoroMode {
    Clock,
    Focus,
    Break
};

// ============================================================================
// Particle Structures
// ============================================================================
struct FlowerParticle {
    sf::Vector2f position;
    float scale       = 0.1f;
    float maxScale    = 1.0f;
    float rotation    = 0.0f;
    float alpha       = 255.0f;
    float lifetime    = 0.75f;
    float maxLifetime = 0.75f;
    sf::Color petalColor{255, 182, 193};  
    sf::Color centerColor{255, 225, 100}; 
};

struct SootSprite {
    sf::Vector2f position;
    sf::Vector2f velocity;
    float size        = 10.0f;
    float alpha       = 255.0f;
    float lifetime    = 1.8f;
    float maxLifetime = 1.8f;
    float wigglePhase = 0.0f;
    sf::Color starColor{255, 255, 255}; 
};

struct RainDrop {
    sf::Vector2f position;
    float length = 12.0f;
    float speed  = 400.0f;
    float alpha  = 200.0f;
};

struct RainSplash {
    sf::Vector2f position;
    sf::Vector2f velocity;
    float lifetime    = 0.18f;
    float maxLifetime = 0.18f;
    float size        = 1.5f;
};

// ============================================================================
// Utilities
// ============================================================================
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

// ============================================================================
// Image Processing Pipeline (Edge-Seeded Flood Fill)
// ============================================================================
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

// ============================================================================
// Desktop Companion Application Class
// ============================================================================
class DesktopCompanion {
public:
    DesktopCompanion() = default;

    ~DesktopCompanion() {
        m_stopWeatherThread = true;
        if (m_weatherThread.joinable()) {
            m_weatherThread.join();
        }
    }

    bool initialize() {
        // --- 1. Load Totoro Textures ---
        sf::Image rawIdleImage;
        if (!rawIdleImage.loadFromFile(Config::SPRITE_SHEET_PATH)) {
            std::cerr << "[Error] Failed to load sprite sheet: " << Config::SPRITE_SHEET_PATH << std::endl;
            return false;
        }
        replaceBackgroundWithChromaKey(rawIdleImage, Config::CHROMA_KEY);
        if (!m_idleTexture.loadFromImage(rawIdleImage)) {
            std::cerr << "[Error] Failed to convert idle image to texture." << std::endl;
            return false;
        }

        sf::Image rawRainImage;
        if (rawRainImage.loadFromFile(Config::RAIN_SPRITE_SHEET_PATH)) {
            replaceBackgroundWithChromaKey(rawRainImage, Config::CHROMA_KEY);
            if (m_rainTexture.loadFromImage(rawRainImage)) {
                m_hasRainTexture = true;
            }
        } else {
            m_rainTexture = m_idleTexture;
        }

        scanPlaylist();

        const sf::Vector2u totalSize = rawIdleImage.getSize();
        m_frameWidth  = totalSize.x / Config::GRID_COLS;
        m_frameHeight = totalSize.y / Config::GRID_ROWS;
        m_totalFrames = Config::GRID_COLS * Config::GRID_ROWS;

        const float spriteWidth  = static_cast<float>(m_frameWidth * Config::SCALE_FACTOR);
        const float spriteHeight = static_cast<float>(m_frameHeight * Config::SCALE_FACTOR);

        const float windowWidth  = spriteWidth;
        const float windowHeight = spriteHeight + Config::TOP_PADDING;

        m_window.create(sf::VideoMode({static_cast<unsigned int>(windowWidth), 
                                       static_cast<unsigned int>(windowHeight)}), 
                        "Totoro Companion", sf::Style::None);
        m_window.setFramerateLimit(Config::TARGET_FPS);

        int mainX = 0, mainY = 0;
        RECT workArea;
        if (SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0)) {
            mainX = workArea.right - static_cast<int>(windowWidth);
            mainY = workArea.bottom - static_cast<int>(windowHeight);
            m_window.setPosition({mainX, mainY});
        }

        applyWin32TransparentStyle(m_window.getNativeHandle(), Config::CHROMA_KEY);

        // Setup Main Totoro Sprite
        m_sprite.emplace(m_idleTexture);
        m_sprite->setOrigin({static_cast<float>(m_frameWidth) / 2.0f, static_cast<float>(m_frameHeight)});
        m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});

        updateTextureFrame(0);

        if (m_font.openFromFile(Config::FONT_PATH)) {
            m_hasFont = true;

            // Setup Catbus Destination Sign Text
            m_catbusClockText.emplace(m_font, "", 16);
            m_catbusClockText->setFillColor(sf::Color(255, 235, 170)); 
            m_catbusClockText->setOutlineColor(sf::Color(20, 10, 5));
            m_catbusClockText->setOutlineThickness(1.5f);
        }

        // --- 2. Initialize Standalone Catbus Clock Window ---
        sf::Image rawCatbusImage;
        if (rawCatbusImage.loadFromFile(Config::CATBUS_SPRITE_PATH)) {
            replaceBackgroundWithChromaKey(rawCatbusImage, Config::CHROMA_KEY);
            if (m_catbusTexture.loadFromImage(rawCatbusImage)) {
                m_hasCatbusTexture = true;

                const sf::Vector2u catbusSize = m_catbusTexture.getSize();
                float clockScale = Config::CATBUS_STANDALONE_WIDTH / static_cast<float>(catbusSize.x);
                float clockHeight = static_cast<float>(catbusSize.y) * clockScale;

                m_clockWindow.create(sf::VideoMode({static_cast<unsigned int>(Config::CATBUS_STANDALONE_WIDTH), 
                                                    static_cast<unsigned int>(clockHeight)}), 
                                     "Catbus Clock", sf::Style::None);
                m_clockWindow.setFramerateLimit(Config::TARGET_FPS);
                
                // Position standalone Catbus clock window directly above Totoro window
                m_clockWindow.setPosition({mainX + static_cast<int>((windowWidth - Config::CATBUS_STANDALONE_WIDTH) / 2.0f), 
                                           mainY - static_cast<int>(clockHeight) - 10});

                applyWin32TransparentStyle(m_clockWindow.getNativeHandle(), Config::CHROMA_KEY);

                m_catbusSprite.emplace(m_catbusTexture);
                m_catbusSprite->setScale({clockScale, clockScale});
                m_catbusSprite->setPosition({0.0f, 0.0f});
            }
        }

        if (!m_playlist.empty()) {
            std::uniform_int_distribution<size_t> dist(0, m_playlist.size() - 1);
            size_t initialIndex = dist(m_rng);
            loadTrack(initialIndex, false);
        }

        const float centerPointX = (windowWidth / 2.0f) + 18.0f; 
        const float topPointY    = Config::TOP_PADDING + 22.0f; 
        const float buttonOffset = 42.0f;                        

        // --- PLAY / PAUSE BUTTON ---
        m_playBg.setRadius(20.0f);
        m_playBg.setOrigin({20.0f, 20.0f});
        m_playBg.setFillColor(sf::Color(0, 0, 0, 200));
        m_playBg.setOutlineColor(sf::Color::White);
        m_playBg.setOutlineThickness(2.0f);
        m_playBg.setPosition({centerPointX, topPointY});

        m_playIcon.setPointCount(3);
        m_playIcon.setPoint(0, {0.0f, -8.0f});
        m_playIcon.setPoint(1, {0.0f, 8.0f});
        m_playIcon.setPoint(2, {12.0f, 0.0f});
        m_playIcon.setOrigin({4.0f, 0.0f});
        m_playIcon.setFillColor(sf::Color::White); // Restored to White
        m_playIcon.setPosition({centerPointX, topPointY});

        m_pauseBar1.setSize({4.0f, 16.0f});
        m_pauseBar1.setFillColor(sf::Color::White);
        m_pauseBar1.setOrigin({2.0f, 8.0f});
        m_pauseBar1.setPosition({centerPointX - 4.0f, topPointY});

        m_pauseBar2.setSize({4.0f, 16.0f});
        m_pauseBar2.setFillColor(sf::Color::White);
        m_pauseBar2.setOrigin({2.0f, 8.0f});
        m_pauseBar2.setPosition({centerPointX + 4.0f, topPointY});

        // --- PREVIOUS BUTTON ---
        m_prevBg.setRadius(14.0f);
        m_prevBg.setOrigin({14.0f, 14.0f});
        m_prevBg.setFillColor(sf::Color(0, 0, 0, 200));
        m_prevBg.setOutlineColor(sf::Color::White);
        m_prevBg.setOutlineThickness(1.5f);
        m_prevBg.setPosition({centerPointX - buttonOffset, topPointY});

        m_prevTriangle.setPointCount(3);
        m_prevTriangle.setPoint(0, {0.0f, -6.0f});
        m_prevTriangle.setPoint(1, {0.0f, 6.0f});
        m_prevTriangle.setPoint(2, {-8.0f, 0.0f});
        m_prevTriangle.setOrigin({-2.5f, 0.0f});
        m_prevTriangle.setFillColor(sf::Color::White);
        m_prevTriangle.setPosition({centerPointX - buttonOffset, topPointY});

        m_prevBar.setSize({2.5f, 11.0f});
        m_prevBar.setFillColor(sf::Color::White);
        m_prevBar.setOrigin({1.25f, 5.5f});
        m_prevBar.setPosition({centerPointX - buttonOffset - 5.0f, topPointY});

        // --- NEXT BUTTON ---
        m_nextBg.setRadius(14.0f);
        m_nextBg.setOrigin({14.0f, 14.0f});
        m_nextBg.setFillColor(sf::Color(0, 0, 0, 200));
        m_nextBg.setOutlineColor(sf::Color::White);
        m_nextBg.setOutlineThickness(1.5f);
        m_nextBg.setPosition({centerPointX + buttonOffset, topPointY});

        m_nextTriangle.setPointCount(3);
        m_nextTriangle.setPoint(0, {0.0f, -6.0f});
        m_nextTriangle.setPoint(1, {0.0f, 6.0f});
        m_nextTriangle.setPoint(2, {8.0f, 0.0f});
        m_nextTriangle.setOrigin({2.5f, 0.0f});
        m_nextTriangle.setFillColor(sf::Color::White);
        m_nextTriangle.setPosition({centerPointX + buttonOffset, topPointY});

        m_nextBar.setSize({2.5f, 11.0f});
        m_nextBar.setFillColor(sf::Color::White);
        m_nextBar.setOrigin({1.25f, 5.5f});
        m_nextBar.setPosition({centerPointX + buttonOffset + 5.0f, topPointY});

        startWeatherWorker();

        return true;
    }

    void run() {
        sf::Clock deltaClock;
        while (m_window.isOpen()) {
            float dt = deltaClock.restart().asSeconds();
            processEvents(dt);
            updateAnimation(dt);
            render();
        }
    }

private:
    void updateMarqueeText() {
        if (!m_hasFont) return;

        int tempF = static_cast<int>(std::round(m_currentTemp.load()));
        std::string condition = m_weatherCondition;

        std::string rawText = m_trackName + "   |   " + Config::DISPLAY_CITY_NAME + 
                              "  :  " + std::to_string(tempF) + "\xC2\xB0" + "F  (" + condition + ")";

        m_trackText.emplace(m_font, sf::String::fromUtf8(rawText.begin(), rawText.end()), 18);
        m_trackText->setFillColor(sf::Color::White);
        m_trackText->setOutlineColor(sf::Color::Black);
        m_trackText->setOutlineThickness(1.0f);
    }

    void updateCatbusSignText(float dt) {
        if (!m_hasFont || !m_catbusClockText || !m_clockWindow.isOpen()) return;

        std::string displayText;

        if (m_pomodoroMode == PomodoroMode::Clock) {
            displayText = getCurrentTimeString();
        } else {
            if (m_pomodoroRunning && m_pomodoroTimeRemaining > 0.0f) {
                m_pomodoroTimeRemaining -= dt;
                if (m_pomodoroTimeRemaining <= 0.0f) {
                    m_pomodoroTimeRemaining = 0.0f;
                    m_pomodoroRunning = false;
                }
            }

            int totalSec = static_cast<int>(std::ceil(m_pomodoroTimeRemaining));
            int mins = totalSec / 60;
            int secs = totalSec % 60;

            std::ostringstream ss;
            std::string label = (m_pomodoroMode == PomodoroMode::Focus) ? "FOCUS " : "REST ";
            ss << label << std::setw(2) << std::setfill('0') << mins << ":" 
               << std::setw(2) << std::setfill('0') << secs;
            displayText = ss.str();
        }

        m_catbusClockText->setString(sf::String::fromUtf8(displayText.begin(), displayText.end()));

        sf::FloatRect textBounds = m_catbusClockText->getLocalBounds();
        m_catbusClockText->setOrigin({textBounds.size.x / 2.0f, textBounds.size.y / 2.0f});

        const float winWidth  = static_cast<float>(m_clockWindow.getSize().x);
        const float winHeight = static_cast<float>(m_clockWindow.getSize().y);
        m_catbusClockText->setPosition({winWidth / 2.0f, winHeight * 0.28f});
    }

    void drawFlower(const FlowerParticle& flower) {
        std::uint8_t a = static_cast<std::uint8_t>(std::clamp(flower.alpha, 0.0f, 255.0f));

        sf::Color petalCol = flower.petalColor;
        petalCol.a = a;

        sf::Color centerCol = flower.centerColor;
        centerCol.a = a;

        constexpr int PETAL_COUNT = 5;
        float petalDistance = 7.0f * flower.scale;
        float petalRadius   = 6.5f * flower.scale;
        float centerRadius  = 5.0f * flower.scale;

        for (int i = 0; i < PETAL_COUNT; ++i) {
            float angle = (i * 2.0f * 3.14159f / PETAL_COUNT) + (flower.rotation * 3.14159f / 180.0f);
            sf::Vector2f petalPos = flower.position + sf::Vector2f(std::cos(angle), std::sin(angle)) * petalDistance;

            sf::CircleShape petal(petalRadius);
            petal.setOrigin({petalRadius, petalRadius});
            petal.setPosition(petalPos);
            petal.setFillColor(petalCol);
            m_window.draw(petal);
        }

        sf::CircleShape center(centerRadius);
        center.setOrigin({centerRadius, centerRadius});
        center.setPosition(flower.position);
        center.setFillColor(centerCol);
        m_window.draw(center);
    }

    void spawnRainSplash(sf::Vector2f hitPos, float bounceDirX = 0.0f) {
        std::uniform_int_distribution<int> countDist(2, 4);
        std::uniform_real_distribution<float> vxDist(-65.0f + bounceDirX, 65.0f + bounceDirX);
        std::uniform_real_distribution<float> vyDist(-90.0f, -30.0f);
        std::uniform_real_distribution<float> sizeDist(1.2f, 2.2f);

        int count = countDist(m_rng);
        for (int i = 0; i < count; ++i) {
            RainSplash splash;
            splash.position    = hitPos;
            splash.velocity    = { vxDist(m_rng), vyDist(m_rng) };
            splash.size        = sizeDist(m_rng);
            splash.lifetime    = 0.18f;
            splash.maxLifetime = 0.18f;
            m_splashes.push_back(splash);
        }
    }

    void startWeatherWorker() {
        m_weatherThread = std::thread([this]() {
            while (!m_stopWeatherThread) {
                if (!Config::WEATHER_API_KEY.empty() && Config::WEATHER_API_KEY != "YOUR_OPENWEATHERMAP_API_KEY") {
                    std::string path = "/data/2.5/weather?q=" + Config::CITY_NAME + "&appid=" + Config::WEATHER_API_KEY + "&units=imperial";
                    std::string json = fetchURL("api.openweathermap.org", path);
                    m_isRaining = parseIsRaining(json);
                    m_currentTemp = parseTemperature(json);
                    m_weatherCondition = parseWeatherCondition(json);
                    updateMarqueeText();
                }

                for (int i = 0; i < Config::WEATHER_UPDATE_INTERVAL_SEC && !m_stopWeatherThread; ++i) {
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                }
            }
        });
    }

    void scanPlaylist() {
        m_playlist.clear();

        if (fs::exists(Config::MUSIC_DIR) && fs::is_directory(Config::MUSIC_DIR)) {
            for (const auto& entry : fs::directory_iterator(Config::MUSIC_DIR)) {
                if (entry.is_regular_file()) {
                    std::string ext = entry.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

                    if (ext == ".mp3" || ext == ".wav" || ext == ".ogg" || ext == ".flac") {
                        m_playlist.push_back(entry.path().string());
                    }
                }
            }
            std::sort(m_playlist.begin(), m_playlist.end());
        }

        if (m_playlist.empty() && fs::exists("assets/") && fs::is_directory("assets/")) {
            for (const auto& entry : fs::directory_iterator("assets/")) {
                if (entry.is_regular_file()) {
                    std::string ext = entry.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

                    if (ext == ".mp3" || ext == ".wav" || ext == ".ogg" || ext == ".flac") {
                        m_playlist.push_back(entry.path().string());
                    }
                }
            }
            std::sort(m_playlist.begin(), m_playlist.end());
        }

        if (m_playlist.empty() && fs::exists(Config::SINGLE_AUDIO_FALLBACK)) {
            m_playlist.push_back(Config::SINGLE_AUDIO_FALLBACK);
        }
    }

    bool loadTrack(size_t index, bool startPlaying) {
        if (m_playlist.empty() || index >= m_playlist.size()) return false;

        m_music.stop();

        const std::string& path = m_playlist[index];
        if (!m_music.openFromFile(path)) {
            std::cerr << "[Error] Failed to open track: " << path << std::endl;
            return false;
        }

        m_analysisLoaded = m_analysisBuffer.loadFromFile(path);

        m_music.setLooping(false);

        m_hasAudio = true;
        m_currentTrackIndex = index;

        m_trackName = fs::path(path).stem().string();
        updateMarqueeText();
        m_textXPos = static_cast<float>(m_window.getSize().x);

        if (startPlaying) {
            m_music.play();
            m_wasPlaying = true;
        } else {
            m_wasPlaying = false;
        }

        return true;
    }

    void triggerPetEffect(sf::Vector2f clickPos) {
        m_squishTimer = 0.25f;

        static const sf::Color PETAL_PALETTE[] = {
            sf::Color(255, 183, 197), // Cherry Blossom Pink
            sf::Color(255, 209, 220), // Soft Pastel Pink
            sf::Color(225, 200, 255), // Gentle Lavender
            sf::Color(255, 255, 235), // Ivory White
            sf::Color(255, 218, 185)  // Soft Peach
        };

        std::uniform_int_distribution<size_t> colorDist(0, 4);
        std::uniform_real_distribution<float> rotDist(0.0f, 360.0f);
        std::uniform_real_distribution<float> scaleDist(0.85f, 1.25f);

        FlowerParticle flower;
        flower.position    = clickPos;
        flower.petalColor  = PETAL_PALETTE[colorDist(m_rng)];
        flower.centerColor = sf::Color(255, 225, 100);
        flower.rotation    = rotDist(m_rng);
        flower.maxScale    = scaleDist(m_rng);
        flower.lifetime    = 0.75f;
        flower.maxLifetime = 0.75f;

        m_flowers.push_back(flower);
    }

    void toggleMusic() {
        if (!m_hasAudio && !m_playlist.empty()) {
            std::uniform_int_distribution<size_t> dist(0, m_playlist.size() - 1);
            size_t randomIndex = dist(m_rng);
            loadTrack(randomIndex, true);
            return;
        }

        if (m_music.getStatus() == sf::Music::Status::Playing) {
            m_music.pause();
            m_wasPlaying = false;
        } else {
            m_music.play();
            m_wasPlaying = true;
        }
    }

    void previousTrack() {
        if (m_playlist.empty()) return;

        bool shouldPlay = (m_music.getStatus() == sf::Music::Status::Playing) || m_wasPlaying;
        size_t prevIndex;

        if (!m_history.empty()) {
            prevIndex = m_history.back();
            m_history.pop_back();
        } else {
            prevIndex = (m_currentTrackIndex + m_playlist.size() - 1) % m_playlist.size();
        }

        loadTrack(prevIndex, shouldPlay || !m_hasAudio);
    }

    void nextTrack() {
        if (m_playlist.empty()) return;

        bool shouldPlay = (m_music.getStatus() == sf::Music::Status::Playing) || m_wasPlaying;
        
        m_history.push_back(m_currentTrackIndex);

        size_t nextIndex = m_currentTrackIndex;
        if (m_playlist.size() > 1) {
            std::uniform_int_distribution<size_t> dist(0, m_playlist.size() - 1);
            do {
                nextIndex = dist(m_rng);
            } while (nextIndex == m_currentTrackIndex);
        }

        loadTrack(nextIndex, shouldPlay || !m_hasAudio);
    }

    void updateAnimation(float dt) {
        // --- Update Catbus Clock / Pomodoro Sign Text ---
        updateCatbusSignText(dt);

        // --- DYNAMIC SPRITE SHEET TEXTURE SWAPPER ---
        bool currentRainState = m_isRaining.load();
        if (currentRainState != m_showingRainState) {
            m_showingRainState = currentRainState;
            
            if (m_sprite) {
                m_sprite->setTexture(m_showingRainState ? m_rainTexture : m_idleTexture);
                updateTextureFrame(m_currentFrame);
            }
        }

        if (m_animClock.getElapsedTime().asSeconds() >= Config::FRAME_TIME_SEC) {
            m_currentFrame = (m_currentFrame + 1) % m_totalFrames;
            updateTextureFrame(m_currentFrame);
            m_animClock.restart();
        }

        if (m_hasAudio && m_wasPlaying && m_music.getStatus() == sf::Music::Status::Stopped) {
            nextTrack();
        }

        // --- Rain Particle Generator & Collision Physics ---
        if (m_isRaining) {
            std::uniform_real_distribution<float> posXDist(-20.0f, static_cast<float>(m_window.getSize().x) + 40.0f);
            std::uniform_real_distribution<float> lenDist(10.0f, 18.0f);
            std::uniform_real_distribution<float> speedDist(380.0f, 550.0f);

            for (int i = 0; i < 2; ++i) {
                RainDrop drop;
                drop.position = { posXDist(m_rng), -20.0f };
                drop.length   = lenDist(m_rng);
                drop.speed    = speedDist(m_rng);
                drop.alpha    = 220.0f;
                m_raindrops.push_back(drop);
            }
        }

        float centerX      = static_cast<float>(m_window.getSize().x) / 2.0f;
        float windowHeight = static_cast<float>(m_window.getSize().y);

        // Update Rain Drop Collisions & Splashes
        for (auto it = m_raindrops.begin(); it != m_raindrops.end(); ) {
            it->position.y += it->speed * dt;
            it->position.x -= it->speed * 0.12f * dt;

            bool collided = false;

            // 1. COLLISION WITH LEAF UMBRELLA
            if (m_showingRainState) {
                float leafWidthRadius = 58.0f;
                float distFromCenter  = it->position.x - (centerX + 5.0f);

                if (std::abs(distFromCenter) <= leafWidthRadius) {
                    float curveOffset = (distFromCenter / leafWidthRadius) * (distFromCenter / leafWidthRadius) * 14.0f;
                    float leafSurfaceY = Config::TOP_PADDING + 22.0f + curveOffset;

                    if (it->position.y >= leafSurfaceY) {
                        spawnRainSplash(it->position, distFromCenter * 0.8f);
                        collided = true;
                    }
                }
            } 
            // 2. COLLISION WITH TOTORO'S HEAD / EARS
            else {
                float headWidthRadius = 38.0f;
                float distFromCenter  = it->position.x - centerX;

                if (std::abs(distFromCenter) <= headWidthRadius) {
                    float headSurfaceY = Config::TOP_PADDING + 42.0f;
                    if (it->position.y >= headSurfaceY) {
                        spawnRainSplash(it->position, distFromCenter * 0.5f);
                        collided = true;
                    }
                }
            }

            // 3. COLLISION WITH WINDOW BOTTOM
            if (!collided && it->position.y >= windowHeight - 6.0f) {
                spawnRainSplash(it->position, 0.0f);
                collided = true;
            }

            if (collided) {
                it = m_raindrops.erase(it);
            } else {
                ++it;
            }
        }

        // Update Rain Splash Droplet Dynamics
        for (auto it = m_splashes.begin(); it != m_splashes.end(); ) {
            it->position += it->velocity * dt;
            it->velocity.y += 380.0f * dt;
            it->lifetime -= dt;

            if (it->lifetime <= 0.0f) {
                it = m_splashes.erase(it);
            } else {
                ++it;
            }
        }

        // Real-Time Audio Spectrum Analysis & Beat Pulse Processing
        if (m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
            bool isBeatDetected = false;

            if (m_analysisLoaded) {
                float sampleRate          = static_cast<float>(m_analysisBuffer.getSampleRate());
                unsigned int channelCount = m_analysisBuffer.getChannelCount();
                std::size_t totalSamples  = m_analysisBuffer.getSampleCount();
                const std::int16_t* samples = m_analysisBuffer.getSamples();

                float currentSec          = m_music.getPlayingOffset().asSeconds();
                std::size_t sampleIndex   = static_cast<std::size_t>(currentSec * sampleRate) * channelCount;

                constexpr std::size_t windowSize = 1024;
                double sumSquare                 = 0.0;
                std::size_t count                = 0;

                for (std::size_t i = sampleIndex; i < sampleIndex + windowSize && i < totalSamples; ++i) {
                    double sampleNorm = samples[i] / 32768.0;
                    sumSquare += sampleNorm * sampleNorm;
                    count++;
                }

                float rms = (count > 0) ? std::sqrt(static_cast<float>(sumSquare / count)) : 0.0f;
                m_audioEnergy = m_audioEnergy * 0.7f + rms * 0.3f;

                m_beatCooldown -= dt;
                if (rms > 0.04f && rms > m_audioEnergy * 1.1f && m_beatCooldown <= 0.0f) {
                    isBeatDetected = true;
                    m_beatCooldown = 0.28f;
                }
            } else {
                m_rhythmTimer += dt;
                m_audioEnergy = 0.15f + 0.12f * std::sin(m_rhythmTimer * 12.566f);

                m_beatCooldown -= dt;
                if (m_beatCooldown <= 0.0f) {
                    isBeatDetected = true;
                    m_beatCooldown = 0.45f; 
                }
            }

            if (isBeatDetected) {
                static const sf::Color STAR_PALETTE[] = {
                    sf::Color(255, 255, 255), // Pure White
                    sf::Color(255, 170, 200), // Pastel Pink
                    sf::Color(160, 245, 180), // Pastel Green
                    sf::Color(255, 235, 120)  // Pastel Yellow
                };

                std::uniform_int_distribution<int> countDist(1, 3);
                std::uniform_real_distribution<float> vxDist(-60.0f, 60.0f);
                std::uniform_real_distribution<float> vyDist(-110.0f, -45.0f);
                std::uniform_real_distribution<float> sizeDist(7.0f, 12.0f);
                std::uniform_int_distribution<size_t> colorDist(0, 3);

                float windowWidth  = static_cast<float>(m_window.getSize().x);
                std::uniform_real_distribution<float> posXDist(15.0f, windowWidth - 15.0f);

                int toSpawn = countDist(m_rng);
                for (int i = 0; i < toSpawn; ++i) {
                    SootSprite soot;
                    soot.position    = { posXDist(m_rng), windowHeight - 10.0f };
                    soot.velocity    = { vxDist(m_rng), vyDist(m_rng) };
                    soot.size        = sizeDist(m_rng);
                    soot.alpha       = 255.0f;
                    soot.lifetime    = 1.8f;
                    soot.maxLifetime = 1.8f;
                    soot.wigglePhase = vxDist(m_rng);
                    soot.starColor   = STAR_PALETTE[colorDist(m_rng)];
                    m_sootSprites.push_back(soot);
                }
            }
        } else {
            m_audioEnergy = 0.0f;
        }

        // Update Susuwatari Physics & Morph Logic
        for (auto it = m_sootSprites.begin(); it != m_sootSprites.end(); ) {
            it->position += it->velocity * dt;
            it->velocity.y += 35.0f * dt;
            it->velocity.x += std::sin(it->wigglePhase * 4.0f) * 20.0f * dt;
            it->wigglePhase += dt * 5.0f;

            it->lifetime -= dt;

            if (it->lifetime <= 0.0f) {
                it = m_sootSprites.erase(it);
            } else {
                ++it;
            }
        }

        // Dual Marquee Running Text Physics
        if (m_hasFont && m_trackText && m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
            m_textXPos -= Config::SCROLL_SPEED * dt;
            float textWidth = m_trackText->getLocalBounds().size.x;
            float windowWidth = static_cast<float>(m_window.getSize().x);
            if (m_textXPos < -textWidth) {
                m_textXPos = windowWidth;
            }
            m_trackText->setPosition({std::round(m_textXPos), 14.0f});
        } else {
            m_textXPos = static_cast<float>(m_window.getSize().x);
        }

        // Smooth Hover Decay
        if (m_hoverTimer > 0.0f) {
            m_hoverTimer -= dt;
            m_isHovered = true;
        } else {
            sf::Vector2i mousePos = sf::Mouse::getPosition(m_window);
            sf::Vector2u winSize  = m_window.getSize();
            if (mousePos.x < 0 || mousePos.y < 0 || 
                mousePos.x >= static_cast<int>(winSize.x) || 
                mousePos.y >= static_cast<int>(winSize.y)) {
                m_isHovered = false;
            }
        }

        // Sprite Squish & Music Beat Bounce Dynamics
        if (m_sprite) {
            if (m_squishTimer > 0.0f) {
                m_squishTimer -= dt;
                float progress = m_squishTimer / 0.25f;
                
                float squishY = Config::SCALE_FACTOR * (1.0f - 0.18f * std::sin(progress * 3.14159f));
                float squishX = Config::SCALE_FACTOR * (1.0f + 0.15f * std::sin(progress * 3.14159f));

                m_sprite->setScale({squishX, squishY});
            } else if (m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
                float bopScaleY = Config::SCALE_FACTOR * (1.0f - 0.12f * m_audioEnergy);
                float bopScaleX = Config::SCALE_FACTOR * (1.0f + 0.08f * m_audioEnergy);
                m_sprite->setScale({bopScaleX, bopScaleY});
            } else {
                m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});
            }
        }

        // Update Blooming Flower Physics & Animation
        for (auto it = m_flowers.begin(); it != m_flowers.end(); ) {
            it->lifetime -= dt;
            float progress = 1.0f - (it->lifetime / it->maxLifetime);

            float bloomCurve = std::sin(progress * 3.14159f);
            it->scale = it->maxScale * bloomCurve;

            it->position.y -= 28.0f * dt;
            it->rotation   += 35.0f * dt;

            if (progress > 0.4f) {
                it->alpha = 255.0f * (1.0f - (progress - 0.4f) / 0.6f);
            }

            if (it->lifetime <= 0.0f) {
                it = m_flowers.erase(it);
            } else {
                ++it;
            }
        }
    }

    void updateTextureFrame(int frameIndex) {
        const int col = frameIndex % Config::GRID_COLS;
        const int row = frameIndex / Config::GRID_COLS;

        const int frameX = col * m_frameWidth;
        const int frameY = row * m_frameHeight;

        if (m_sprite) {
            m_sprite->setTextureRect(sf::IntRect({frameX, frameY}, {m_frameWidth, m_frameHeight}));

            const float windowWidth  = static_cast<float>(m_window.getSize().x);
            const float windowHeight = static_cast<float>(m_window.getSize().y);

            float yOffset = (row == 1) ? Config::BOTTOM_ROW_Y_OFFSET : 0.0f;
            m_sprite->setPosition({windowWidth / 2.0f, windowHeight + yOffset});
        }
    }

    void drawSootSprite(const SootSprite& soot) {
        float lifeProgress = 1.0f - (soot.lifetime / soot.maxLifetime);

        if (lifeProgress < 0.4f) {
            sf::Color bodyColor(20, 20, 20, 255);
            sf::Color eyeWhite(255, 255, 255, 255);
            sf::Color eyePupil(0, 0, 0, 255);

            sf::CircleShape body(soot.size);
            body.setOrigin({soot.size, soot.size});
            body.setPosition(soot.position);
            body.setFillColor(bodyColor);
            m_window.draw(body);

            constexpr int SPIKES = 8;
            for (int i = 0; i < SPIKES; ++i) {
                float angle = (i * 2.0f * 3.14159f / SPIKES) + soot.wigglePhase;
                sf::Vector2f spikePos = soot.position + sf::Vector2f(std::cos(angle), std::sin(angle)) * (soot.size * 0.75f);
                sf::CircleShape spike(soot.size * 0.4f);
                spike.setOrigin({soot.size * 0.4f, soot.size * 0.4f});
                spike.setPosition(spikePos);
                spike.setFillColor(bodyColor);
                m_window.draw(spike);
            }

            float eyeRadius   = soot.size * 0.35f;
            float pupilRadius = eyeRadius * 0.45f;
            sf::Vector2f leftEyePos  = soot.position + sf::Vector2f(-soot.size * 0.35f, -soot.size * 0.2f);
            sf::Vector2f rightEyePos = soot.position + sf::Vector2f(soot.size * 0.35f, -soot.size * 0.2f);

            sf::CircleShape leftEye(eyeRadius);
            leftEye.setOrigin({eyeRadius, eyeRadius});
            leftEye.setPosition(leftEyePos);
            leftEye.setFillColor(eyeWhite);
            m_window.draw(leftEye);

            sf::CircleShape rightEye(eyeRadius);
            rightEye.setOrigin({eyeRadius, eyeRadius});
            rightEye.setPosition(rightEyePos);
            rightEye.setFillColor(eyeWhite);
            m_window.draw(rightEye);

            sf::Vector2f pupilDir = (soot.velocity.x != 0.0f || soot.velocity.y != 0.0f) ? 
                soot.velocity / std::sqrt(soot.velocity.x * soot.velocity.x + soot.velocity.y * soot.velocity.y) * (eyeRadius * 0.3f) : sf::Vector2f(0.0f, 0.0f);

            sf::CircleShape leftPupil(pupilRadius);
            leftPupil.setOrigin({pupilRadius, pupilRadius});
            leftPupil.setPosition(leftEyePos + pupilDir);
            leftPupil.setFillColor(eyePupil);
            m_window.draw(leftPupil);

            sf::CircleShape rightPupil(pupilRadius);
            rightPupil.setOrigin({pupilRadius, pupilRadius});
            rightPupil.setPosition(rightEyePos + pupilDir);
            rightPupil.setFillColor(eyePupil);
            m_window.draw(rightPupil);
        } else {
            float starScaleProgress = (lifeProgress - 0.4f) / 0.6f;
            float starSize = soot.size * (1.2f * (1.0f - starScaleProgress));
            if (starSize <= 0.5f) return;

            sf::Color starCol = soot.starColor;
            starCol.a = 255;

            constexpr std::size_t STAR_POINTS = 12;
            sf::ConvexShape star(STAR_POINTS);

            float outerRadius = starSize * 1.15f;
            float innerRadius = starSize * 0.78f;

            for (std::size_t i = 0; i < STAR_POINTS; ++i) {
                float angle = i * 3.14159265f / 6.0f - 1.5707963f;
                float r     = (i % 2 == 0) ? outerRadius : innerRadius;
                star.setPoint(i, {std::cos(angle) * r, std::sin(angle) * r});
            }

            star.setOrigin({0.0f, 0.0f});
            star.setPosition(soot.position);
            star.setFillColor(starCol);
            star.setRotation(sf::degrees(soot.wigglePhase * 40.0f));

            m_window.draw(star);
        }
    }

    void processEvents(float dt) {
        // --- 1. Event Loop for Standalone Catbus Clock Window ---
        if (m_clockWindow.isOpen()) {
            while (const auto event = m_clockWindow.pollEvent()) {
                if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
                    if (mousePressed->button == sf::Mouse::Button::Left) {
                        sf::Vector2f clickPos(static_cast<float>(mousePressed->position.x), 
                                              static_cast<float>(mousePressed->position.y));

                        float winWidth  = static_cast<float>(m_clockWindow.getSize().x);
                        float winHeight = static_cast<float>(m_clockWindow.getSize().y);

                        // Bounding box for the wooden destination sign board at the top center of Catbus
                        sf::FloatRect boardBounds({winWidth * 0.18f, winHeight * 0.10f}, 
                                                  {winWidth * 0.64f, winHeight * 0.35f});

                        // Cycle Pomodoro / Clock mode ONLY if clicked directly on the wooden board
                        if (boardBounds.contains(clickPos)) {
                            if (m_pomodoroMode == PomodoroMode::Clock) {
                                m_pomodoroMode = PomodoroMode::Focus;
                                m_pomodoroTimeRemaining = 25.0f * 60.0f;
                                m_pomodoroRunning = true;
                            } else if (m_pomodoroMode == PomodoroMode::Focus) {
                                m_pomodoroMode = PomodoroMode::Break;
                                m_pomodoroTimeRemaining = 5.0f * 60.0f;
                                m_pomodoroRunning = true;
                            } else {
                                m_pomodoroMode = PomodoroMode::Clock;
                                m_pomodoroRunning = false;
                            }
                        }

                        // Enable native Win32 window dragging anywhere on Catbus
                        HWND hwndClock = static_cast<HWND>(m_clockWindow.getNativeHandle());
                        ReleaseCapture();
                        SendMessage(hwndClock, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    }
                }
            }
        }

        // --- 2. Event Loop for Main Totoro Window ---
        while (const auto event = m_window.pollEvent()) {
            if (const auto* keyPressed = event->getIf<sf::Event::KeyPressed>()) {
                if (keyPressed->scancode == sf::Keyboard::Scan::Escape) {
                    m_window.close();
                    if (m_clockWindow.isOpen()) m_clockWindow.close();
                }
                if (keyPressed->scancode == sf::Keyboard::Scan::R) {
                    m_isRaining = !m_isRaining;
                    m_weatherCondition = m_isRaining.load() ? "Rain" : "Sunny";
                    updateMarqueeText();
                    std::cout << "[Debug] Rain toggled: " << (m_isRaining ? "ON" : "OFF") << std::endl;
                }
                if (keyPressed->scancode == sf::Keyboard::Scan::T) {
                    m_currentTemp = m_currentTemp.load() - 10.0f;
                    updateMarqueeText();
                    std::cout << "[Debug] Temp set to: " << m_currentTemp.load() << "F" << std::endl;
                }
                if (keyPressed->scancode == sf::Keyboard::Scan::Y) {
                    m_currentTemp = m_currentTemp.load() + 10.0f;
                    updateMarqueeText();
                    std::cout << "[Debug] Temp set to: " << m_currentTemp.load() << "F" << std::endl;
                }
            }

            if (event->getIf<sf::Event::MouseEntered>()) {
                m_isHovered  = true;
                m_hoverTimer = 0.5f; 
            }
            if (event->getIf<sf::Event::MouseLeft>()) {
                m_hoverTimer = 0.2f; 
            }
            
            if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mousePressed->button == sf::Mouse::Button::Left) {
                    sf::Vector2f clickPos(static_cast<float>(mousePressed->position.x), 
                                          static_cast<float>(mousePressed->position.y));

                    m_hoverTimer = 0.5f;

                    if (m_playBg.getGlobalBounds().contains(clickPos)) {
                        toggleMusic();
                    } 
                    else if (m_prevBg.getGlobalBounds().contains(clickPos)) {
                        previousTrack();
                    }
                    else if (m_nextBg.getGlobalBounds().contains(clickPos)) {
                        nextTrack();
                    }
                    else if (m_hasFont && m_trackText && m_hasAudio && 
                             m_music.getStatus() == sf::Music::Status::Playing && 
                             m_trackText->getGlobalBounds().contains(clickPos)) {
                        // Ignore text click
                    }
                    else {
                        triggerPetEffect(clickPos);

                        HWND hwnd = static_cast<HWND>(m_window.getNativeHandle());
                        ReleaseCapture();
                        SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    }
                }
            }
        }
    }

    void render() {
        // --- 1. Render Standalone Catbus Clock Window ---
        if (m_clockWindow.isOpen()) {
            m_clockWindow.clear(Config::CHROMA_KEY);
            if (m_catbusSprite && m_hasCatbusTexture) {
                m_clockWindow.draw(*m_catbusSprite);
            }
            if (m_hasFont && m_catbusClockText) {
                m_clockWindow.draw(*m_catbusClockText);
            }
            m_clockWindow.display();
        }

        // --- 2. Render Main Totoro Companion Window ---
        m_window.clear(Config::CHROMA_KEY);

        // Draw Main Totoro Sprite
        if (m_sprite) {
            m_window.draw(*m_sprite);
        }

        // Draw Rain Drops
        for (const auto& drop : m_raindrops) {
            sf::RectangleShape line({1.5f, drop.length});
            line.setPosition(drop.position);
            line.setFillColor(sf::Color(180, 210, 255, 255));
            line.setRotation(sf::degrees(7.0f));
            m_window.draw(line);
        }

        // Draw Rain Splashes
        for (const auto& splash : m_splashes) {
            sf::CircleShape dot(splash.size);
            dot.setOrigin({splash.size, splash.size});
            dot.setPosition(splash.position);
            dot.setFillColor(sf::Color(220, 240, 255, 255));
            m_window.draw(dot);
        }

        // Draw Susuwatari (Soot Sprites / Hexagon Stars)
        for (const auto& soot : m_sootSprites) {
            drawSootSprite(soot);
        }

        if (m_hasFont && m_trackText && m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
            m_window.draw(*m_trackText);
        }

        // Draw Blooming Flowers
        for (const auto& flower : m_flowers) {
            drawFlower(flower);
        }

        if (m_isHovered) {
            m_window.draw(m_prevBg);
            m_window.draw(m_prevTriangle);
            m_window.draw(m_prevBar);

            m_window.draw(m_playBg);
            if (m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
                m_window.draw(m_pauseBar1);
                m_window.draw(m_pauseBar2);
            } else {
                m_window.draw(m_playIcon);
            }

            m_window.draw(m_nextBg);
            m_window.draw(m_nextTriangle);
            m_window.draw(m_nextBar);
        }

        m_window.display();
    }

    sf::RenderWindow           m_window;      // Main Totoro Companion Window
    sf::RenderWindow           m_clockWindow; // Standalone Draggable Catbus Window
    
    sf::Texture                m_idleTexture;
    sf::Texture                m_rainTexture;
    bool                       m_hasRainTexture    = false;
    bool                       m_showingRainState  = false;
    std::optional<sf::Sprite>  m_sprite;

    // Catbus Header Assets & Pomodoro State
    sf::Texture                m_catbusTexture;
    bool                       m_hasCatbusTexture  = false;
    std::optional<sf::Sprite>  m_catbusSprite;
    std::optional<sf::Text>    m_catbusClockText;
    PomodoroMode               m_pomodoroMode      = PomodoroMode::Clock;
    float                      m_pomodoroTimeRemaining = 25.0f * 60.0f;
    bool                       m_pomodoroRunning   = false;

    sf::Font                   m_font;
    std::optional<sf::Text>    m_trackText;
    bool                       m_hasFont   = false;
    float                      m_textXPos  = 0.0f;
    std::string                m_trackName;
    std::string                m_weatherCondition  = "Sunny";

    std::vector<std::string>   m_playlist;
    std::vector<size_t>        m_history;
    size_t                     m_currentTrackIndex = 0;
    std::mt19937               m_rng{std::random_device{}()};

    // Audio Analysis Buffer & Visualizer State
    sf::SoundBuffer            m_analysisBuffer;
    bool                       m_analysisLoaded = false;
    float                      m_audioEnergy    = 0.0f;
    float                      m_beatCooldown   = 0.0f;
    float                      m_rhythmTimer    = 0.0f;

    // Weather Sync & Temperature State
    std::thread                m_weatherThread;
    std::atomic<bool>          m_isRaining{false};
    std::atomic<float>         m_currentTemp{82.0f}; // Default warm Austin temp
    std::atomic<bool>          m_stopWeatherThread{false};

    sf::Clock                  m_animClock;
    sf::Music                  m_music;
    bool                       m_hasAudio    = false;
    bool                       m_wasPlaying  = false;
    float                      m_squishTimer = 0.0f;
    float                      m_hoverTimer  = 0.0f;

    // Particle Overlays
    std::vector<FlowerParticle> m_flowers;
    std::vector<SootSprite>     m_sootSprites;
    std::vector<RainDrop>       m_raindrops;
    std::vector<RainSplash>     m_splashes;

    sf::CircleShape            m_playBg;
    sf::ConvexShape            m_playIcon;
    sf::RectangleShape         m_pauseBar1;
    sf::RectangleShape         m_pauseBar2;

    sf::CircleShape            m_prevBg;
    sf::ConvexShape            m_prevTriangle;
    sf::RectangleShape         m_prevBar;

    sf::CircleShape            m_nextBg;
    sf::ConvexShape            m_nextTriangle;
    sf::RectangleShape         m_nextBar;

    bool                       m_isHovered = false;

    int m_frameWidth   = 0;
    int m_frameHeight  = 0;
    int m_currentFrame = 0;
    int m_totalFrames  = 0;
};

// ============================================================================
// Program Entry Point
// ============================================================================
int main() {
    DesktopCompanion app;

    if (!app.initialize()) {
        return -1;
    }

    app.run();
    return 0;
}