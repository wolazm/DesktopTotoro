#include "Settings.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

namespace {
    std::string trim(const std::string& text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return "";
        const auto last = text.find_last_not_of(" \t\r\n");
        return text.substr(first, last - first + 1);
    }

    std::string toLower(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    void warn(const std::string& key, const std::string& value) {
        std::cerr << "[Warning] settings.ini: invalid value for '" << key << "': \"" << value
                  << "\" (keeping the default)" << std::endl;
    }

    bool parseBool(const std::string& key, const std::string& value, bool& out) {
        const std::string v = toLower(value);
        if (v == "true" || v == "yes" || v == "on" || v == "1")  { out = true;  return true; }
        if (v == "false" || v == "no" || v == "off" || v == "0") { out = false; return true; }
        warn(key, value);
        return false;
    }

    void parseInt(const std::string& key, const std::string& value, int minValue, int maxValue, int& out) {
        try {
            std::size_t used = 0;
            const int parsed = std::stoi(value, &used);
            if (used == value.size()) {
                out = std::clamp(parsed, minValue, maxValue);
                return;
            }
        } catch (...) {}
        warn(key, value);
    }

    void parseFloat(const std::string& key, const std::string& value, float minValue, float maxValue, float& out) {
        try {
            std::size_t used = 0;
            const float parsed = std::stof(value, &used);
            if (used == value.size()) {
                out = std::clamp(parsed, minValue, maxValue);
                return;
            }
        } catch (...) {}
        warn(key, value);
    }

    // "P" -> 'P', "none"/"" -> 0 (disabled)
    void parseHotkey(const std::string& key, const std::string& value, unsigned int& out) {
        const std::string v = toLower(value);
        if (v.empty() || v == "none" || v == "off") { out = 0; return; }
        if (v.size() == 1 && std::isalnum(static_cast<unsigned char>(v[0]))) {
            out = static_cast<unsigned int>(std::toupper(static_cast<unsigned char>(v[0])));
            return;
        }
        warn(key, value);
    }

    // "x, y" -> position; "" -> unset (default corner)
    void parsePosition(const std::string& key, const std::string& value, std::optional<sf::Vector2i>& out) {
        if (value.empty()) { out.reset(); return; }
        const auto comma = value.find(',');
        if (comma != std::string::npos) {
            try {
                out = sf::Vector2i{std::stoi(trim(value.substr(0, comma))),
                                   std::stoi(trim(value.substr(comma + 1)))};
                return;
            } catch (...) {}
        }
        warn(key, value);
    }

    std::string hotkeyText(unsigned int key) {
        return key ? std::string(1, static_cast<char>(key)) : std::string("none");
    }

    std::string positionText(const std::optional<sf::Vector2i>& pos) {
        return pos ? std::to_string(pos->x) + ", " + std::to_string(pos->y) : std::string();
    }
}

fs::path Settings::defaultPath() {
    if (const wchar_t* appData = _wgetenv(L"APPDATA"); appData && *appData) {
        return fs::path(appData) / L"DesktopTotoro" / L"settings.ini";
    }
    return fs::path(L"settings.ini"); // Next to the exe (working directory)
}

Settings Settings::load(const fs::path& path) {
    Settings s;
    std::ifstream file(path);
    if (!file) return s;

    std::string line;
    bool firstLine = true;
    while (std::getline(file, line)) {
        // Some editors prepend a UTF-8 byte order mark
        if (firstLine && line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
        firstLine = false;

        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;

        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;

        const std::string key = toLower(trim(line.substr(0, eq)));
        std::string value     = trim(line.substr(eq + 1));
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
            value = value.substr(1, value.size() - 2);
        }

        if      (key == "city")                   s.city = value;
        else if (key == "display_city")           s.displayCity = value;
        else if (key == "api_key")                s.weatherApiKey = value;
        else if (key == "units") {
            const std::string v = toLower(value);
            if (v == "metric" || v == "imperial") s.metric = (v == "metric");
            else warn(key, value);
        }
        else if (key == "update_minutes")         parseInt(key, value, 5, 24 * 60, s.weatherUpdateMinutes);
        else if (key == "source") {
            const std::string v = toLower(value);
            if (v == "system" || v == "local") s.musicSource = (v == "local") ? MusicSource::Local : MusicSource::System;
            else warn(key, value);
        }
        else if (key == "folder")                 { if (!value.empty()) s.musicFolder = value; }
        else if (key == "audio_threshold")        parseFloat(key, value, 0.0005f, 0.5f, s.audioThreshold);
        else if (key == "play_pause")             parseHotkey(key, value, s.hotkeyPlayPause);
        else if (key == "next")                   parseHotkey(key, value, s.hotkeyNext);
        else if (key == "previous")               parseHotkey(key, value, s.hotkeyPrevious);
        else if (key == "toggle_source")          parseHotkey(key, value, s.hotkeyToggleSource);
        else if (key == "focus_minutes")          parseInt(key, value, 1, 240, s.focusMinutes);
        else if (key == "break_minutes")          parseInt(key, value, 1, 120, s.breakMinutes);
        else if (key == "show_totoro")            parseBool(key, value, s.showTotoro);
        else if (key == "show_catbus")            parseBool(key, value, s.showCatbus);
        else if (key == "totoro_position")        parsePosition(key, value, s.totoroPosition);
        else if (key == "catbus_position")        parsePosition(key, value, s.catbusPosition);
        else std::cerr << "[Warning] settings.ini: unknown setting '" << key << "'" << std::endl;
    }
    return s;
}

bool Settings::save(const fs::path& path) const {
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);

