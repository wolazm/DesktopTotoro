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
#include <chrono>

namespace fs = std::filesystem;

namespace {
    constexpr float PI = 3.14159265f;

    TrayController::Hotkeys hotkeysFrom(const Settings& settings) {
        TrayController::Hotkeys keys;
        keys.playPause    = settings.hotkeyPlayPause;
        keys.next         = settings.hotkeyNext;
        keys.previous     = settings.hotkeyPrevious;
        keys.toggleSource = settings.hotkeyToggleSource;
        return keys;
    }

    // True if a window at pos would be at least partly visible on some monitor
    // (a saved position can point at a monitor that has since been unplugged)
    // Physical window size for a logical size at a display scale
    sf::Vector2u scaledSize(sf::Vector2f logical, float scale) {
        return {static_cast<unsigned int>(std::lround(logical.x * scale)),
                static_cast<unsigned int>(std::lround(logical.y * scale))};
    }

    bool isOnAnyMonitor(sf::Vector2i pos, sf::Vector2u size) {
        RECT rect{pos.x, pos.y, pos.x + static_cast<LONG>(size.x), pos.y + static_cast<LONG>(size.y)};
        return MonitorFromRect(&rect, MONITOR_DEFAULTTONULL) != nullptr;
    }

    // Removes every element matching pred (single O(n) pass instead of repeated erase)
    template <typename T, typename Pred>
    void eraseIf(std::vector<T>& vec, Pred pred) {
        vec.erase(std::remove_if(vec.begin(), vec.end(), pred), vec.end());
    }

    bool isAudioExtension(const fs::path& path) {
        std::string ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return ext == ".mp3" || ext == ".wav" || ext == ".ogg" || ext == ".flac";
    }

    // Loads an image, keys out its background, and uploads it as a texture
    bool loadChromaKeyedTexture(const std::string& path, sf::Texture& texture) {
        sf::Image image;
        if (!image.loadFromFile(path)) return false;
        replaceBackgroundWithChromaKey(image, Config::CHROMA_KEY);
        return texture.loadFromImage(image);
    }

    void styleButtonBg(sf::CircleShape& bg, float radius, float outline, sf::Vector2f pos) {
        bg.setRadius(radius);
        bg.setOrigin({radius, radius});
        bg.setFillColor(sf::Color(0, 0, 0, 200));
        bg.setOutlineColor(sf::Color::White);
        bg.setOutlineThickness(outline);
        bg.setPosition(pos);
    }

    void styleTriangle(sf::ConvexShape& tri, sf::Vector2f p0, sf::Vector2f p1, sf::Vector2f p2,
                       sf::Vector2f origin, sf::Vector2f pos) {
        tri.setPointCount(3);
        tri.setPoint(0, p0);
        tri.setPoint(1, p1);
        tri.setPoint(2, p2);
        tri.setOrigin(origin);
        tri.setFillColor(sf::Color::White);
        tri.setPosition(pos);
    }

    void styleBar(sf::RectangleShape& bar, sf::Vector2f size, sf::Vector2f pos) {
        bar.setSize(size);
        bar.setFillColor(sf::Color::White);
        bar.setOrigin({size.x / 2.0f, size.y / 2.0f});
        bar.setPosition(pos);
    }
}

// =============================================================================
// Lifecycle & Destructor
// =============================================================================

/**
 *  Destructor for DesktopCompanion.
 * Wakes and joins the weather worker, then removes the tray icon and hotkeys.
 */
DesktopCompanion::~DesktopCompanion() {
    stopWeatherWorker();
    m_tray.stop();
}

// =============================================================================
// Initialization Pipeline
// =============================================================================

/**
 *  Initializer for textures, windows, audio tracks, and UI controls.
 * @return True if essential assets and window creation succeed, false otherwise.
 */
bool DesktopCompanion::initialize() {
    // Load settings first; saving straight back creates the file on first run
    // and fills in any keys added by newer versions
    m_settingsPath = Settings::defaultPath();
    m_settings     = Settings::load(m_settingsPath);
    saveSettings();
    std::cout << "[Info] Settings: " << m_settingsPath.u8string() << std::endl;

    // -------------------------------------------------------------------------
    // 1. Load Main Totoro Sprite Sheets & Chroma Key Processing
    // -------------------------------------------------------------------------
    if (!loadChromaKeyedTexture(Config::SPRITE_SHEET_PATH, m_idleTexture)) {
        std::cerr << "[Error] Failed to load sprite sheet: " << Config::SPRITE_SHEET_PATH << std::endl;
        return false;
    }

    // Rain variant is optional; the idle texture is used whenever it is unavailable
    m_hasRainTexture = loadChromaKeyedTexture(Config::RAIN_SPRITE_SHEET_PATH, m_rainTexture);

    // Populate local playlist from audio directories
    scanPlaylist();

    // Calculate individual sprite frame dimensions based on grid parameters
    const sf::Vector2u totalSize = m_idleTexture.getSize();
    m_frameWidth  = static_cast<int>(totalSize.x) / Config::GRID_COLS;
    m_frameHeight = static_cast<int>(totalSize.y) / Config::GRID_ROWS;
    m_totalFrames = Config::GRID_COLS * Config::GRID_ROWS;

    const float spriteWidth  = static_cast<float>(m_frameWidth) * Config::SCALE_FACTOR;
    const float spriteHeight = static_cast<float>(m_frameHeight) * Config::SCALE_FACTOR;

    // Calculate window bounds with additional top padding for floating UI/Marquee.
    // These are logical units; the real window is this times the display scale.
    const float windowWidth  = spriteWidth;
    const float windowHeight = spriteHeight + Config::TOP_PADDING;
    m_mainLogicalSize = {windowWidth, windowHeight};

    // Size for the scale of the monitor it will appear on, so a saved position
    // isn't shifted by a resize right after placement
    const sf::IntRect primaryWork = getWorkAreaAt({0, 0});
    m_mainScale = getDpiForPoint(m_settings.totoroPosition.value_or(
                      primaryWork.position + primaryWork.size - sf::Vector2i{1, 1})) / 96.0f;

    // Create primary borderless SFML window using SFML 3 Vector2u mode syntax
    m_window.create(sf::VideoMode(scaledSize(m_mainLogicalSize, m_mainScale)),
                    "Totoro Companion", sf::Style::None);
    m_window.setView(sf::View(sf::FloatRect({0.0f, 0.0f}, m_mainLogicalSize)));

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
    }

    // -------------------------------------------------------------------------
    // 2. Initialize Standalone Catbus Clock Window
    // -------------------------------------------------------------------------
    if (loadChromaKeyedTexture(Config::CATBUS_SPRITE_PATH, m_catbusTexture)) {
        const sf::Vector2u catbusSize = m_catbusTexture.getSize();
        float clockScale  = Config::CATBUS_STANDALONE_WIDTH / static_cast<float>(catbusSize.x);
        float clockHeight = static_cast<float>(catbusSize.y) * clockScale;

        m_clockLogicalSize = {Config::CATBUS_STANDALONE_WIDTH, clockHeight};
        m_clockScale = getDpiForPoint(m_settings.catbusPosition.value_or(
                           sf::Vector2i{primaryWork.position.x + primaryWork.size.x - 1, primaryWork.position.y})) / 96.0f;

        m_clockWindow.create(sf::VideoMode(scaledSize(m_clockLogicalSize, m_clockScale)),
                             "Catbus Clock", sf::Style::None);
        m_clockWindow.setView(sf::View(sf::FloatRect({0.0f, 0.0f}, m_clockLogicalSize)));

        applyWin32TransparentStyle(m_clockWindow.getNativeHandle(), Config::CHROMA_KEY);

        m_catbusSprite.emplace(m_catbusTexture);
        m_catbusSprite->setScale({clockScale, clockScale});
    }

    // Saved positions (or the default corners), then match each window to the
    // scale of the monitor it actually landed on
    placeWindows();
    updateDpiScales();
    refreshCatbusTextStyle();

    // Pick random initial track if playlist is non-empty
    if (!m_playlist.empty()) {
        loadTrack(randomTrackIndex(), false);
    }

    // -------------------------------------------------------------------------
    // 3. Media Controls UI & Reusable Particle Shapes
    // -------------------------------------------------------------------------
    setupMediaControls(windowWidth);
    m_starShape.setPointCount(12);

    // -------------------------------------------------------------------------
    // 4. Tray Icon, Hotkeys & Background Workers
    // -------------------------------------------------------------------------
    TrayController::refreshStartWithWindowsPath();
    const bool hasTray = m_tray.start(m_idleTexture.copyToImage(),
                                      sf::IntRect({0, 0}, {m_frameWidth, m_frameHeight}),
                                      Config::CHROMA_KEY, hotkeysFrom(m_settings), m_settingsPath);
    if (!hasTray) {
        m_settings.showTotoro = true; // Without a tray icon, a hidden Totoro couldn't be brought back
    }

    setTotoroVisible(m_settings.showTotoro);
    setCatbusVisible(m_settings.showCatbus);
    syncTrayMenu();

    startWeatherWorker();
    m_systemAudio.start();
    updateMarqueeText();

    return true;
}

