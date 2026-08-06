#include <SFML/Graphics.hpp>
#include <windows.h>
#include <iostream>
#include <queue>
#include <vector>
#include <string>
#include <optional> // Required for std::optional

// ============================================================================
// Application Configuration Parameters
// ============================================================================
namespace Config {
    const std::string SPRITE_SHEET_PATH = "assets/totoro_idle.png";
    const sf::Color CHROMA_KEY          = sf::Color(255, 0, 255); // Magenta used for Win32 transparency
    
    constexpr int GRID_COLS             = 4;     // Sprite sheet column count
    constexpr int GRID_ROWS             = 2;     // Sprite sheet row count
    constexpr float FRAME_TIME_SEC      = 5.0f;  // Duration each sprite frame remains visible
    constexpr float SCALE_FACTOR        = 0.5f;  // Visual scale relative to original resolution
    constexpr unsigned int TARGET_FPS   = 60;    // Target framerate cap
}

// ============================================================================
// Platform-Specific Utilities (Windows API)
// ============================================================================

/**
 * @brief Configures a native Windows HWND handle to support chroma-key layered transparency,
 *        removes default window borders (borderless popup), and pins the window always-on-top.
 */
void applyWin32TransparentStyle(sf::WindowHandle handle, sf::Color keyColor) {
    HWND hwnd = static_cast<HWND>(handle);

    // Set borderless window style (WS_POPUP)
    LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
    SetWindowLongPtr(hwnd, GWL_STYLE, style | WS_POPUP);

    // Apply extended styles for layered transparent rendering and always-on-top behavior
    LONG_PTR exStyle = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, exStyle | WS_EX_LAYERED | WS_EX_TOPMOST);

    // Map specified RGB key color to 100% transparency
    COLORREF chromaKey = RGB(keyColor.r, keyColor.g, keyColor.b);
    SetLayeredWindowAttributes(hwnd, chromaKey, 0, LWA_COLORKEY);

    // Force Windows window manager to immediately refresh window frame styles
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, 
                 SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
}

// ============================================================================
// Image Processing Pipeline
// ============================================================================

/**
 * @brief Performs a 4-directional Breadth-First Search (BFS) starting from top-left (0,0)
 *        to flood-fill grid backgrounds with Magenta (#FF00FF). Stops at dark character outlines
 *        to preserve inner white/cream details.
 */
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

        // Convert outer background pixel to chroma-key color
        image.setPixel(current, fillKey);

        for (int i = 0; i < 4; ++i) {
            const int nx = static_cast<int>(current.x) + dx[i];
            const int ny = static_cast<int>(current.y) + dy[i];

            if (nx >= 0 && nx < static_cast<int>(size.x) && 
                ny >= 0 && ny < static_cast<int>(size.y)) {
                
                if (!visited[nx][ny]) {
                    const sf::Color pixel = image.getPixel({static_cast<unsigned int>(nx), 
                                                            static_cast<unsigned int>(ny)});

                    // Check if pixel represents dark line-art border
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

    /**
     * @brief Loads assets, prepares transparency layers, calculates dynamic dimensions,
     *        and initializes the native window context.
     */
    bool initialize() {
        // 1. Load image asset from disk
        sf::Image rawImage;
        if (!rawImage.loadFromFile(Config::SPRITE_SHEET_PATH)) {
            std::cerr << "[Error] Failed to load sprite sheet: " << Config::SPRITE_SHEET_PATH << std::endl;
            return false;
        }

        // 2. Pre-process background pixels
        replaceBackgroundWithChromaKey(rawImage, Config::CHROMA_KEY);

        // 3. Upload cleaned image buffer to GPU texture
        if (!m_texture.loadFromImage(rawImage)) {
            std::cerr << "[Error] Failed to convert image to texture buffer." << std::endl;
            return false;
        }

        // 4. Calculate dimensions dynamically based on input resolution
        const sf::Vector2u totalSize = rawImage.getSize();
        m_frameWidth  = totalSize.x / Config::GRID_COLS;
        m_frameHeight = totalSize.y / Config::GRID_ROWS;
        m_totalFrames = Config::GRID_COLS * Config::GRID_ROWS;

        const unsigned int windowWidth  = static_cast<unsigned int>(m_frameWidth * Config::SCALE_FACTOR);
        const unsigned int windowHeight = static_cast<unsigned int>(m_frameHeight * Config::SCALE_FACTOR);

        // 5. Construct SFML borderless window
        m_window.create(sf::VideoMode({windowWidth, windowHeight}), "Totoro Companion", sf::Style::None);
        m_window.setFramerateLimit(Config::TARGET_FPS);

        // 6. Apply native Windows OS transparency
        applyWin32TransparentStyle(m_window.getNativeHandle(), Config::CHROMA_KEY);

        // 7. Instantiate sf::Sprite safely via std::optional post-texture loading
        m_sprite.emplace(m_texture);
        m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});
        updateTextureFrame(0);

        return true;
    }

    /**
     * @brief Main application execution loop.
     */
    void run() {
        while (m_window.isOpen()) {
            processEvents();
            updateAnimation();
            render();
        }
    }

private:
    /**
     * @brief Updates the sprite texture rectangle to isolate the active grid cell.
     */
    void updateTextureFrame(int frameIndex) {
        const int col = frameIndex % Config::GRID_COLS;
        const int row = frameIndex / Config::GRID_COLS;

        const int frameX = col * m_frameWidth;
        const int frameY = row * m_frameHeight;

        if (m_sprite) {
            m_sprite->setTextureRect(sf::IntRect({frameX, frameY}, {m_frameWidth, m_frameHeight}));
        }
    }

    /**
     * @brief Processes window, keyboard, and mouse interactions.
     */
    void processEvents() {
        while (const auto event = m_window.pollEvent()) {
            // Close on Escape key
            if (const auto* keyPressed = event->getIf<sf::Event::KeyPressed>()) {
                if (keyPressed->scancode == sf::Keyboard::Scan::Escape) {
                    m_window.close();
                }
            }
            
            // Native OS Dragging
            if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mousePressed->button == sf::Mouse::Button::Left) {
                    HWND hwnd = static_cast<HWND>(m_window.getNativeHandle());
                    ReleaseCapture();
                    SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
            }
        }
    }

    /**
     * @brief Cycles frame indices every N seconds.
     */
    void updateAnimation() {
        if (m_animClock.getElapsedTime().asSeconds() >= Config::FRAME_TIME_SEC) {
            m_currentFrame = (m_currentFrame + 1) % m_totalFrames;
            updateTextureFrame(m_currentFrame);
            m_animClock.restart();
        }
    }

    /**
     * @brief Renders the current frame onto a chroma-keyed transparent background.
     */
    void render() {
        m_window.clear(Config::CHROMA_KEY);
        if (m_sprite) {
            m_window.draw(*m_sprite);
        }
        m_window.display();
    }

    // Member Variables
    sf::RenderWindow           m_window;
    sf::Texture                m_texture;
    std::optional<sf::Sprite>  m_sprite; // Delayed initialization for SFML 3 compatibility
    sf::Clock                  m_animClock;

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