    std::ostringstream out;
    out << "# Totoro Desktop Companion settings\n"
           "# Saved changes are picked up automatically while the app is running.\n"
           "\n"
           "[weather]\n"
           "# OpenWeatherMap city query, e.g. \"London,GB\" or \"New York,US\"\n"
           "city = " << city << "\n"
           "# Label shown in the marquee (empty = same as city)\n"
           "display_city = " << displayCity << "\n"
           "# OpenWeatherMap API key (empty = use weather_api_key.txt or OPENWEATHER_API_KEY)\n"
           "api_key = " << weatherApiKey << "\n"
           "# imperial (F) or metric (C)\n"
           "units = " << (metric ? "metric" : "imperial") << "\n"
           "update_minutes = " << weatherUpdateMinutes << "\n"
           "\n"
           "[music]\n"
           "# system = control whatever app is playing (Spotify, YouTube...); local = built-in player\n"
           "source = " << (musicSource == MusicSource::Local ? "local" : "system") << "\n"
           "# Folder for the local player (.mp3 .wav .ogg .flac); relative to the app folder\n"
           "folder = " << musicFolder << "\n"
           "# Raise if background noise counts as music, lower if quiet music isn't detected\n"
           "audio_threshold = " << audioThreshold << "\n"
           "\n"
           "[hotkeys]\n"
           "# Ctrl+Alt+<key>, works from any app. A letter or digit, or none to disable.\n"
           "play_pause = " << hotkeyText(hotkeyPlayPause) << "\n"
           "next = " << hotkeyText(hotkeyNext) << "\n"
           "previous = " << hotkeyText(hotkeyPrevious) << "\n"
           "toggle_source = " << hotkeyText(hotkeyToggleSource) << "\n"
           "\n"
           "[pomodoro]\n"
           "focus_minutes = " << focusMinutes << "\n"
           "break_minutes = " << breakMinutes << "\n"
           "\n"
           "[windows]\n"
           "show_totoro = " << (showTotoro ? "true" : "false") << "\n"
           "show_catbus = " << (showCatbus ? "true" : "false") << "\n"
           "# Screen position \"x, y\"; empty = default corner. Updated when you drag a window.\n"
           "totoro_position = " << positionText(totoroPosition) << "\n"
           "catbus_position = " << positionText(catbusPosition) << "\n";

    // Write to a temp file and swap it in, so a crash never leaves a half-written file.
    // Per-thread name: the settings window (tray thread) and main thread both save.
    fs::path temp = path;
    temp += ".tmp" + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()));
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file) return false;
        file << out.str();
        if (!file.flush()) return false;
    }
    fs::rename(temp, path, ec);
    if (ec) {
        std::cerr << "[Warning] Could not save settings to " << path.u8string() << ": " << ec.message() << std::endl;
        fs::remove(temp, ec);
        return false;
    }
    return true;
}
