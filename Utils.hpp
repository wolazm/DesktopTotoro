#pragma once
#include <SFML/Graphics.hpp>
#include <string>

// Formats the current local system time into "hh:mm AM/PM"
std::string getCurrentTimeString();

// WinINet HTTPS network query helper
std::string fetchURL(const std::string& host, const std::string& path);

// OpenWeatherMap JSON response parsing helpers
bool parseIsRaining(const std::string& json);
float parseTemperature(const std::string& json);
std::string parseWeatherCondition(const std::string& json);

// Win32 API window styling to enable borderless layered transparency
void applyWin32TransparentStyle(sf::WindowHandle handle, sf::Color keyColor);

// Image flood fill algorithm to convert background colors to Chroma Key
void replaceBackgroundWithChromaKey(sf::Image& image, sf::Color fillKey);