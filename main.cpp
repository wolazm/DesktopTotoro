#include <SFML/Graphics.hpp>
#include <SFML/Audio.hpp>
#include <windows.h>
#include <iostream>
#include <queue>
#include <vector>
#include <string>
#include <optional>

// ============================================================================
// Application Configuration Parameters
// ============================================================================
namespace Config {
    const std::string SPRITE_SHEET_PATH = "assets/totoro_idle.png";
    const std::string AUDIO_PATH        = "assets/studio_ghibli.mp3"; // Updated background music track
    const sf::Color CHROMA_KEY          = sf::Color(255, 0, 255);     // Magenta transparency mask
    
    constexpr int GRID_COLS             = 4;     // Sprite sheet column count
    constexpr int GRID_ROWS             = 2;     // Sprite sheet row count
    constexpr float FRAME_TIME_SEC      = 3.0f;  // Frame animation timer (3 seconds)
    constexpr float SCALE_FACTOR        = 0.5f;  // Visual scale relative to original resolution (50%)
    constexpr unsigned int TARGET_FPS   = 60;    // Target framerate cap
}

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

        // Initialize Audio Stream
        if (m_music.openFromFile(Config::AUDIO_PATH)) {
            m_music.setLooping(true);
            m_hasAudio = true;
        } else {
            std::cerr << "[Warning] Could not load audio file: " << Config::AUDIO_PATH << std::endl;
        }

        const sf::Vector2u totalSize = rawImage.getSize();
        m_frameWidth  = totalSize.x / Config::GRID_COLS;
        m_frameHeight = totalSize.y / Config::GRID_ROWS;
        m_totalFrames = Config::GRID_COLS * Config::GRID_ROWS;

        const float windowWidth  = static_cast<float>(m_frameWidth * Config::SCALE_FACTOR);
        const float windowHeight = static_cast<float>(m_frameHeight * Config::SCALE_FACTOR);

        m_window.create(sf::VideoMode({static_cast<unsigned int>(windowWidth), 
                                       static_cast<unsigned int>(windowHeight)}), 
                        "Totoro Companion", sf::Style::None);
        m_window.setFramerateLimit(Config::TARGET_FPS);

        // Position window at bottom-right corner of desktop work area
        RECT workArea;
        if (SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0)) {
            const int posX = workArea.right - static_cast<int>(windowWidth);
            const int posY = workArea.bottom - static_cast<int>(windowHeight);
            m_window.setPosition({posX, posY});
        }

        applyWin32TransparentStyle(m_window.getNativeHandle(), Config::CHROMA_KEY);

        m_sprite.emplace(m_texture);
        m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});
        updateTextureFrame(0);

        // Position Hover Button Overlay Near Top Head Region
        const float centerPointX = windowWidth / 2.0f;
        const float topPointY    = windowHeight * 0.18f;

        // Background Circle
        m_playBg.setRadius(18.0f);
        m_playBg.setOrigin({18.0f, 18.0f});
        m_playBg.setFillColor(sf::Color(0, 0, 0, 160));
        m_playBg.setOutlineColor(sf::Color::White);
        m_playBg.setOutlineThickness(2.0f);
        m_playBg.setPosition({centerPointX, topPointY});

        // Play Triangle Icon
        m_playIcon.setPointCount(3);
        m_playIcon.setPoint(0, {0.0f, 0.0f});
        m_playIcon.setPoint(1, {0.0f, 14.0f});
        m_playIcon.setPoint(2, {11.0f, 7.0f});
        m_playIcon.setOrigin({4.0f, 7.0f});
        m_playIcon.setFillColor(sf::Color::White);
        m_playIcon.setPosition({centerPointX, topPointY});

        // Pause Bar Icons
        m_pauseBar1.setSize({4.0f, 14.0f});
        m_pauseBar1.setFillColor(sf::Color::White);
        m_pauseBar1.setOrigin({2.0f, 7.0f});
        m_pauseBar1.setPosition({centerPointX - 3.5f, topPointY});

        m_pauseBar2.setSize({4.0f, 14.0f});
        m_pauseBar2.setFillColor(sf::Color::White);
        m_pauseBar2.setOrigin({2.0f, 7.0f});
        m_pauseBar2.setPosition({centerPointX + 3.5f, topPointY});

        return true;
    }

    void run() {
        while (m_window.isOpen()) {
            processEvents();
            updateAnimation();
            render();
        }
    }

private:
    void toggleMusic() {
        if (!m_hasAudio) return;

        if (m_music.getStatus() == sf::Music::Status::Playing) {
            m_music.pause();
        } else {
            m_music.play();
        }
    }

    void updateAnimation() {
        if (m_animClock.getElapsedTime().asSeconds() >= Config::FRAME_TIME_SEC) {
            m_currentFrame = (m_currentFrame + 1) % m_totalFrames;
            updateTextureFrame(m_currentFrame);
            m_animClock.restart();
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

    void processEvents() {
        while (const auto event = m_window.pollEvent()) {
            if (const auto* keyPressed = event->getIf<sf::Event::KeyPressed>()) {
                if (keyPressed->scancode == sf::Keyboard::Scan::Escape) {
                    m_window.close();
                }
            }

            if (event->getIf<sf::Event::MouseEntered>()) {
                m_isHovered = true;
            }
            if (event->getIf<sf::Event::MouseLeft>()) {
                m_isHovered = false;
            }
            
            if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mousePressed->button == sf::Mouse::Button::Left) {
                    sf::Vector2f clickPos(static_cast<float>(mousePressed->position.x), 
                                          static_cast<float>(mousePressed->position.y));

                    // Hit test: Clicked inside play/pause button -> Toggle music
                    if (m_playBg.getGlobalBounds().contains(clickPos)) {
                        toggleMusic();
                    } 
                    // Clicked elsewhere on Totoro -> Drag window
                    else {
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

        // Draw hover button overlay when mouse is active inside window
        if (m_isHovered) {
            m_window.draw(m_playBg);
            if (m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
                m_window.draw(m_pauseBar1);
                m_window.draw(m_pauseBar2);
            } else {
                m_window.draw(m_playIcon);
            }
        }

        m_window.display();
    }

    sf::RenderWindow           m_window;
    sf::Texture                m_texture;
    std::optional<sf::Sprite>  m_sprite;

    // Animation & Audio State
    sf::Clock                  m_animClock;
    sf::Music                  m_music;
    bool                       m_hasAudio = false;

    // Hover UI Overlay Shapes
    sf::CircleShape            m_playBg;
    sf::ConvexShape            m_playIcon;
    sf::RectangleShape         m_pauseBar1;
    sf::RectangleShape         m_pauseBar2;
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