// =============================================================================
// Settings, Tray & Window Management
// =============================================================================

/**
 *  Writes settings.ini and remembers its timestamp so our own write
 * isn't mistaken for a user edit.
 */
void DesktopCompanion::saveSettings() {
    if (!m_settings.save(m_settingsPath)) return;
    std::error_code ec;
    m_settingsWriteTime = fs::last_write_time(m_settingsPath, ec);
}

/**
 *  Reloads settings.ini once per second if it was edited (e.g. via "Edit settings...").
 */
void DesktopCompanion::checkSettingsFile(float dt) {
    m_settingsCheckTimer -= dt;
    if (m_settingsCheckTimer > 0.0f) return;
    m_settingsCheckTimer = Config::SETTINGS_POLL_SEC;

    // Same cadence: pick up changes to Windows' display Scale setting
    updateDpiScales();

    std::error_code ec;
    const auto writeTime = fs::last_write_time(m_settingsPath, ec);
    if (ec || writeTime == m_settingsWriteTime) return;
    m_settingsWriteTime = writeTime;

    const Settings previous = m_settings;
    m_settings = Settings::load(m_settingsPath);
    applySettings(previous);
    std::cout << "[Info] Settings reloaded" << std::endl;
}

/**
 *  Applies everything that differs from the previous settings. Expensive work
 * (weather restart, playlist rescan) only happens when its inputs changed.
 */
void DesktopCompanion::applySettings(const Settings& previous) {
    const Settings& s = m_settings;

    if (s.city != previous.city || s.weatherApiKey != previous.weatherApiKey ||
        s.metric != previous.metric || s.weatherUpdateMinutes != previous.weatherUpdateMinutes) {
        if (s.metric != previous.metric) {
            // Convert the shown reading until the next fetch arrives in the new units
            m_currentTemp = s.metric ? (m_currentTemp - 32.0f) * 5.0f / 9.0f
                                     : m_currentTemp * 9.0f / 5.0f + 32.0f;
        }
        stopWeatherWorker();
        startWeatherWorker();
    }

    if (s.musicFolder != previous.musicFolder) {
        m_music.stop();
        m_hasAudio   = false;
        m_wasPlaying = false;
        m_history.clear();
        m_localTrackName.clear();
        scanPlaylist();
        if (!m_playlist.empty()) loadTrack(randomTrackIndex(), false);
    }

    if (s.musicSource != previous.musicSource) {
        const MusicSource wanted = s.musicSource;
        m_settings.musicSource = previous.musicSource;
        setMusicSource(wanted, false); // Already in the file
    }

    m_tray.setHotkeys(hotkeysFrom(s));

    if (s.totoroPosition != previous.totoroPosition || s.catbusPosition != previous.catbusPosition) {
        placeWindows();
        updateDpiScales();
    }
    setTotoroVisible(s.showTotoro);
    setCatbusVisible(s.showCatbus);

    updateMarqueeText();
    syncTrayMenu();
}

/**
 *  Runs the actions chosen from the tray menu or via global hotkeys.
 */
void DesktopCompanion::handleTrayCommands() {
    const unsigned int commands = m_tray.takeCommands();
    if (commands == 0) return;

    if (commands & TrayController::CmdQuit) {
        quit();
        return;
    }

    if (commands & TrayController::CmdPlayPause)    mediaPlayPause();
    if (commands & TrayController::CmdNext)         mediaNext();
    if (commands & TrayController::CmdPrevious)     mediaPrevious();
    if (commands & TrayController::CmdToggleSource) toggleMusicSource();
    if (commands & TrayController::CmdSourceSystem) setMusicSource(MusicSource::System);
    if (commands & TrayController::CmdSourceLocal)  setMusicSource(MusicSource::Local);

    bool changed = false;
    if (commands & TrayController::CmdToggleTotoro) {
        setTotoroVisible(!m_settings.showTotoro);
        changed = true;
    }
    if (commands & TrayController::CmdToggleCatbus) {
        setCatbusVisible(!m_settings.showCatbus);
        changed = true;
    }
    if (commands & TrayController::CmdResetPositions) {
        m_settings.totoroPosition.reset();
        m_settings.catbusPosition.reset();
        placeWindows();
        updateDpiScales();
        changed = true;
    }
    if (changed) saveSettings();

    syncTrayMenu();
}

/**
 *  Mirrors state shown as checkmarks in the tray menu.
 */
void DesktopCompanion::syncTrayMenu() {
    m_tray.setMenuState(m_settings.musicSource == MusicSource::Local,
                        m_settings.showTotoro,
                        m_settings.showCatbus && m_clockWindow.isOpen());
}

void DesktopCompanion::setTotoroVisible(bool visible) {
    m_settings.showTotoro = visible;
    m_window.setVisible(visible);
    if (visible) m_mainDirty = true;
}

void DesktopCompanion::setCatbusVisible(bool visible) {
    m_settings.showCatbus = visible;
    if (!m_clockWindow.isOpen()) return;
    m_clockWindow.setVisible(visible);
    if (visible) m_clockDirty = true;
}

/**
 *  Moves both windows to their saved positions, or to the default corners of the
 * work area (Totoro bottom-right above the taskbar, Catbus top-right) when unset
 * or no longer on any monitor.
 */
