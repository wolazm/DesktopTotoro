/**
 * @file DesktopCompanion.cpp
 *  Implementation of the DesktopCompanion main application controller.
 * 
 * Manages the dual-window lifecycle (Totoro Main Window & Catbus Standalone Clock),
 * Win32 borderless transparent window integration, OpenWeatherMap background worker,
 * SFML 3 event processing, dynamic audio-reactive visuals, and particle systems.
 */

#include "DesktopCompanion.hpp"
#include "Utils.hpp"
#include <windows.h>
#include <iostream>
#include <cmath>
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <filesystem>

namespace fs = std::filesystem;

// =============================================================================
// Lifecycle & Destructor
// =============================================================================

/**
 *  Destructor for DesktopCompanion.
 * Ensures the OpenWeatherMap worker thread is safely flagged to stop and joined
 * before destruction to prevent dangling thread exceptions or memory leaks.
 */
DesktopCompanion::~DesktopCompanion() {
    m_stopWeatherThread = true;
    if (m_weatherThread.joinable()) {
        m_weatherThread.join();
    }
}

// =============================================================================
// Initialization Pipeline
// =============================================================================

/**
 *  Initializer for textures, windows, audio tracks, and UI controls.
 * @return True if essential assets and window creation succeed, false otherwise.
 */
