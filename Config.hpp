#pragma once
#include <SFML/Graphics.hpp>
#include <string>

// ============================================================================
// Application Constants (fixed at build time)
// User-adjustable options live in Settings (settings.ini), not here.
// ============================================================================
namespace Config {
    const std::string SPRITE_SHEET_PATH       = "assets/animations/totoro_idle.png";
    const std::string RAIN_SPRITE_SHEET_PATH  = "assets/animations/totoro_rain.png";
    const std::string CATBUS_SPRITE_PATH      = "assets/animations/catbus_clock.png";

    const std::string SINGLE_AUDIO_FALLBACK   = "assets/studio_ghibli.mp3";
    const std::string FONT_PATH               = "assets/fonts/Comfortaa.ttf";
    const sf::Color CHROMA_KEY                = sf::Color(255, 0, 255); // Magenta transparency key

    // Fallback OpenWeatherMap key sources when settings.ini has no api_key:
    // this file (gitignored, next to the exe) or the OPENWEATHER_API_KEY env var
    const std::string WEATHER_API_KEY_FILE    = "weather_api_key.txt";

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

    constexpr float NOW_PLAYING_POLL_SEC      = 1.0f;
    constexpr float SETTINGS_POLL_SEC         = 1.0f; // How often settings.ini is checked for edits
}

// Where music controls are routed
enum class MusicSource {
    System, // Media keys to whatever app is playing (Spotify, YouTube...)
    Local   // Built-in player for files in the music folder
};

// State enum for the Catbus Pomodoro Clock
enum class PomodoroMode {
    Clock,
    Focus,
    Break
};