void DesktopCompanion::placeWindows() {
    // Desktop work area (screen minus taskbar); falls back to the full primary screen
    RECT workArea{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0);

    auto place = [](sf::RenderWindow& window, const std::optional<sf::Vector2i>& saved, sf::Vector2i fallback) {
        const sf::Vector2i size = sf::Vector2i(window.getSize());
        if (!saved || !isOnAnyMonitor(*saved, window.getSize())) {
            window.setPosition(fallback);
            return;
        }

        // Pull it fully onto that monitor: the window may now be bigger than when the
        // spot was saved (display scale raised) or the resolution may have dropped
        const sf::IntRect work = getWorkAreaAt(*saved + size / 2);
        window.setPosition({
            std::clamp(saved->x, work.position.x, std::max(work.position.x, work.position.x + work.size.x - size.x)),
            std::clamp(saved->y, work.position.y, std::max(work.position.y, work.position.y + work.size.y - size.y))});
    };

    const sf::Vector2u mainSize = m_window.getSize();
    place(m_window, m_settings.totoroPosition,
          {workArea.right - static_cast<int>(mainSize.x), workArea.bottom - static_cast<int>(mainSize.y)});

    if (m_clockWindow.isOpen()) {
        place(m_clockWindow, m_settings.catbusPosition,
              {workArea.right - static_cast<int>(m_clockWindow.getSize().x), workArea.top});
    }
}

/**
 *  Hands a left-button drag to Windows (borderless windows have no title bar) and
 * saves the new position once the drag ends. WM_NCLBUTTONDOWN on HTCAPTION runs
 * the system move loop, so SendMessage returns only after the mouse is released.
 */
void DesktopCompanion::dragWindow(sf::RenderWindow& window, std::optional<sf::Vector2i>& saved) {
    const sf::Vector2i before = window.getPosition();

    HWND hwnd = static_cast<HWND>(window.getNativeHandle());
    ReleaseCapture();
    SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);

    // Dropped on a monitor with different scaling: resize before saving the spot
    updateDpiScales();

    const sf::Vector2i after = window.getPosition();
    if (after != before) {
        saved = after;
        saveSettings();
    }
}

/**
 *  Re-fits both windows to their monitors' display scaling (after a drag, a
 * placement change, or the user changing Windows' Scale setting).
 */
void DesktopCompanion::updateDpiScales() {
    if (fitWindowToDpi(m_window, m_mainLogicalSize, m_mainScale)) {
        updateMarqueeText();     // Re-rasterize text at the new size
        updateTextureFrame(m_currentFrame);
        m_mainDirty = true;
    }
    if (m_clockWindow.isOpen() && fitWindowToDpi(m_clockWindow, m_clockLogicalSize, m_clockScale)) {
        refreshCatbusTextStyle();
    }
}

/**
 *  Resizes a window to logicalSize x the scale of the monitor under its center.
 * Keeps the center in place (so the monitor, and therefore the scale, can't flip
 * back and forth), keeps it against any work-area edge it was touching (so the
 * default corners stay corners), and keeps it inside that monitor's work area.
 * @return True if the scale changed.
 */
bool DesktopCompanion::fitWindowToDpi(sf::RenderWindow& window, sf::Vector2f logicalSize, float& scale) {
    const sf::Vector2i pos    = window.getPosition();
    const sf::Vector2i size   = sf::Vector2i(window.getSize());
    const sf::Vector2i center = pos + size / 2;

    const float newScale = getDpiForPoint(center) / 96.0f;
    if (std::abs(newScale - scale) < 0.01f) return false;
    scale = newScale;

    const sf::Vector2u newSizeU = scaledSize(logicalSize, newScale);
    const sf::Vector2i newSize  = sf::Vector2i(newSizeU);
    const sf::IntRect  work     = getWorkAreaAt(center);
    const int workRight  = work.position.x + work.size.x;
    const int workBottom = work.position.y + work.size.y;
    constexpr int EDGE_SNAP = 2;

    sf::Vector2i newPos = center - newSize / 2;
    if (std::abs(pos.x - work.position.x) <= EDGE_SNAP)        newPos.x = work.position.x;
    else if (std::abs(pos.x + size.x - workRight) <= EDGE_SNAP) newPos.x = workRight - newSize.x;
    if (std::abs(pos.y - work.position.y) <= EDGE_SNAP)         newPos.y = work.position.y;
    else if (std::abs(pos.y + size.y - workBottom) <= EDGE_SNAP) newPos.y = workBottom - newSize.y;

    newPos.x = std::clamp(newPos.x, work.position.x, std::max(work.position.x, workRight - newSize.x));
    newPos.y = std::clamp(newPos.y, work.position.y, std::max(work.position.y, workBottom - newSize.y));

    window.setSize(newSizeU);
    window.setPosition(newPos);
    window.setView(sf::View(sf::FloatRect({0.0f, 0.0f}, logicalSize)));
    return true;
}

/**
 *  Text is rasterized at its character size, so a view scale-up would blur it.
 * Render glyphs at the physical size instead and undo the view scale on the text.
 */
void DesktopCompanion::styleTextForScale(sf::Text& text, unsigned int baseSize, float outline, float scale) {
    text.setCharacterSize(static_cast<unsigned int>(std::lround(baseSize * scale)));
    text.setOutlineThickness(outline * scale);
    text.setScale({1.0f / scale, 1.0f / scale});
}

void DesktopCompanion::refreshCatbusTextStyle() {
    if (!m_catbusClockText) return;
    styleTextForScale(*m_catbusClockText, 16, 1.5f, m_clockScale);
    m_catbusSignString.clear(); // Force a re-layout on the next update
    m_clockDirty = true;
}

/**
 *  Clock -> Focus -> Break -> Clock, using the configured session lengths.
 */
void DesktopCompanion::cyclePomodoro() {
    if (m_pomodoroMode == PomodoroMode::Clock) {
        m_pomodoroMode = PomodoroMode::Focus;
        m_pomodoroTimeRemaining = m_settings.focusMinutes * 60.0f;
        m_pomodoroRunning = true;
    } else if (m_pomodoroMode == PomodoroMode::Focus) {
        m_pomodoroMode = PomodoroMode::Break;
        m_pomodoroTimeRemaining = m_settings.breakMinutes * 60.0f;
        m_pomodoroRunning = true;
    } else {
        m_pomodoroMode = PomodoroMode::Clock;
        m_pomodoroRunning = false;
    }
}

void DesktopCompanion::quit() {
    if (m_clockWindow.isOpen()) m_clockWindow.close();
    m_window.close();
}

/**
 *  Builds the hover media control buttons (Play/Pause, Prev, Next).
 * @param windowWidth Main window width used to center the control row.
 */
