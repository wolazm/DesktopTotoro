#pragma once
#include <SFML/Graphics.hpp>
#include <SFML/Audio.hpp>
#include <vector>
#include <string>
#include <optional>
#include <random>
#include <thread>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <filesystem>

#include "Config.hpp"
#include "Particles.hpp"
#include "AudioMonitor.hpp"
#include "Settings.hpp"
#include "Tray.hpp"

// Weather snapshot produced by the background worker and consumed on the main thread
struct WeatherReport {
    bool        isRaining = false;
    float       temp      = 82.0f; // In the units requested from the API
    std::string condition = "Sunny";
};

// ============================================================================
// Desktop Companion Class
// ============================================================================
class DesktopCompanion {
public:
    DesktopCompanion() = default;
    ~DesktopCompanion();

    bool initialize();
    void run();

private:
    // Initialization Helpers
    void setupMediaControls(float windowWidth);

    // Rendering & Physics Updates
    void updateAnimation(float dt);
    void updateTextureFrame(int frameIndex);
    void updateMarqueeText();
    void updatePomodoro(float dt);
    void updateCatbusSignText();
    void applyPendingWeather();

    // Particle Systems
    void drawFlower(const FlowerParticle& flower);
    void drawSootSprite(const SootSprite& soot);
    void drawCircle(sf::Vector2f center, float radius, sf::Color color);
    void spawnRainSplash(sf::Vector2f hitPos, float bounceDirX = 0.0f);
    void triggerPetEffect(sf::Vector2f clickPos);

    // Audio & Playlist Management
    void scanPlaylist();
    bool loadTrack(size_t index, bool startPlaying);
    size_t randomTrackIndex();
    void toggleMusic();
    void previousTrack();
    void nextTrack();

    // Media Controls (route to System media keys or the Local player)
    void mediaPlayPause();
    void mediaNext();
    void mediaPrevious();
    void toggleMusicSource();
    void setMusicSource(MusicSource source, bool persist = true);
    void updateSystemAudio(float dt);
    std::string currentTrackLabel() const;

    // Settings, Tray & Window Management
    void saveSettings();
    void checkSettingsFile(float dt);
    void applySettings(const Settings& previous);
    void handleTrayCommands();
    void syncTrayMenu();
    void setTotoroVisible(bool visible);
    void setCatbusVisible(bool visible);
    void placeWindows();
    void dragWindow(sf::RenderWindow& window, std::optional<sf::Vector2i>& saved);

    // High DPI: windows draw in logical units through a view; the OS window is
    // logical size x monitor scale, so art and text render at full resolution
    void updateDpiScales();
    bool fitWindowToDpi(sf::RenderWindow& window, sf::Vector2f logicalSize, float& scale);
    void styleTextForScale(sf::Text& text, unsigned int baseSize, float outline, float scale);
    void refreshCatbusTextStyle();
    void cyclePomodoro();
    void quit();

    // Event & Background Threads
    void processEvents();
    void startWeatherWorker();
    void stopWeatherWorker();
    bool isMainWindowAnimating() const;
    void render(bool redrawMain);

    // SFML Windows
    sf::RenderWindow           m_window;      // Main Totoro Companion Window
    sf::RenderWindow           m_clockWindow; // Standalone Draggable Catbus Window

    // Display scaling per window (1.0 = 100%) and the size each scene is laid out in
    sf::Vector2f               m_mainLogicalSize;
    sf::Vector2f               m_clockLogicalSize;
    float                      m_mainScale  = 1.0f;
    float                      m_clockScale = 1.0f;

    // Textures & Sprites
    sf::Texture                m_idleTexture;
    sf::Texture                m_rainTexture;
    bool                       m_hasRainTexture   = false;
    bool                       m_showingRainState = false;
    std::optional<sf::Sprite>  m_sprite;

    sf::Texture                m_catbusTexture;
    std::optional<sf::Sprite>  m_catbusSprite;
    std::optional<sf::Text>    m_catbusClockText;
    std::string                m_catbusSignString; // Cached to skip redundant text re-layout