bool DesktopCompanion::initialize() {
    // -------------------------------------------------------------------------
    // 1. Load Main Totoro Sprite Sheets & Chroma Key Processing
    // -------------------------------------------------------------------------
    sf::Image rawIdleImage;
    if (!rawIdleImage.loadFromFile(Config::SPRITE_SHEET_PATH)) {
        std::cerr << "[Error] Failed to load sprite sheet: " << Config::SPRITE_SHEET_PATH << std::endl;
        return false;
    }
    // Convert green-screen chroma key pixels into full transparency (0 Alpha)
    replaceBackgroundWithChromaKey(rawIdleImage, Config::CHROMA_KEY);
    if (!m_idleTexture.loadFromImage(rawIdleImage)) {
        std::cerr << "[Error] Failed to convert idle image to texture." << std::endl;
        return false;
    }

    // Attempt to load rain variant sprite sheet; fall back to idle texture if unavailable
    sf::Image rawRainImage;
    if (rawRainImage.loadFromFile(Config::RAIN_SPRITE_SHEET_PATH)) {
        replaceBackgroundWithChromaKey(rawRainImage, Config::CHROMA_KEY);
        if (m_rainTexture.loadFromImage(rawRainImage)) {
            m_hasRainTexture = true;
        }
    } else {
        m_rainTexture = m_idleTexture;
    }

    // Populate local playlist from audio directories
    scanPlaylist();

    // Calculate individual sprite frame dimensions based on grid parameters
    const sf::Vector2u totalSize = rawIdleImage.getSize();
    m_frameWidth  = totalSize.x / Config::GRID_COLS;
    m_frameHeight = totalSize.y / Config::GRID_ROWS;
    m_totalFrames = Config::GRID_COLS * Config::GRID_ROWS;

    const float spriteWidth  = static_cast<float>(m_frameWidth * Config::SCALE_FACTOR);
    const float spriteHeight = static_cast<float>(m_frameHeight * Config::SCALE_FACTOR);

    // Calculate window bounds with additional top padding for floating UI/Marquee
    const float windowWidth  = spriteWidth;
    const float windowHeight = spriteHeight + Config::TOP_PADDING;

    // Create primary borderless SFML window using SFML 3 Vector2u mode syntax
    m_window.create(sf::VideoMode({static_cast<unsigned int>(windowWidth), 
                                   static_cast<unsigned int>(windowHeight)}), 
                    "Totoro Companion", sf::Style::None);
    m_window.setFramerateLimit(Config::TARGET_FPS);

    // Position window at bottom-right corner of desktop work area (above taskbar)
    int mainX = 0, mainY = 0;
    RECT workArea;
    if (SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0)) {
        mainX = workArea.right - static_cast<int>(windowWidth);
        mainY = workArea.bottom - static_cast<int>(windowHeight);
        m_window.setPosition({mainX, mainY});
    }

    // Apply Win32 WS_EX_LAYERED style to make green background transparent
    applyWin32TransparentStyle(m_window.getNativeHandle(), Config::CHROMA_KEY);

    // Initialize main sprite properties and anchor origin to bottom-center
    m_sprite.emplace(m_idleTexture);
    m_sprite->setOrigin({static_cast<float>(m_frameWidth) / 2.0f, static_cast<float>(m_frameHeight)});
    m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});

    updateTextureFrame(0);

    // Load font and initialize text styles for Catbus sign overlay
    if (m_font.openFromFile(Config::FONT_PATH)) {
        m_hasFont = true;
        m_catbusClockText.emplace(m_font, "", 16);
        m_catbusClockText->setFillColor(sf::Color(255, 235, 170)); 
        m_catbusClockText->setOutlineColor(sf::Color(20, 10, 5));
        m_catbusClockText->setOutlineThickness(1.5f);
    }

    // -------------------------------------------------------------------------
    // 2. Initialize Standalone Catbus Clock Window
    // -------------------------------------------------------------------------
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
            
            // Position Catbus directly above Totoro's main window
            m_clockWindow.setPosition({mainX + static_cast<int>((windowWidth - Config::CATBUS_STANDALONE_WIDTH) / 2.0f), 
                                       mainY - static_cast<int>(clockHeight) - 10});

            applyWin32TransparentStyle(m_clockWindow.getNativeHandle(), Config::CHROMA_KEY);

            m_catbusSprite.emplace(m_catbusTexture);
            m_catbusSprite->setScale({clockScale, clockScale});
            m_catbusSprite->setPosition({0.0f, 0.0f});
        }
    }

    // Pick random initial track if playlist is non-empty
    if (!m_playlist.empty()) {
        std::uniform_int_distribution<size_t> dist(0, m_playlist.size() - 1);
        size_t initialIndex = dist(m_rng);
        loadTrack(initialIndex, false);
    }

    // -------------------------------------------------------------------------
    // 3. Media Controls UI Setup (Play/Pause, Prev, Next buttons)
    // -------------------------------------------------------------------------
    const float centerPointX = (windowWidth / 2.0f) + 18.0f; 
    const float topPointY    = Config::TOP_PADDING + 22.0f; 
    const float buttonOffset = 42.0f;                        

    // Play/Pause central button background
    m_playBg.setRadius(20.0f);
    m_playBg.setOrigin({20.0f, 20.0f});
    m_playBg.setFillColor(sf::Color(0, 0, 0, 200));
    m_playBg.setOutlineColor(sf::Color::White);
    m_playBg.setOutlineThickness(2.0f);
    m_playBg.setPosition({centerPointX, topPointY});

    // Play icon triangle
    m_playIcon.setPointCount(3);
    m_playIcon.setPoint(0, {0.0f, -8.0f});
    m_playIcon.setPoint(1, {0.0f, 8.0f});
    m_playIcon.setPoint(2, {12.0f, 0.0f});
    m_playIcon.setOrigin({4.0f, 0.0f});
    m_playIcon.setFillColor(sf::Color::White);
    m_playIcon.setPosition({centerPointX, topPointY});

    // Pause icon twin bars
    m_pauseBar1.setSize({4.0f, 16.0f});
    m_pauseBar1.setFillColor(sf::Color::White);
    m_pauseBar1.setOrigin({2.0f, 8.0f});
    m_pauseBar1.setPosition({centerPointX - 4.0f, topPointY});

    m_pauseBar2.setSize({4.0f, 16.0f});
    m_pauseBar2.setFillColor(sf::Color::White);
    m_pauseBar2.setOrigin({2.0f, 8.0f});
    m_pauseBar2.setPosition({centerPointX + 4.0f, topPointY});

    // Previous track button UI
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

    // Next track button UI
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

    // -------------------------------------------------------------------------
    // 4. Background Workers
    // -------------------------------------------------------------------------
    startWeatherWorker();

    return true;
}

// =============================================================================
// Application Loop
// =============================================================================

/**
 *  Core application execution loop. Runs delta clock and updates subsystems.
 */