void DesktopCompanion::setupMediaControls(float windowWidth) {
    const float centerX      = (windowWidth / 2.0f) + 18.0f;
    const float topY         = Config::TOP_PADDING + 22.0f;
    const float buttonOffset = 42.0f;
    const float prevX        = centerX - buttonOffset;
    const float nextX        = centerX + buttonOffset;

    // Play/Pause central button
    styleButtonBg(m_playBg, 20.0f, 2.0f, {centerX, topY});
    styleTriangle(m_playIcon, {0.0f, -8.0f}, {0.0f, 8.0f}, {12.0f, 0.0f}, {4.0f, 0.0f}, {centerX, topY});
    styleBar(m_pauseBar1, {4.0f, 16.0f}, {centerX - 4.0f, topY});
    styleBar(m_pauseBar2, {4.0f, 16.0f}, {centerX + 4.0f, topY});

    // Previous track button
    styleButtonBg(m_prevBg, 14.0f, 1.5f, {prevX, topY});
    styleTriangle(m_prevTriangle, {0.0f, -6.0f}, {0.0f, 6.0f}, {-8.0f, 0.0f}, {-2.5f, 0.0f}, {prevX, topY});
    styleBar(m_prevBar, {2.5f, 11.0f}, {prevX - 5.0f, topY});

    // Next track button
    styleButtonBg(m_nextBg, 14.0f, 1.5f, {nextX, topY});
    styleTriangle(m_nextTriangle, {0.0f, -6.0f}, {0.0f, 6.0f}, {8.0f, 0.0f}, {2.5f, 0.0f}, {nextX, topY});
    styleBar(m_nextBar, {2.5f, 11.0f}, {nextX + 5.0f, topY});
}

// =============================================================================
// Application Loop
// =============================================================================

/**
 *  Core application execution loop. Runs delta clock and updates subsystems.
 * Paces itself: full frame rate while something is animating, a low tick rate
 * with no redraws while idle (redrawing layered windows is the main CPU cost).
 */
void DesktopCompanion::run() {
    sf::Clock deltaClock;
    sf::Clock frameClock;
    while (m_window.isOpen()) {
        float dt = deltaClock.restart().asSeconds();
        processEvents();
        if (!m_window.isOpen()) break;
        checkSettingsFile(dt);
        updateAnimation(dt);

        // A hidden Totoro needs no frames; particles still advance at the idle rate
        const bool animating = m_settings.showTotoro && isMainWindowAnimating();
        render(animating || m_wasAnimating || m_mainDirty);
        m_wasAnimating = animating;

        const float tickRate = static_cast<float>(animating ? Config::TARGET_FPS : Config::IDLE_TICK_HZ);
        const sf::Time remaining = sf::seconds(1.0f / tickRate) - frameClock.getElapsedTime();
        if (remaining > sf::Time::Zero) sf::sleep(remaining);
        frameClock.restart();
    }
}

/**
 *  True while anything in the main window moves from frame to frame.
 */
bool DesktopCompanion::isMainWindowAnimating() const {
    return m_musicActive || m_isRaining || m_squishTimer > 0.0f ||
           (m_trackText && m_sourcePlaying) ||
           !m_flowers.empty() || !m_sootSprites.empty() ||
           !m_raindrops.empty() || !m_splashes.empty();
}

// =============================================================================
// Text & UI Updating Logic
// =============================================================================

/**
 *  Rebuilds the scrolling marquee text string combining track name and weather details.
 */
void DesktopCompanion::updateMarqueeText() {
    if (!m_hasFont) return;

    const int temp = static_cast<int>(std::round(m_currentTemp));
    const std::string& city = m_settings.displayCity.empty() ? m_settings.city : m_settings.displayCity;

    std::string rawText = currentTrackLabel() + "   |   " + city + "  :  " + std::to_string(temp) +
                          "\xC2\xB0" + (m_settings.metric ? "C" : "F") + "  (" + m_weatherCondition + ")";

    m_trackText.emplace(m_font, sf::String::fromUtf8(rawText.begin(), rawText.end()), 18);
    m_trackText->setFillColor(sf::Color::White);
    m_trackText->setOutlineColor(sf::Color::Black);
    styleTextForScale(*m_trackText, 18, 1.0f, m_mainScale);
}

/**
 *  Advances the Pomodoro countdown while a Focus/Break session is running.
 * @param dt Delta time in seconds since the last frame.
 */
void DesktopCompanion::updatePomodoro(float dt) {
    if (m_pomodoroMode == PomodoroMode::Clock || !m_pomodoroRunning) return;

    m_pomodoroTimeRemaining -= dt;
    if (m_pomodoroTimeRemaining <= 0.0f) {
        m_pomodoroTimeRemaining = 0.0f;
        m_pomodoroRunning = false;
    }
}

/**
 *  Updates the Catbus destination sign string based on Pomodoro mode or clock time.
 * Text layout is only recomputed when the displayed string actually changes.
 */
void DesktopCompanion::updateCatbusSignText() {
    if (!m_catbusClockText || !m_clockWindow.isOpen()) return;

    std::string displayText;

    if (m_pomodoroMode == PomodoroMode::Clock) {
        displayText = getCurrentTimeString();
    } else {
        int totalSec = static_cast<int>(std::ceil(m_pomodoroTimeRemaining));
        int mins = totalSec / 60;
        int secs = totalSec % 60;

        std::ostringstream ss;
        ss << ((m_pomodoroMode == PomodoroMode::Focus) ? "FOCUS " : "REST ")
           << std::setw(2) << std::setfill('0') << mins << ":"
           << std::setw(2) << std::setfill('0') << secs;
        displayText = ss.str();
    }

    if (displayText == m_catbusSignString) return;
    m_catbusSignString = displayText;
    m_clockDirty = true;

    m_catbusClockText->setString(sf::String::fromUtf8(displayText.begin(), displayText.end()));

    // Center text origin within the Catbus sign destination box
    sf::FloatRect textBounds = m_catbusClockText->getLocalBounds();
    m_catbusClockText->setOrigin({textBounds.size.x / 2.0f, textBounds.size.y / 2.0f});

    const float winWidth  = m_clockLogicalSize.x;
    const float winHeight = m_clockLogicalSize.y;
    m_catbusClockText->setPosition({winWidth / 2.0f, winHeight * 0.28f});
}

// =============================================================================
// Helper Graphics & Effects
// =============================================================================

/**
 *  Draws a filled circle using the shared reusable brush shape.
 */
void DesktopCompanion::drawCircle(sf::Vector2f center, float radius, sf::Color color) {
    m_circleBrush.setRadius(radius);
    m_circleBrush.setOrigin({radius, radius});
    m_circleBrush.setPosition(center);
    m_circleBrush.setFillColor(color);
    m_window.draw(m_circleBrush);
}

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
        float angle = (i * 2.0f * PI / PETAL_COUNT) + (flower.rotation * PI / 180.0f);
        sf::Vector2f petalPos = flower.position + sf::Vector2f(std::cos(angle), std::sin(angle)) * petalDistance;
        drawCircle(petalPos, petalRadius, petalCol);
    }

    // Draw central flower core
    drawCircle(flower.position, centerRadius, centerCol);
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
        splash.position = hitPos;
        splash.velocity = { vxDist(m_rng), vyDist(m_rng) };
        splash.size     = sizeDist(m_rng);
        splash.lifetime = 0.18f;
        m_splashes.push_back(splash);
    }
}

// =============================================================================
// Asynchronous Weather Fetching
// =============================================================================

/**
 *  Launches dedicated background thread for OpenWeatherMap HTTP API updates via WinINet.
 * The worker never touches UI state; it posts a WeatherReport that the main
 * thread picks up in applyPendingWeather().
 */
