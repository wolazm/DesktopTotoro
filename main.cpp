#include <SFML/Graphics.hpp>
#include <SFML/Audio.hpp>
#include <windows.h>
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

namespace fs = std::filesystem;

// ============================================================================
// Application Configuration Parameters
// ============================================================================
namespace Config {
    const std::string SPRITE_SHEET_PATH = "assets/animations/totoro_idle.png"; 
    const std::string MUSIC_DIR         = "assets/music/";            // Folder to scan for track files
    const std::string SINGLE_AUDIO_FALLBACK = "assets/studio_ghibli.mp3"; // Fallback single track
    const std::string FONT_PATH         = "assets/fonts/Comfortaa.ttf"; // Primary font path
    const sf::Color CHROMA_KEY          = sf::Color(255, 0, 255);     
    
    constexpr int GRID_COLS             = 4;     
    constexpr int GRID_ROWS             = 2;     
    constexpr float FRAME_TIME_SEC      = 5.0f;  
    constexpr float SCALE_FACTOR        = 0.5f;  
    constexpr float TOP_PADDING         = 45.0f; 
    constexpr unsigned int TARGET_FPS   = 60;    
    constexpr float SCROLL_SPEED        = 45.0f; // Marquee text speed (pixels/sec)
    constexpr float BOTTOM_ROW_Y_OFFSET = 16.0f;  // Vertical correction for row 2 alignment
}

// ============================================================================
// Floating Heart Particle Structure
// ============================================================================
struct HeartParticle {
    sf::Vector2f position;
    float alpha = 255.0f;
    float scale = 1.0f;
};

// ============================================================================
// Platform-Specific Utilities (Windows API)
// ============================================================================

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
// Image Processing Pipeline
// ============================================================================