void DesktopCompanion::run() {
    sf::Clock deltaClock;
    while (m_window.isOpen()) {
        float dt = deltaClock.restart().asSeconds();
        processEvents(dt);
        updateAnimation(dt);
        render();
    }
}

// =============================================================================
// Text & UI Updating Logic
// =============================================================================

/**
 *  Rebuilds the scrolling marquee text string combining track name and weather details.
 */
void DesktopCompanion::updateMarqueeText() {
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

/**
 *  Updates the Catbus destination sign string based on Pomodoro mode or clock time.
 * @param dt Delta time in seconds since the last frame.
 */
void DesktopCompanion::updateCatbusSignText(float dt) {
    if (!m_hasFont || !m_catbusClockText || !m_clockWindow.isOpen()) return;

    std::string displayText;

    if (m_pomodoroMode == PomodoroMode::Clock) {
        displayText = getCurrentTimeString();
    } else {
        // Countdown timer state management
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

    // Center text origin within the Catbus sign destination box
    sf::FloatRect textBounds = m_catbusClockText->getLocalBounds();
    m_catbusClockText->setOrigin({textBounds.size.x / 2.0f, textBounds.size.y / 2.0f});

    const float winWidth  = static_cast<float>(m_clockWindow.getSize().x);
    const float winHeight = static_cast<float>(m_clockWindow.getSize().y);
    m_catbusClockText->setPosition({winWidth / 2.0f, winHeight * 0.28f});
}

// =============================================================================
// Helper Graphics & Effects
// =============================================================================

/**
 *  Procedurally renders a 5-petal flower particle for pet/click interactions.
 * @param flower FlowerParticle struct detailing position, scale, rot, and colors.
 */
void DesktopCompanion::drawFlower(const FlowerParticle& flower) {
    std::uint8_t a = static_cast<std::uint8_t>(std::clamp(flower.alpha, 0.0f, 255.0f));

    sf::Color petalCol = flower.petalColor;
    petalCol.a = a;

    sf::Color centerCol = flower.centerColor;
    centerCol.a = a;

    constexpr int PETAL_COUNT = 5;
    float petalDistance = 7.0f * flower.scale;
    float petalRadius   = 6.5f * flower.scale;
    float centerRadius  = 5.0f * flower.scale;

    // Draw surrounding petals
    for (int i = 0; i < PETAL_COUNT; ++i) {
        float angle = (i * 2.0f * 3.14159f / PETAL_COUNT) + (flower.rotation * 3.14159f / 180.0f);
        sf::Vector2f petalPos = flower.position + sf::Vector2f(std::cos(angle), std::sin(angle)) * petalDistance;

        sf::CircleShape petal(petalRadius);
        petal.setOrigin({petalRadius, petalRadius});
        petal.setPosition(petalPos);
        petal.setFillColor(petalCol);
        m_window.draw(petal);
    }

    // Draw central flower core
    sf::CircleShape center(centerRadius);
    center.setOrigin({centerRadius, centerRadius});
    center.setPosition(flower.position);
    center.setFillColor(centerCol);
    m_window.draw(center);
}

/**
 *  Spawns rain splash particles when drops collide with leaf/head/ground.
 * @param hitPos Exact collision coordinate vector.
 * @param bounceDirX Horizontal deflection velocity multiplier based on curve offset.
 */
void DesktopCompanion::spawnRainSplash(sf::Vector2f hitPos, float bounceDirX) {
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

// =============================================================================
// Asynchronous Weather Fetching
// =============================================================================

/**
 *  Launches dedicated background thread for OpenWeatherMap HTTP API updates via WinINet.
 */
void DesktopCompanion::startWeatherWorker() {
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

            // Sleep in 1-second increments to stay responsive to thread interruption
            for (int i = 0; i < Config::WEATHER_UPDATE_INTERVAL_SEC && !m_stopWeatherThread; ++i) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }
    });
}

// =============================================================================
// Playlist & Audio Processing
// =============================================================================

/**
 *  Scans directories (`music/`, `assets/`, fallback) for valid audio files.
 */
