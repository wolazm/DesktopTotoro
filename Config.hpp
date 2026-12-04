#pragma once
#include <SFML/Graphics.hpp>
#include <string>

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
    const sf::Color CHROMA_KEY                = sf::Color(255, 0, 255); // Magenta transparency key

    // Weather API Settings
    // The API key is read at runtime from this file (gitignored) or the
    // OPENWEATHER_API_KEY environment variable, so it never lands in git.
    const std::string WEATHER_API_KEY_FILE    = "weather_api_key.txt";
    const std::string CITY_NAME               = "Austin,US";
    const std::string DISPLAY_CITY_NAME       = "Austin, TX";
    constexpr int WEATHER_UPDATE_INTERVAL_SEC = 900; // Poll weather every 15 minutes

    constexpr int GRID_COLS                   = 4;
    constexpr int GRID_ROWS                   = 2;
    constexpr float FRAME_TIME_SEC            = 5.0f;
    constexpr float SCALE_FACTOR              = 0.5f;
    constexpr float TOP_PADDING               = 45.0f;
    constexpr unsigned int TARGET_FPS         = 60; // While anything is animating
    constexpr unsigned int IDLE_TICK_HZ       = 30; // Input/audio polling rate while idle (no redraws)
    constexpr float SCROLL_SPEED              = 45.0f;
    constexpr float BOTTOM_ROW_Y_OFFSET       = 16.0f;
    constexpr float CATBUS_STANDALONE_WIDTH   = 260.0f;

    // Global Media Hotkeys (Ctrl+Alt+<key>, work even when Totoro isn't focused).
    // Use uppercase letters or digits; they double as Win32 virtual-key codes.
    constexpr unsigned int HOTKEY_PLAY_PAUSE  = 'P';
    constexpr unsigned int HOTKEY_NEXT        = 'N';
    constexpr unsigned int HOTKEY_PREVIOUS    = 'B';
    constexpr unsigned int HOTKEY_TOGGLE_SOURCE = 'M'; // Switch System <-> Local music

    // System audio reacts to any app; anything quieter than this RMS counts as silence
    constexpr float SYSTEM_AUDIO_THRESHOLD    = 0.01f;
    constexpr float NOW_PLAYING_POLL_SEC      = 1.0f;

    // Pomodoro Durations
    constexpr float FOCUS_DURATION_SEC        = 25.0f * 60.0f;
    constexpr float BREAK_DURATION_SEC        = 5.0f * 60.0f;
}

// Where music controls are routed
enum class MusicSource {
    System, // Media keys to whatever app is playing (Spotify, YouTube...)
    Local   // Built-in player for files in assets/music/
};

// State enum for the Catbus Pomodoro Clock
enum class PomodoroMode {
    Clock,
    Focus,
    Break
};