void replaceBackgroundWithChromaKey(sf::Image& image, sf::Color fillKey) {
    const sf::Vector2u size = image.getSize();
    std::vector<std::vector<bool>> visited(size.x, std::vector<bool>(size.y, false));
    std::queue<sf::Vector2u> searchQueue;

    searchQueue.push({0, 0});
    visited[0][0] = true;

    const int dx[] = { 1, -1, 0, 0 };
    const int dy[] = { 0, 0, 1, -1 };

    while (!searchQueue.empty()) {
        const sf::Vector2u current = searchQueue.front();
        searchQueue.pop();

        image.setPixel(current, fillKey);

        for (int i = 0; i < 4; ++i) {
            const int nx = static_cast<int>(current.x) + dx[i];
            const int ny = static_cast<int>(current.y) + dy[i];

            if (nx >= 0 && nx < static_cast<int>(size.x) && 
                ny >= 0 && ny < static_cast<int>(size.y)) {
                
                if (!visited[nx][ny]) {
                    const sf::Color pixel = image.getPixel({static_cast<unsigned int>(nx), 
                                                            static_cast<unsigned int>(ny)});

                    const bool isDarkOutline = (pixel.r < 90 && pixel.g < 90 && pixel.b < 90);

                    if (!isDarkOutline) {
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

    bool initialize() {
        sf::Image rawImage;
        if (!rawImage.loadFromFile(Config::SPRITE_SHEET_PATH)) {
            std::cerr << "[Error] Failed to load sprite sheet: " << Config::SPRITE_SHEET_PATH << std::endl;
            return false;
        }

        replaceBackgroundWithChromaKey(rawImage, Config::CHROMA_KEY);

        if (!m_texture.loadFromImage(rawImage)) {
            std::cerr << "[Error] Failed to convert image to texture buffer." << std::endl;
            return false;
        }

        // Build Playlist from assets/music/ directory or single fallback track
        scanPlaylist();

        const sf::Vector2u totalSize = rawImage.getSize();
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

        RECT workArea;
        if (SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0)) {
            const int posX = workArea.right - static_cast<int>(windowWidth);
            const int posY = workArea.bottom - static_cast<int>(windowHeight);
            m_window.setPosition({posX, posY});
        }

        applyWin32TransparentStyle(m_window.getNativeHandle(), Config::CHROMA_KEY);

        m_sprite.emplace(m_texture);
        m_sprite->setOrigin({static_cast<float>(m_frameWidth) / 2.0f, static_cast<float>(m_frameHeight)});
        m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});
        
        updateTextureFrame(0);

        // Load Font for Track Title Marquee Banner
        if (m_font.openFromFile(Config::FONT_PATH)) {
            m_hasFont = true;
        } else {
            std::cerr << "[Warning] Failed to load font from: " << Config::FONT_PATH << std::endl;
        }

        // Load a random audio track at startup if playlist is found
        if (!m_playlist.empty()) {
            std::uniform_int_distribution<size_t> dist(0, m_playlist.size() - 1);
            size_t initialIndex = dist(m_rng);
            loadTrack(initialIndex, false);
        }

        // Center position & button layout
        const float centerPointX = (windowWidth / 2.0f) + 18.0f; 
        const float topPointY    = Config::TOP_PADDING + 22.0f; 
        const float buttonOffset = 42.0f;                        

        // --- PLAY / PAUSE BUTTON (20px Radius) ---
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
        m_playIcon.setFillColor(sf::Color::White);
        m_playIcon.setPosition({centerPointX, topPointY});

        m_pauseBar1.setSize({4.0f, 16.0f});
        m_pauseBar1.setFillColor(sf::Color::White);
        m_pauseBar1.setOrigin({2.0f, 8.0f});
        m_pauseBar1.setPosition({centerPointX - 4.0f, topPointY});

        m_pauseBar2.setSize({4.0f, 16.0f});
        m_pauseBar2.setFillColor(sf::Color::White);
        m_pauseBar2.setOrigin({2.0f, 8.0f});
        m_pauseBar2.setPosition({centerPointX + 4.0f, topPointY});

        // --- PREVIOUS BUTTON (14px Radius) ---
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

        // --- NEXT BUTTON (14px Radius) ---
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

        // Heart Particle Shape
        m_heartShape.setPointCount(8);
        m_heartShape.setPoint(0, {0.0f, 4.0f});
        m_heartShape.setPoint(1, {-4.0f, -2.0f});
        m_heartShape.setPoint(2, {-8.0f, -2.0f});
        m_heartShape.setPoint(3, {-10.0f, 2.0f});
        m_heartShape.setPoint(4, {0.0f, 12.0f});
        m_heartShape.setPoint(5, {10.0f, 2.0f});
        m_heartShape.setPoint(6, {8.0f, -2.0f});
        m_heartShape.setPoint(7, {4.0f, -2.0f});
        m_heartShape.setFillColor(sf::Color(255, 105, 180));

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

        m_music.setLooping(false);

        m_hasAudio = true;
        m_currentTrackIndex = index;

        m_trackName = fs::path(path).stem().string();

        if (m_hasFont) {
            m_trackText.emplace(m_font, m_trackName, 18);
            m_trackText->setFillColor(sf::Color::White);
            m_trackText->setOutlineColor(sf::Color::Black);
            m_trackText->setOutlineThickness(1.0f);
            m_textXPos = static_cast<float>(m_window.getSize().x);
        }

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
        m_hearts.push_back({clickPos, 255.0f, 1.2f});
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
        if (m_animClock.getElapsedTime().asSeconds() >= Config::FRAME_TIME_SEC) {
            m_currentFrame = (m_currentFrame + 1) % m_totalFrames;
            updateTextureFrame(m_currentFrame);
            m_animClock.restart();
        }

        if (m_hasAudio && m_wasPlaying && m_music.getStatus() == sf::Music::Status::Stopped) {
            nextTrack();
        }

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

        if (m_sprite) {
            if (m_squishTimer > 0.0f) {
                m_squishTimer -= dt;
                float progress = m_squishTimer / 0.25f;
                
                float squishY = Config::SCALE_FACTOR * (1.0f - 0.18f * std::sin(progress * 3.14159f));
                float squishX = Config::SCALE_FACTOR * (1.0f + 0.15f * std::sin(progress * 3.14159f));

                m_sprite->setScale({squishX, squishY});
            } else {
                m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});
            }
        }

        for (auto it = m_hearts.begin(); it != m_hearts.end(); ) {
            it->position.y -= 50.0f * dt;
            it->alpha -= 350.0f * dt;
            if (it->alpha <= 0.0f) {
                it = m_hearts.erase(it);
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

            // Dynamically adjust Y position depending on row to align grounding
            float yOffset = (row == 1) ? Config::BOTTOM_ROW_Y_OFFSET : 0.0f;
            m_sprite->setPosition({windowWidth / 2.0f, windowHeight + yOffset});
        }
    }

    void processEvents(float dt) {
        while (const auto event = m_window.pollEvent()) {
            if (const auto* keyPressed = event->getIf<sf::Event::KeyPressed>()) {
                if (keyPressed->scancode == sf::Keyboard::Scan::Escape) {
                    m_window.close();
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
        m_window.clear(Config::CHROMA_KEY);
        if (m_sprite) {
            m_window.draw(*m_sprite);
        }

        if (m_hasFont && m_trackText && m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
            m_window.draw(*m_trackText);
        }

        for (const auto& heart : m_hearts) {
            m_heartShape.setPosition(heart.position);
            m_heartShape.setFillColor(sf::Color(255, 105, 180, static_cast<std::uint8_t>(heart.alpha)));
            m_window.draw(m_heartShape);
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

    sf::RenderWindow           m_window;
    sf::Texture                m_texture;
    std::optional<sf::Sprite>  m_sprite;

    sf::Font                   m_font;
    std::optional<sf::Text>    m_trackText;
    bool                       m_hasFont   = false;
    float                      m_textXPos  = 0.0f;
    std::string                m_trackName;

    std::vector<std::string>   m_playlist;
    std::vector<size_t>        m_history;
    size_t                     m_currentTrackIndex = 0;
    std::mt19937               m_rng{std::random_device{}()};

    sf::Clock                  m_animClock;
    sf::Music                  m_music;
    bool                       m_hasAudio    = false;
    bool                       m_wasPlaying  = false;
    float                      m_squishTimer = 0.0f;
    float                      m_hoverTimer  = 0.0f;

    sf::ConvexShape            m_heartShape;
    std::vector<HeartParticle> m_hearts;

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