    // User Settings (settings.ini, reloaded automatically when edited)
    Settings                   m_settings;
    std::filesystem::path      m_settingsPath;
    std::filesystem::file_time_type m_settingsWriteTime{};
    float                      m_settingsCheckTimer = 0.0f;

    // Pomodoro Timer State
    PomodoroMode               m_pomodoroMode = PomodoroMode::Clock;
    float                      m_pomodoroTimeRemaining = 0.0f;
    bool                       m_pomodoroRunning = false;

    // Font & UI Text
    sf::Font                   m_font;
    std::optional<sf::Text>    m_trackText;
    bool                       m_hasFont  = false;
    float                      m_textXPos = 0.0f;
    std::string                m_localTrackName;  // Current file in the Local playlist

    // Audio Player State
    std::vector<std::filesystem::path> m_playlist;
    std::vector<size_t>        m_history;
    size_t                     m_currentTrackIndex = 0;
    std::mt19937               m_rng{std::random_device{}()};

    // Written by the audio thread's effect processor, read each frame for beat detection.
    // Declared before m_music so it outlives the audio stream during destruction.
    std::atomic<float>         m_audioRms{0.0f};
    float                      m_audioEnergy    = 0.0f;
    float                      m_beatCooldown   = 0.0f;

    // System Audio (any app) & Music Source Routing
    SystemAudioMonitor         m_systemAudio;
    bool                       m_systemAudioActive = false; // Sustained sound from any app
    float                      m_systemSoundTime   = 0.0f;
    float                      m_systemSilenceTime = 0.0f;
    float                      m_nowPlayingTimer   = 0.0f;
    std::string                m_nowPlayingTitle;           // From Spotify / YouTube window titles
    bool                       m_sourcePlaying     = false; // Active source is playing (marquee + pause icon)
    bool                       m_musicActive       = false; // Any music audible (drives visual effects)

    // Weather State (main thread only)
    bool                       m_isRaining = false;
    float                      m_currentTemp = 82.0f;
    std::string                m_weatherCondition = "Sunny";

    // Weather Worker Thread Handoff
    std::thread                    m_weatherThread;
    std::mutex                     m_weatherMutex;
    std::condition_variable        m_weatherCv;
    std::optional<WeatherReport>   m_pendingWeather;   // Guarded by m_weatherMutex
    bool                           m_stopWeatherThread = false; // Guarded by m_weatherMutex

    // Tray icon + global hotkeys (own thread; queues commands for the main loop)
    TrayController                 m_tray;

    sf::Clock                  m_animClock;
    sf::Music                  m_music;
    bool                       m_hasAudio    = false;
    bool                       m_wasPlaying  = false;
    bool                       m_isPlaying   = false; // Cached music status, refreshed once per frame
    float                      m_squishTimer = 0.0f;
    float                      m_hoverTimer  = 0.0f;

    // Active Particle Collections
    std::vector<FlowerParticle> m_flowers;
    std::vector<SootSprite>     m_sootSprites;
    std::vector<RainDrop>       m_raindrops;
    std::vector<RainSplash>     m_splashes;

    // Reusable Draw Resources (avoid per-particle shape allocations)
    sf::CircleShape            m_circleBrush;
    sf::ConvexShape            m_starShape;
    sf::VertexArray            m_rainVertices{sf::PrimitiveType::Triangles};

    // UI Shapes (Media Control Buttons)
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

    // Redraw Tracking (skip GPU work for frames where nothing visible changed)
    bool                       m_mainDirty        = true;  // One-off change needs a redraw
    bool                       m_clockDirty       = true;  // Catbus sign text changed
    bool                       m_wasAnimating     = false; // Draw one settle frame after animation stops
    bool                       m_prevHovered      = false;
    bool                       m_prevSourcePlaying = false;

    // Sprite Sheet Metadata
    int m_frameWidth   = 0;
    int m_frameHeight  = 0;
    int m_currentFrame = 0;
    int m_totalFrames  = 0;
};