void DesktopCompanion::startWeatherWorker() {
    std::string apiKey = m_settings.weatherApiKey;
    if (apiKey.empty()) apiKey = loadWeatherApiKey(Config::WEATHER_API_KEY_FILE);
    if (apiKey.empty() || m_settings.city.empty()) {
        std::cout << "[Info] No OpenWeatherMap API key or city set (settings.ini, " << Config::WEATHER_API_KEY_FILE
                  << ", or OPENWEATHER_API_KEY); live weather disabled." << std::endl;
        return;
    }

    const std::string path = "/data/2.5/weather?q=" + urlEncode(m_settings.city) + "&appid=" + urlEncode(apiKey) +
                             "&units=" + (m_settings.metric ? "metric" : "imperial");
    const auto interval = std::chrono::minutes(m_settings.weatherUpdateMinutes);

    m_weatherThread = std::thread([this, path, interval]() {
        std::unique_lock<std::mutex> lock(m_weatherMutex);
        while (!m_stopWeatherThread) {
            lock.unlock();
            std::string json = fetchURL("api.openweathermap.org", path);
            lock.lock();

            // Only publish real readings; keep previous values on network/API errors
            if (json.find("\"temp\":") != std::string::npos) {
                m_pendingWeather = WeatherReport{ parseIsRaining(json),
                                                  parseTemperature(json),
                                                  parseWeatherCondition(json) };
            }

            // Sleep until the next poll, waking immediately on shutdown
            m_weatherCv.wait_for(lock, interval, [this] { return m_stopWeatherThread; });
        }
    });
}

/**
 *  Wakes and joins the weather worker (if running) and drops any unapplied
 * report, so it can be restarted with new settings.
 */
void DesktopCompanion::stopWeatherWorker() {
    {
        std::lock_guard<std::mutex> lock(m_weatherMutex);
        m_stopWeatherThread = true;
    }
    m_weatherCv.notify_all();
    if (m_weatherThread.joinable()) {
        m_weatherThread.join();
    }

    std::lock_guard<std::mutex> lock(m_weatherMutex);
    m_stopWeatherThread = false;
    m_pendingWeather.reset();
}

/**
 *  Applies the latest weather report posted by the worker thread (main thread only).
 */
void DesktopCompanion::applyPendingWeather() {
    std::optional<WeatherReport> report;
    {
        std::lock_guard<std::mutex> lock(m_weatherMutex);
        report.swap(m_pendingWeather);
    }
    if (!report) return;

    m_isRaining        = report->isRaining;
    m_currentTemp      = report->temp;
    m_weatherCondition = std::move(report->condition);
    updateMarqueeText();
}

// =============================================================================
// Playlist & Audio Processing
// =============================================================================

/**
 *  Scans the configured music folder (then `assets/`, then a single fallback file)
 * for audio files. Paths stay as fs::path so non-ASCII file names work.
 */
void DesktopCompanion::scanPlaylist() {
    m_playlist.clear();

    auto collectFrom = [this](const fs::path& dir) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) return;

        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.is_regular_file(ec) && isAudioExtension(entry.path())) {
                m_playlist.push_back(entry.path());
            }
        }
        std::sort(m_playlist.begin(), m_playlist.end());
    };

    collectFrom(fs::u8path(m_settings.musicFolder));
    if (m_playlist.empty()) collectFrom("assets/");

    if (m_playlist.empty() && fs::exists(Config::SINGLE_AUDIO_FALLBACK)) {
        m_playlist.push_back(Config::SINGLE_AUDIO_FALLBACK);
    }
}

/**
 *  Loads a music track by playlist index and attaches the beat-analysis tap.
 * @param index Playlist index.
 * @param startPlaying Immediate playback flag.
 * @return True if loaded successfully, false otherwise.
 */
bool DesktopCompanion::loadTrack(size_t index, bool startPlaying) {
    if (m_playlist.empty() || index >= m_playlist.size()) return false;

    m_music.stop();

    const fs::path& path = m_playlist[index];
    if (!m_music.openFromFile(path)) {
        std::cerr << "[Error] Failed to open track: " << path.u8string() << std::endl;
        return false;
    }

    // Measure RMS on the audio thread as samples stream through, instead of
    // decoding the whole file into a second buffer (hundreds of MB for long mixes)
    m_audioRms.store(0.0f, std::memory_order_relaxed);
    m_music.setEffectProcessor([this](const float* inputFrames, unsigned int& inputFrameCount,
                                      float* outputFrames, unsigned int& outputFrameCount,
                                      unsigned int frameChannelCount) {
        const unsigned int sampleCount = outputFrameCount * frameChannelCount;
        double sumSquare = 0.0;
        for (unsigned int i = 0; i < sampleCount; ++i) {
            const float sample = inputFrames ? inputFrames[i] : 0.0f; // Silence if no input
            outputFrames[i] = sample;                                // Pass-through
            sumSquare += static_cast<double>(sample) * sample;
        }
        inputFrameCount = outputFrameCount;

        if (sampleCount > 0) {
            m_audioRms.store(static_cast<float>(std::sqrt(sumSquare / sampleCount)), std::memory_order_relaxed);
        }
    });

    m_music.setLooping(false);

    m_hasAudio = true;
    m_currentTrackIndex = index;

    m_localTrackName = path.stem().u8string();
    updateMarqueeText();
    m_textXPos = m_mainLogicalSize.x;

    if (startPlaying) {
        m_music.play();
    }
    m_wasPlaying = startPlaying;

    return true;
}

/**
 *  Returns a uniformly random playlist index (playlist must be non-empty).
 */
size_t DesktopCompanion::randomTrackIndex() {
    std::uniform_int_distribution<size_t> dist(0, m_playlist.size() - 1);
    return dist(m_rng);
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

    std::uniform_int_distribution<size_t> colorDist(0, std::size(PETAL_PALETTE) - 1);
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
        loadTrack(randomTrackIndex(), true);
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
        do {
            nextIndex = randomTrackIndex();
        } while (nextIndex == m_currentTrackIndex);
    }

    loadTrack(nextIndex, shouldPlay || !m_hasAudio);
}

// =============================================================================
// Media Control Routing (System Apps vs Local Player)
// =============================================================================

/**
 *  Play/Pause for the active music source.
 */
void DesktopCompanion::mediaPlayPause() {
    if (m_settings.musicSource == MusicSource::System) {
        sendMediaKey(MediaKey::PlayPause);
    } else {
        toggleMusic();
    }
}

/**
 *  Next track for the active music source.
 */
void DesktopCompanion::mediaNext() {
    if (m_settings.musicSource == MusicSource::System) {
        sendMediaKey(MediaKey::Next);
    } else {
        nextTrack();
    }
}

/**
 *  Previous track for the active music source.
 */
void DesktopCompanion::mediaPrevious() {
    if (m_settings.musicSource == MusicSource::System) {
        sendMediaKey(MediaKey::Previous);
    } else {
        previousTrack();
    }
}

/**
 *  Switches controls between other apps (System) and the built-in playlist (Local).
 * Leaving Local pauses its playback so the two never play over each other.
 */
void DesktopCompanion::toggleMusicSource() {
    setMusicSource(m_settings.musicSource == MusicSource::Local ? MusicSource::System : MusicSource::Local);
}

/**
 *  Selects the music source, remembering it in settings.ini unless persist is false.
 */
