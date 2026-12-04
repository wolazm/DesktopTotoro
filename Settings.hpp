#pragma once
#include <SFML/System/Vector2.hpp>
#include <filesystem>
#include <optional>
#include <string>

#include "Config.hpp"

// ============================================================================
// User Settings (persisted as an editable INI file in %APPDATA%\DesktopTotoro)
// ============================================================================
struct Settings {
    // Weather
    std::string city                 = "Austin,US";  // OpenWeatherMap "City,CountryCode"
    std::string displayCity          = "Austin, TX"; // Marquee label; empty = use city
    std::string weatherApiKey;                       // Empty = weather_api_key.txt / OPENWEATHER_API_KEY
    bool        metric               = false;        // Celsius instead of Fahrenheit
    int         weatherUpdateMinutes = 15;

    // Music
    MusicSource musicSource    = MusicSource::System;
    std::string musicFolder    = "assets/music";     // UTF-8; relative to the app folder
    float       audioThreshold = 0.01f;              // System audio RMS counted as sound

    // Global hotkeys: Ctrl+Alt+<key>, uppercase letter or digit; 0 = disabled
    unsigned int hotkeyPlayPause    = 'P';
    unsigned int hotkeyNext         = 'N';
    unsigned int hotkeyPrevious     = 'B';
    unsigned int hotkeyToggleSource = 'M';

    // Pomodoro
    int focusMinutes = 25;
    int breakMinutes = 5;

    // Windows
    bool showTotoro = true;
    bool showCatbus = true;
    std::optional<sf::Vector2i> totoroPosition;      // Unset = default corner
    std::optional<sf::Vector2i> catbusPosition;

    // %APPDATA%\DesktopTotoro\settings.ini (created on first run)
    static std::filesystem::path defaultPath();

    // Reads the file; missing or invalid entries keep their defaults
    static Settings load(const std::filesystem::path& path);
    bool save(const std::filesystem::path& path) const;
};