void DesktopCompanion::scanPlaylist() {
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

/**
 *  Loads a music track by playlist index and prepares PCM analysis buffer.
 * @param index Playlist index.
 * @param startPlaying Immediate playback flag.
 * @return True if loaded successfully, false otherwise.
 */
bool DesktopCompanion::loadTrack(size_t index, bool startPlaying) {
    if (m_playlist.empty() || index >= m_playlist.size()) return false;

    m_music.stop();

    const std::string& path = m_playlist[index];
    if (!m_music.openFromFile(path)) {
        std::cerr << "[Error] Failed to open track: " << path << std::endl;
        return false;
    }

    // Load PCM sample data into memory buffer for beat detection RMS analysis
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

/**
 *  Triggers physical pet squish effect and flower bloom particle.
 * @param clickPos Mouse click coordinate relative to window.
 */
void DesktopCompanion::triggerPetEffect(sf::Vector2f clickPos) {
    m_squishTimer = 0.25f;

    static const sf::Color PETAL_PALETTE[] = {
        sf::Color(255, 183, 197), 
        sf::Color(255, 209, 220), 
        sf::Color(225, 200, 255), 
        sf::Color(255, 255, 235), 
        sf::Color(255, 218, 185)  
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

/**
 *  Toggles music state between Play and Pause.
 */
void DesktopCompanion::toggleMusic() {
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

/**
 *  Navigates to previous music track or pops track history stack.
 */
void DesktopCompanion::previousTrack() {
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

/**
 *  Picks a random non-repeating track and appends current track to history.
 */
void DesktopCompanion::nextTrack() {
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

// =============================================================================
// State & Physics Animation Update Engine
// =============================================================================

/**
 *  Comprehensive animation and physics update pipeline executed every frame.
 * @param dt Delta time in seconds since last frame.
 */
void DesktopCompanion::updateAnimation(float dt) {
    updateCatbusSignText(dt);

    // Swap sprite texture if rain state changes dynamically
    bool currentRainState = m_isRaining.load();
    if (currentRainState != m_showingRainState) {
        m_showingRainState = currentRainState;
        
        if (m_sprite) {
            m_sprite->setTexture(m_showingRainState ? m_rainTexture : m_idleTexture);
            updateTextureFrame(m_currentFrame);
        }
    }

    // Step sprite sheet frame animation based on timer
    if (m_animClock.getElapsedTime().asSeconds() >= Config::FRAME_TIME_SEC) {
        m_currentFrame = (m_currentFrame + 1) % m_totalFrames;
        updateTextureFrame(m_currentFrame);
        m_animClock.restart();
    }

    // Auto-advance playlist when playing track reaches end
    if (m_hasAudio && m_wasPlaying && m_music.getStatus() == sf::Music::Status::Stopped) {
        nextTrack();
    }

    // -------------------------------------------------------------------------
    // Raindrop Physics & Collision Detection
    // -------------------------------------------------------------------------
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

    for (auto it = m_raindrops.begin(); it != m_raindrops.end(); ) {
        it->position.y += it->speed * dt;
        it->position.x -= it->speed * 0.12f * dt; // Slight wind slant

        bool collided = false;

        // Collision checking against leaf umbrella curve (Rain mode)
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
        // Collision checking against head curve (Idle mode)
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

        // Floor collision fallback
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

    // Splash particle dynamics
    for (auto it = m_splashes.begin(); it != m_splashes.end(); ) {
        it->position += it->velocity * dt;
        it->velocity.y += 380.0f * dt; // Gravity
        it->lifetime -= dt;

        if (it->lifetime <= 0.0f) {
            it = m_splashes.erase(it);
        } else {
            ++it;
        }
    }

    // -------------------------------------------------------------------------
    // Audio Spectrum RMS Analysis & Beat Detection (Soot Sprite Spawning)
    // -------------------------------------------------------------------------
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
            m_audioEnergy = m_audioEnergy * 0.7f + rms * 0.3f; // Smooth energy transition

            m_beatCooldown -= dt;
            if (rms > 0.04f && rms > m_audioEnergy * 1.1f && m_beatCooldown <= 0.0f) {
                isBeatDetected = true;
                m_beatCooldown = 0.28f;
            }
        } 
        // Fallback synthetic rhythm pulsing if sound buffer loading is unsupported
        else {
            m_rhythmTimer += dt;
            m_audioEnergy = 0.15f + 0.12f * std::sin(m_rhythmTimer * 12.566f);

            m_beatCooldown -= dt;
            if (m_beatCooldown <= 0.0f) {
                isBeatDetected = true;
                m_beatCooldown = 0.45f; 
            }
        }

        // Spawn Soot Sprites on beat detection
        if (isBeatDetected) {
            static const sf::Color STAR_PALETTE[] = {
                sf::Color(255, 255, 255), 
                sf::Color(255, 170, 200), 
                sf::Color(160, 245, 180), 
                sf::Color(255, 235, 120)  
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

    // Soot sprite particle physics & oscillation
    for (auto it = m_sootSprites.begin(); it != m_sootSprites.end(); ) {
        it->position += it->velocity * dt;
        it->velocity.y += 35.0f * dt; // Slow upward float
        it->velocity.x += std::sin(it->wigglePhase * 4.0f) * 20.0f * dt;
        it->wigglePhase += dt * 5.0f;

        it->lifetime -= dt;

        if (it->lifetime <= 0.0f) {
            it = m_sootSprites.erase(it);
        } else {
            ++it;
        }
    }

    // -------------------------------------------------------------------------
    // Marquee Scrolling & UI Hover Fading
    // -------------------------------------------------------------------------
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

    // -------------------------------------------------------------------------
    // Sprite Squash/Stretch & Dynamic Music Bouncing
    // -------------------------------------------------------------------------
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

    // Flower particle lifecycle & blooming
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

// =============================================================================
// Sprite Rendering & Frame Calculations
// =============================================================================

/**
 *  Selects active sub-rect frame from sprite sheet grid.
 * @param frameIndex Sequential frame index.
 */
void DesktopCompanion::updateTextureFrame(int frameIndex) {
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

/**
 *  Renders Soot Sprite fuzzy bodies, moving eyes, and transformation into Konpeitō stars.
 * @param soot Active SootSprite particle state reference.
 */
void DesktopCompanion::drawSootSprite(const SootSprite& soot) {
    float lifeProgress = 1.0f - (soot.lifetime / soot.maxLifetime);

    // Initial phase: render black fuzzy body with animated pupils
    if (lifeProgress < 0.4f) {
        sf::Color bodyColor(20, 20, 20, 255);
        sf::Color eyeWhite(255, 255, 255, 255);
        sf::Color eyePupil(0, 0, 0, 255);

        sf::CircleShape body(soot.size);
        body.setOrigin({soot.size, soot.size});
        body.setPosition(soot.position);
        body.setFillColor(bodyColor);
        m_window.draw(body);

        // Render spikes around outer body edge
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

        // Render white eye background circles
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

        // Offset pupils in velocity direction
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
    } 
    // Later phase: transform into a spinning Konpeitō candy star using sf::ConvexShape
    else {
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

// =============================================================================
// SFML 3 & Win32 Event Processing
// =============================================================================

/**
 *  Handles SFML 3 std::optional event loop and Win32 borderless drag messages.
 * @param dt Delta time in seconds since last frame.
 */
void DesktopCompanion::processEvents(float dt) {
    // -------------------------------------------------------------------------
    // Catbus Clock Window Event Loop
    // -------------------------------------------------------------------------
    if (m_clockWindow.isOpen()) {
        while (const auto event = m_clockWindow.pollEvent()) {
            if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mousePressed->button == sf::Mouse::Button::Left) {
                    sf::Vector2f clickPos(static_cast<float>(mousePressed->position.x), 
                                          static_cast<float>(mousePressed->position.y));

                    float winWidth  = static_cast<float>(m_clockWindow.getSize().x);
                    float winHeight = static_cast<float>(m_clockWindow.getSize().y);

                    sf::FloatRect boardBounds({winWidth * 0.18f, winHeight * 0.10f}, 
                                              {winWidth * 0.64f, winHeight * 0.35f});

                    // Cycle Pomodoro state on sign board click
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

                    // Forward drag message to Win32 title bar handler for smooth dragging
                    HWND hwndClock = static_cast<HWND>(m_clockWindow.getNativeHandle());
                    ReleaseCapture();
                    SendMessage(hwndClock, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // Main Totoro Companion Window Event Loop
    // -------------------------------------------------------------------------
    while (const auto event = m_window.pollEvent()) {
        // SFML 3 modern typed key event checking using getIf<T>()
        if (const auto* keyPressed = event->getIf<sf::Event::KeyPressed>()) {
            if (keyPressed->scancode == sf::Keyboard::Scan::Escape) {
                m_window.close();
                if (m_clockWindow.isOpen()) m_clockWindow.close();
            }
            // Debug key 'R': toggle manual rain simulation
            if (keyPressed->scancode == sf::Keyboard::Scan::R) {
                m_isRaining = !m_isRaining;
                m_weatherCondition = m_isRaining.load() ? "Rain" : "Sunny";
                updateMarqueeText();
                std::cout << "[Debug] Rain toggled: " << (m_isRaining ? "ON" : "OFF") << std::endl;
            }
            // Debug key 'T': decrement temperature readout
            if (keyPressed->scancode == sf::Keyboard::Scan::T) {
                m_currentTemp = m_currentTemp.load() - 10.0f;
                updateMarqueeText();
                std::cout << "[Debug] Temp set to: " << m_currentTemp.load() << "F" << std::endl;
            }
            // Debug key 'Y': increment temperature readout
            if (keyPressed->scancode == sf::Keyboard::Scan::Y) {
                m_currentTemp = m_currentTemp.load() + 10.0f;
                updateMarqueeText();
                std::cout << "[Debug] Temp set to: " << m_currentTemp.load() << "F" << std::endl;
            }
        }

        // Mouse hover tracking
        if (event->getIf<sf::Event::MouseEntered>()) {
            m_isHovered  = true;
            m_hoverTimer = 0.5f; 
        }
        if (event->getIf<sf::Event::MouseLeft>()) {
            m_hoverTimer = 0.2f; 
        }
        
        // Mouse click routing (UI buttons vs pet interaction vs Win32 drag)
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
                    // Ignore clicks directly on scrolling text body
                }
                else {
                    triggerPetEffect(clickPos);

                    // Pass click drag message directly to Win32 window manager
                    HWND hwnd = static_cast<HWND>(m_window.getNativeHandle());
                    ReleaseCapture();
                    SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
            }
        }
    }
}

// =============================================================================
// Rendering Pipeline
// =============================================================================

/**
 *  Renders all visual components across both SFML windows.
 */
void DesktopCompanion::render() {
    // -------------------------------------------------------------------------
    // 1. Render Catbus Window
    // -------------------------------------------------------------------------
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

    // -------------------------------------------------------------------------
    // 2. Render Primary Totoro Companion Window
    // -------------------------------------------------------------------------
    m_window.clear(Config::CHROMA_KEY);

    // Draw active Totoro sprite
    if (m_sprite) {
        m_window.draw(*m_sprite);
    }

    // Draw active raindrops
    for (const auto& drop : m_raindrops) {
        sf::RectangleShape line({1.5f, drop.length});
        line.setPosition(drop.position);
        line.setFillColor(sf::Color(180, 210, 255, 255));
        line.setRotation(sf::degrees(7.0f));
        m_window.draw(line);
    }

    // Draw rain splash droplets
    for (const auto& splash : m_splashes) {
        sf::CircleShape dot(splash.size);
        dot.setOrigin({splash.size, splash.size});
        dot.setPosition(splash.position);
        dot.setFillColor(sf::Color(220, 240, 255, 255));
        m_window.draw(dot);
    }

    // Draw audio-reactive Soot Sprites / Konpeitō stars
    for (const auto& soot : m_sootSprites) {
        drawSootSprite(soot);
    }

    // Draw marquee music/weather ticker text
    if (m_hasFont && m_trackText && m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing) {
        m_window.draw(*m_trackText);
    }

    // Draw pet blooming flower particles
    for (const auto& flower : m_flowers) {
        drawFlower(flower);
    }

    // Draw hovering media controls UI on mouse-over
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