void DesktopCompanion::setMusicSource(MusicSource source, bool persist) {
    if (source == m_settings.musicSource) return;
    m_settings.musicSource = source;

    if (source == MusicSource::System && m_isPlaying) {
        m_music.pause();
        m_wasPlaying = false;
    }

    std::cout << "[Info] Music source: "
              << (source == MusicSource::System ? "System (Spotify/YouTube/any app)" : "Local playlist")
              << std::endl;
    updateMarqueeText();
    syncTrayMenu();
    if (persist) saveSettings();
}

/**
 *  Marquee label for the active source's current track.
 */
std::string DesktopCompanion::currentTrackLabel() const {
    if (m_settings.musicSource == MusicSource::Local) return m_localTrackName;
    return m_nowPlayingTitle.empty() ? std::string("Now Playing") : m_nowPlayingTitle;
}

/**
 *  Tracks whether any app is producing sound and polls the now-playing title.
 * Requires ~0.4 s of sustained sound so notification blips don't count as music,
 * and ~1.5 s of silence before treating playback as stopped.
 * @param dt Delta time in seconds since last frame.
 */
void DesktopCompanion::updateSystemAudio(float dt) {
    if (m_systemAudio.rms() > m_settings.audioThreshold) {
        m_systemSoundTime  += dt;
        m_systemSilenceTime = 0.0f;
    } else {
        m_systemSilenceTime += dt;
        if (m_systemSilenceTime > 1.5f) m_systemSoundTime = 0.0f;
    }
    m_systemAudioActive = m_systemSoundTime > 0.4f;

    if (m_settings.musicSource != MusicSource::System) return;

    m_nowPlayingTimer -= dt;
    if (m_nowPlayingTimer <= 0.0f) {
        m_nowPlayingTimer = Config::NOW_PLAYING_POLL_SEC;
        std::string title = getNowPlayingTitle();
        if (title != m_nowPlayingTitle) {
            m_nowPlayingTitle = std::move(title);
            updateMarqueeText();
        }
    }
}

// =============================================================================
// State & Physics Animation Update Engine
// =============================================================================

/**
 *  Comprehensive animation and physics update pipeline executed every frame.
 * @param dt Delta time in seconds since last frame.
 */
