#pragma once
#include <SFML/Graphics.hpp>
#include <string>

// Formats the current local system time into "hh:mm AM/PM"
std::string getCurrentTimeString();

// Reads the OpenWeatherMap API key from the OPENWEATHER_API_KEY env var or a key file
std::string loadWeatherApiKey(const std::string& keyFilePath);

// Percent-encodes a query-string value ("New York,US" -> "New%20York%2CUS")
std::string urlEncode(const std::string& value);

// WinINet HTTPS network query helper
std::string fetchURL(const std::string& host, const std::string& path);

// OpenWeatherMap JSON response parsing helpers
bool parseIsRaining(const std::string& json);
float parseTemperature(const std::string& json);
std::string parseWeatherCondition(const std::string& json);

// Media playback in other apps (Spotify, browsers...)
enum class MediaKey { PlayPause, Next, Previous };
void sendMediaKey(MediaKey key);

// UTF-8 "Artist - Song" from Spotify's window or a YouTube tab title; empty if none found
std::string getNowPlayingTitle();

// Win32 API window styling to enable borderless layered transparency
void applyWin32TransparentStyle(sf::WindowHandle handle, sf::Color keyColor);

// Image flood fill algorithm to convert background colors to Chroma Key
void replaceBackgroundWithChromaKey(sf::Image& image, sf::Color fillKey);
