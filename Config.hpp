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
    const std::string WEATHER_API_KEY         = "7fc1f3c9571c820952576d67d7700d37"; 
    const std::string CITY_NAME               = "Austin,US";      
    const std::string DISPLAY_CITY_NAME       = "Austin, TX";    
    constexpr int WEATHER_UPDATE_INTERVAL_SEC = 900; // Poll weather every 15 minutes
    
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

// State enum for the Catbus Pomodoro Clock
enum class PomodoroMode {
    Clock,
    Focus,
    Break
};