void DesktopCompanion::updateAnimation(float dt) {
    applyPendingWeather();
    updatePomodoro(dt);
    updateCatbusSignText();

    // Swap sprite texture if rain state changes dynamically
    if (m_isRaining != m_showingRainState) {
        m_showingRainState = m_isRaining;

        if (m_sprite) {
            const bool useRain = m_showingRainState && m_hasRainTexture;
            m_sprite->setTexture(useRain ? m_rainTexture : m_idleTexture);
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

    // Query the audio device once per frame; reused by update and render
    m_isPlaying = m_hasAudio && m_music.getStatus() == sf::Music::Status::Playing;

    updateSystemAudio(dt);
    m_sourcePlaying = (m_settings.musicSource == MusicSource::Local) ? m_isPlaying : m_systemAudioActive;
    m_musicActive   = m_isPlaying || m_systemAudioActive;

    const float windowWidth  = m_mainLogicalSize.x;
    const float windowHeight = m_mainLogicalSize.y;
    const float centerX      = windowWidth / 2.0f;

    // -------------------------------------------------------------------------
    // Raindrop Physics & Collision Detection
    // -------------------------------------------------------------------------
    if (m_isRaining) {
        std::uniform_real_distribution<float> posXDist(-20.0f, windowWidth + 40.0f);
        std::uniform_real_distribution<float> lenDist(10.0f, 18.0f);
        std::uniform_real_distribution<float> speedDist(380.0f, 550.0f);

        for (int i = 0; i < 2; ++i) {
            RainDrop drop;
            drop.position = { posXDist(m_rng), -20.0f };
            drop.length   = lenDist(m_rng);
            drop.speed    = speedDist(m_rng);
            m_raindrops.push_back(drop);
        }
    }

    eraseIf(m_raindrops, [&](RainDrop& drop) {
        drop.position.y += drop.speed * dt;
        drop.position.x -= drop.speed * 0.12f * dt; // Slight wind slant

        // Collision checking against leaf umbrella curve (Rain mode)
        if (m_showingRainState) {
            constexpr float leafWidthRadius = 58.0f;
            float distFromCenter = drop.position.x - (centerX + 5.0f);

            if (std::abs(distFromCenter) <= leafWidthRadius) {
                float normalized   = distFromCenter / leafWidthRadius;
                float leafSurfaceY = Config::TOP_PADDING + 22.0f + normalized * normalized * 14.0f;

                if (drop.position.y >= leafSurfaceY) {
                    spawnRainSplash(drop.position, distFromCenter * 0.8f);
                    return true;
                }
            }
        }
        // Collision checking against head curve (Idle mode)
        else {
            constexpr float headWidthRadius = 38.0f;
            float distFromCenter = drop.position.x - centerX;

            if (std::abs(distFromCenter) <= headWidthRadius &&
                drop.position.y >= Config::TOP_PADDING + 42.0f) {
                spawnRainSplash(drop.position, distFromCenter * 0.5f);
                return true;
            }
        }

        // Floor collision fallback
        if (drop.position.y >= windowHeight - 6.0f) {
            spawnRainSplash(drop.position, 0.0f);
            return true;
        }
        return false;
    });

    // Splash particle dynamics
    eraseIf(m_splashes, [dt](RainSplash& splash) {
        splash.position   += splash.velocity * dt;
        splash.velocity.y += 380.0f * dt; // Gravity
        splash.lifetime   -= dt;
        return splash.lifetime <= 0.0f;
    });

    // -------------------------------------------------------------------------
    // Audio RMS Beat Detection (Soot Sprite Spawning)
    // -------------------------------------------------------------------------
    if (m_musicActive) {
        // Loopback hears every app (including our own player); fall back to the
        // local player's tap if system capture is unavailable
        const float rms = m_systemAudio.isCapturing() ? m_systemAudio.rms()
                                                      : m_audioRms.load(std::memory_order_relaxed);
        m_audioEnergy = m_audioEnergy * 0.7f + rms * 0.3f; // Smooth energy transition

        m_beatCooldown -= dt;
        if (rms > 0.04f && rms > m_audioEnergy * 1.1f && m_beatCooldown <= 0.0f) {
            m_beatCooldown = 0.28f;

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
            std::uniform_int_distribution<size_t> colorDist(0, std::size(STAR_PALETTE) - 1);
            std::uniform_real_distribution<float> posXDist(15.0f, windowWidth - 15.0f);

            int toSpawn = countDist(m_rng);
            for (int i = 0; i < toSpawn; ++i) {
                SootSprite soot;
                soot.position    = { posXDist(m_rng), windowHeight - 10.0f };
                soot.velocity    = { vxDist(m_rng), vyDist(m_rng) };
                soot.size        = sizeDist(m_rng);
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
    eraseIf(m_sootSprites, [dt](SootSprite& soot) {
        soot.position    += soot.velocity * dt;
        soot.velocity.y  += 35.0f * dt; // Slow upward float
        soot.velocity.x  += std::sin(soot.wigglePhase * 4.0f) * 20.0f * dt;
        soot.wigglePhase += dt * 5.0f;
        soot.lifetime    -= dt;
        return soot.lifetime <= 0.0f;
    });

    // -------------------------------------------------------------------------
    // Marquee Scrolling & UI Hover Fading
    // -------------------------------------------------------------------------
    if (m_trackText && m_sourcePlaying) {
        m_textXPos -= Config::SCROLL_SPEED * dt;
        float textWidth = m_trackText->getGlobalBounds().size.x; // After the 1/scale text scale
        if (m_textXPos < -textWidth) {
            m_textXPos = windowWidth;
        }
        // Snap to whole physical pixels so glyphs stay crisp while scrolling
        m_trackText->setPosition({std::round(m_textXPos * m_mainScale) / m_mainScale, 14.0f});
    } else {
        m_textXPos = windowWidth;
    }

    if (m_hoverTimer > 0.0f) {
        m_hoverTimer -= dt;
        m_isHovered = true;
    } else {
        // Physical pixels on both sides of the comparison
        const sf::Vector2i mousePos = sf::Mouse::getPosition(m_window);
        const sf::Vector2u physical = m_window.getSize();
        if (mousePos.x < 0 || mousePos.y < 0 ||
            mousePos.x >= static_cast<int>(physical.x) ||
            mousePos.y >= static_cast<int>(physical.y)) {
            m_isHovered = false;
        }
    }

    // -------------------------------------------------------------------------
    // Sprite Squash/Stretch & Dynamic Music Bouncing
    // -------------------------------------------------------------------------
    if (m_sprite) {
        if (m_squishTimer > 0.0f) {
            m_squishTimer -= dt;
            float wave = std::sin((m_squishTimer / 0.25f) * PI);

            float squishY = Config::SCALE_FACTOR * (1.0f - 0.18f * wave);
            float squishX = Config::SCALE_FACTOR * (1.0f + 0.15f * wave);

            m_sprite->setScale({squishX, squishY});
        } else if (m_musicActive) {
            float bopScaleY = Config::SCALE_FACTOR * (1.0f - 0.12f * m_audioEnergy);
            float bopScaleX = Config::SCALE_FACTOR * (1.0f + 0.08f * m_audioEnergy);
            m_sprite->setScale({bopScaleX, bopScaleY});
        } else {
            m_sprite->setScale({Config::SCALE_FACTOR, Config::SCALE_FACTOR});
        }
    }

    // Flower particle lifecycle & blooming
    eraseIf(m_flowers, [dt](FlowerParticle& flower) {
        flower.lifetime -= dt;
        float progress = 1.0f - (flower.lifetime / flower.maxLifetime);

        flower.scale       = flower.maxScale * std::sin(progress * PI);
        flower.position.y -= 28.0f * dt;
        flower.rotation   += 35.0f * dt;

        if (progress > 0.4f) {
            flower.alpha = 255.0f * (1.0f - (progress - 0.4f) / 0.6f);
        }
        return flower.lifetime <= 0.0f;
    });

    // One-off UI changes that need a redraw even while nothing is animating
    if (m_isHovered != m_prevHovered || m_sourcePlaying != m_prevSourcePlaying) {
        m_mainDirty = true;
    }
    m_prevHovered       = m_isHovered;
    m_prevSourcePlaying = m_sourcePlaying;
}

// =============================================================================
// Sprite Rendering & Frame Calculations
// =============================================================================

/**
 *  Selects active sub-rect frame from sprite sheet grid.
 * @param frameIndex Sequential frame index.
 */
void DesktopCompanion::updateTextureFrame(int frameIndex) {
    if (!m_sprite) return;

    const int col = frameIndex % Config::GRID_COLS;
    const int row = frameIndex / Config::GRID_COLS;

    m_sprite->setTextureRect(sf::IntRect({col * m_frameWidth, row * m_frameHeight}, {m_frameWidth, m_frameHeight}));

    const float windowWidth  = m_mainLogicalSize.x;
    const float windowHeight = m_mainLogicalSize.y;

    float yOffset = (row == 1) ? Config::BOTTOM_ROW_Y_OFFSET : 0.0f;
    m_sprite->setPosition({windowWidth / 2.0f, windowHeight + yOffset});
    m_mainDirty = true;
}

/**
 *  Renders Soot Sprite fuzzy bodies, moving eyes, and transformation into Konpeitō stars.
 * @param soot Active SootSprite particle state reference.
 */
void DesktopCompanion::drawSootSprite(const SootSprite& soot) {
    float lifeProgress = 1.0f - (soot.lifetime / soot.maxLifetime);

    // Initial phase: render black fuzzy body with animated pupils
    if (lifeProgress < 0.4f) {
        const sf::Color bodyColor(20, 20, 20);

        drawCircle(soot.position, soot.size, bodyColor);

        // Render spikes around outer body edge
        constexpr int SPIKES = 8;
        for (int i = 0; i < SPIKES; ++i) {
            float angle = (i * 2.0f * PI / SPIKES) + soot.wigglePhase;
            sf::Vector2f spikePos = soot.position + sf::Vector2f(std::cos(angle), std::sin(angle)) * (soot.size * 0.75f);
            drawCircle(spikePos, soot.size * 0.4f, bodyColor);
        }

        // Render white eye background circles
        float eyeRadius   = soot.size * 0.35f;
        float pupilRadius = eyeRadius * 0.45f;
        sf::Vector2f leftEyePos  = soot.position + sf::Vector2f(-soot.size * 0.35f, -soot.size * 0.2f);
        sf::Vector2f rightEyePos = soot.position + sf::Vector2f(soot.size * 0.35f, -soot.size * 0.2f);

        drawCircle(leftEyePos, eyeRadius, sf::Color::White);
        drawCircle(rightEyePos, eyeRadius, sf::Color::White);

        // Offset pupils in velocity direction
        sf::Vector2f pupilDir;
        if (soot.velocity != sf::Vector2f()) {
            pupilDir = soot.velocity.normalized() * (eyeRadius * 0.3f);
        }

        drawCircle(leftEyePos + pupilDir, pupilRadius, sf::Color::Black);
        drawCircle(rightEyePos + pupilDir, pupilRadius, sf::Color::Black);
    }
    // Later phase: transform into a spinning Konpeitō candy star
    else {
        float starScaleProgress = (lifeProgress - 0.4f) / 0.6f;
        float starSize = soot.size * (1.2f * (1.0f - starScaleProgress));
        if (starSize <= 0.5f) return;

        float outerRadius = starSize * 1.15f;
        float innerRadius = starSize * 0.78f;

        const std::size_t pointCount = m_starShape.getPointCount();
        for (std::size_t i = 0; i < pointCount; ++i) {
            float angle = i * PI / 6.0f - PI / 2.0f;
            float r     = (i % 2 == 0) ? outerRadius : innerRadius;
            m_starShape.setPoint(i, {std::cos(angle) * r, std::sin(angle) * r});
        }

        sf::Color starCol = soot.starColor;
        starCol.a = 255;

        m_starShape.setPosition(soot.position);
        m_starShape.setFillColor(starCol);
        m_starShape.setRotation(sf::degrees(soot.wigglePhase * 40.0f));

        m_window.draw(m_starShape);
    }
}

// =============================================================================
// SFML 3 & Win32 Event Processing
// =============================================================================

/**
 *  Handles SFML 3 std::optional event loop and Win32 borderless drag messages.
 */
void DesktopCompanion::processEvents() {
    // -------------------------------------------------------------------------
    // Tray Menu & Global Hotkeys (queued by the tray thread)
    // -------------------------------------------------------------------------
    handleTrayCommands();
    if (!m_window.isOpen()) return;

    // -------------------------------------------------------------------------
    // Catbus Clock Window Event Loop
    // -------------------------------------------------------------------------
    if (m_clockWindow.isOpen()) {
        while (const auto event = m_clockWindow.pollEvent()) {
            // Alt+F4 on the Catbus hides it; the tray menu brings it back
            if (event->is<sf::Event::Closed>()) {
                setCatbusVisible(false);
                saveSettings();
                syncTrayMenu();
                break;
            }

            if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mousePressed->button == sf::Mouse::Button::Left) {
                    // Event positions are physical pixels; the scene is laid out in logical units
                    const sf::Vector2f clickPos = m_clockWindow.mapPixelToCoords(mousePressed->position);

                    const float winWidth  = m_clockLogicalSize.x;
                    const float winHeight = m_clockLogicalSize.y;

                    sf::FloatRect boardBounds({winWidth * 0.18f, winHeight * 0.10f},
                                              {winWidth * 0.64f, winHeight * 0.35f});

                    // Cycle Pomodoro state on sign board click
                    if (boardBounds.contains(clickPos)) {
                        cyclePomodoro();
                    }

                    dragWindow(m_clockWindow, m_settings.catbusPosition);
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // Main Totoro Companion Window Event Loop
    // -------------------------------------------------------------------------
    while (const auto event = m_window.pollEvent()) {
        if (event->is<sf::Event::Closed>()) {
            quit();
            return;
        }

        // SFML 3 modern typed key event checking using getIf<T>()
        if (const auto* keyPressed = event->getIf<sf::Event::KeyPressed>()) {
            switch (keyPressed->scancode) {
                case sf::Keyboard::Scan::Escape:
                    quit();
                    return;

                // Media keys while Totoro is focused
                case sf::Keyboard::Scan::Space:
                    mediaPlayPause();
                    break;
                case sf::Keyboard::Scan::Right:
                    mediaNext();
                    break;
                case sf::Keyboard::Scan::Left:
                    mediaPrevious();
                    break;
                case sf::Keyboard::Scan::M:
                    toggleMusicSource();
                    break;

                // Debug key 'R': toggle manual rain simulation
                case sf::Keyboard::Scan::R:
                    m_isRaining = !m_isRaining;
                    m_weatherCondition = m_isRaining ? "Rain" : "Sunny";
                    updateMarqueeText();
                    std::cout << "[Debug] Rain toggled: " << (m_isRaining ? "ON" : "OFF") << std::endl;
                    break;

                // Debug keys 'T' / 'Y': decrement / increment temperature readout
                case sf::Keyboard::Scan::T:
                case sf::Keyboard::Scan::Y:
                    m_currentTemp += (keyPressed->scancode == sf::Keyboard::Scan::Y) ? 10.0f : -10.0f;
                    updateMarqueeText();
                    std::cout << "[Debug] Temp set to: " << m_currentTemp << (m_settings.metric ? "C" : "F") << std::endl;
                    break;

                default:
                    break;
            }
        }

        // Mouse hover tracking
        if (event->is<sf::Event::MouseEntered>()) {
            m_isHovered  = true;
            m_hoverTimer = 0.5f;
        }
        if (event->is<sf::Event::MouseLeft>()) {
            m_hoverTimer = 0.2f;
        }

        // Mouse click routing (UI buttons vs pet interaction vs Win32 drag)
        if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
            if (mousePressed->button == sf::Mouse::Button::Left) {
                // Event positions are physical pixels; buttons are laid out in logical units
                const sf::Vector2f clickPos = m_window.mapPixelToCoords(mousePressed->position);

                m_hoverTimer = 0.5f;

                if (m_playBg.getGlobalBounds().contains(clickPos)) {
                    mediaPlayPause();
                }
                else if (m_prevBg.getGlobalBounds().contains(clickPos)) {
                    mediaPrevious();
                }
                else if (m_nextBg.getGlobalBounds().contains(clickPos)) {
                    mediaNext();
                }
                else if (m_trackText && m_sourcePlaying &&
                         m_trackText->getGlobalBounds().contains(clickPos)) {
                    // Ignore clicks directly on scrolling text body
                }
                else {
                    triggerPetEffect(clickPos);
                    dragWindow(m_window, m_settings.totoroPosition);
                }
            }
        }
    }
}

// =============================================================================
// Rendering Pipeline
// =============================================================================

/**
 *  Renders the windows whose contents changed. Layered windows keep their last
 * frame on screen, so skipping a redraw is invisible to the user.
 * @param redrawMain Whether the Totoro window needs a new frame.
 */
void DesktopCompanion::render(bool redrawMain) {
    if (!m_window.isOpen()) return;

    // -------------------------------------------------------------------------
    // 1. Render Catbus Window (only when the sign text changes)
    // -------------------------------------------------------------------------
    if (m_clockWindow.isOpen() && m_settings.showCatbus && m_clockDirty) {
        m_clockDirty = false;
        m_clockWindow.clear(Config::CHROMA_KEY);
        if (m_catbusSprite) {
            m_clockWindow.draw(*m_catbusSprite);
        }
        if (m_catbusClockText) {
            m_clockWindow.draw(*m_catbusClockText);
        }
        m_clockWindow.display();
    }

    // -------------------------------------------------------------------------
    // 2. Render Primary Totoro Companion Window
    // -------------------------------------------------------------------------
    if (!redrawMain || !m_settings.showTotoro) return;
    m_mainDirty = false;
    m_window.clear(Config::CHROMA_KEY);

    // Draw active Totoro sprite
    if (m_sprite) {
        m_window.draw(*m_sprite);
    }

    // Draw all raindrops in a single batched draw call (1.5px streaks tilted 7°)
    if (!m_raindrops.empty()) {
        const sf::Color rainColor(180, 210, 255);
        const float cosA = std::cos(7.0f * PI / 180.0f);
        const float sinA = std::sin(7.0f * PI / 180.0f);
        constexpr float thickness = 1.5f;

        m_rainVertices.resize(m_raindrops.size() * 6);
        std::size_t v = 0;
        for (const auto& drop : m_raindrops) {
            const sf::Vector2f p = drop.position;
            const sf::Vector2f across{thickness * cosA, thickness * sinA};
            const sf::Vector2f down{-drop.length * sinA, drop.length * cosA};

            const sf::Vector2f corners[6] = { p, p + across, p + across + down,
                                              p, p + across + down, p + down };
            for (const auto& corner : corners) {
                m_rainVertices[v].position = corner;
                m_rainVertices[v].color    = rainColor;
                ++v;
            }
        }
        m_window.draw(m_rainVertices);
    }

    // Draw rain splash droplets
    for (const auto& splash : m_splashes) {
        drawCircle(splash.position, splash.size, sf::Color(220, 240, 255));
    }

    // Draw audio-reactive Soot Sprites / Konpeitō stars
    for (const auto& soot : m_sootSprites) {
        drawSootSprite(soot);
    }

    // Draw marquee music/weather ticker text
    if (m_trackText && m_sourcePlaying) {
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
        if (m_sourcePlaying) {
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
