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

// ============================================================================
// Application Configuration Parameters
// ============================================================================
namespace Config {
    const std::string SPRITE_SHEET_PATH = "assets/totoro_idle.png";
    const std::string AUDIO_PATH        = "assets/music/studio_ghibli.mp3"; 
    const std::string FONT_PATH         = "assets/fonts/arial.ttf";   // Primary font path
    const std::string FONT_FALLBACK     = "C:\\Windows\\Fonts\\arial.ttf"; // System font fallback
    const sf::Color CHROMA_KEY          = sf::Color(255, 0, 255);     
    
    constexpr int GRID_COLS             = 4;     
    constexpr int GRID_ROWS             = 2;     
    constexpr float FRAME_TIME_SEC      = 5.0f;  
    constexpr float SCALE_FACTOR        = 0.5f;  
    constexpr float TOP_PADDING         = 45.0f; // Window padding above Totoro
    constexpr unsigned int TARGET_FPS   = 60;    
    constexpr float SCROLL_SPEED        = 45.0f; // Marquee text speed (pixels/sec)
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

        if (m_music.openFromFile(Config::AUDIO_PATH)) {
            m_music.setLooping(true);
            m_hasAudio = true;
        }

        // Extract filename from audio path
        std::size_t lastSlash = Config::AUDIO_PATH.find_last_of("/\\");
        m_trackName = (lastSlash != std::string::npos) ? Config::AUDIO_PATH.substr(lastSlash + 1) : Config::AUDIO_PATH;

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
        m_sprite->setPosition({windowWidth / 2.0f, windowHeight});
        m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});
        
        updateTextureFrame(0);

        // Load Font for Running Track Banner (Font size increased to 18)
        if (m_font.openFromFile(Config::FONT_PATH) || m_font.openFromFile(Config::FONT_FALLBACK)) {
            m_hasFont = true;
            m_trackText.emplace(m_font, m_trackName, 18); // Increased size to 18
            m_trackText->setFillColor(sf::Color::White);
            m_trackText->setOutlineColor(sf::Color::Black);
            m_trackText->setOutlineThickness(1.0f);
            m_textXPos = windowWidth;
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
    void triggerPetEffect(sf::Vector2f clickPos) {
        m_squishTimer = 0.25f;
        m_hearts.push_back({clickPos, 255.0f, 1.2f});
    }

    void toggleMusic() {
        if (!m_hasAudio) return;

        if (m_music.getStatus() == sf::Music::Status::Playing) {
            m_music.pause();
        } else {
            m_music.play();
        }
    }

    void previousTrack() {
        if (m_hasAudio) {
            m_music.setPlayingOffset(sf::Time::Zero);
        }
        m_currentFrame = (m_currentFrame - 1 + m_totalFrames) % m_totalFrames;
        updateTextureFrame(m_currentFrame);
    }

    void nextTrack() {
        if (m_hasAudio) {
            m_music.setPlayingOffset(sf::Time::Zero);
        }
        m_currentFrame = (m_currentFrame + 1) % m_totalFrames;
        updateTextureFrame(m_currentFrame);
    }

    void updateAnimation(float dt) {
        if (m_animClock.getElapsedTime().asSeconds() >= Config::FRAME_TIME_SEC) {
            m_currentFrame = (m_currentFrame + 1) % m_totalFrames;
            updateTextureFrame(m_currentFrame);
            m_animClock.restart();
        }

        // Marquee Running Text Physics (Snapped to integer pixels)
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

                    // Button Hit Testing
                    if (m_playBg.getGlobalBounds().contains(clickPos)) {
                        toggleMusic();
                    } 
                    else if (m_prevBg.getGlobalBounds().contains(clickPos)) {
                        previousTrack();
                    }
                    else if (m_nextBg.getGlobalBounds().contains(clickPos)) {
                        nextTrack();
                    }
                    // Exclude clicks directly on the running track text banner
                    else if (m_hasFont && m_trackText && m_hasAudio && 
                             m_music.getStatus() == sf::Music::Status::Playing && 
                             m_trackText->getGlobalBounds().contains(clickPos)) {
                        // Ignore text click so it doesn't trigger Totoro petting
                    }
                    // Petting Handoff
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

        // Draw Running MP3 Track Title Banner when Music is Playing
        if (m_hasFont && m_trackText && m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
            m_window.draw(*m_trackText);
        }

        // Draw Heart Particles
        for (const auto& heart : m_hearts) {
            m_heartShape.setPosition(heart.position);
            m_heartShape.setFillColor(sf::Color(255, 105, 180, static_cast<std::uint8_t>(heart.alpha)));
            m_window.draw(m_heartShape);
        }

        // Draw Hover UI Cluster
        if (m_isHovered) {
            // Previous Button
            m_window.draw(m_prevBg);
            m_window.draw(m_prevTriangle);
            m_window.draw(m_prevBar);

            // Play / Pause Button
            m_window.draw(m_playBg);
            if (m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
                m_window.draw(m_pauseBar1);
                m_window.draw(m_pauseBar2);
            } else {
                m_window.draw(m_playIcon);
            }

            // Next Button
            m_window.draw(m_nextBg);
            m_window.draw(m_nextTriangle);
            m_window.draw(m_nextBar);
        }

        m_window.display();
    }

    sf::RenderWindow           m_window;
    sf::Texture                m_texture;
    std::optional<sf::Sprite>  m_sprite;

    // Font & Running Marquee Banner
    sf::Font                   m_font;
    std::optional<sf::Text>    m_trackText;
    bool                       m_hasFont   = false;
    float                      m_textXPos  = 0.0f;
    std::string                m_trackName;

    // Animation & Audio State
    sf::Clock                  m_animClock;
    sf::Music                  m_music;
    bool                       m_hasAudio    = false;
    float                      m_squishTimer = 0.0f;
    float                      m_hoverTimer  = 0.0f;

    // Heart Particle Overlay
    sf::ConvexShape            m_heartShape;
    std::vector<HeartParticle> m_hearts;

    // Hover UI Overlay Shapes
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