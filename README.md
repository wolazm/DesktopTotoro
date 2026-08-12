# Totoro Desktop Companion

A transparent, interactive C++17 desktop companion and utility widget for Windows featuring Studio Ghibli’s Totoro and the Catbus. Built with **SFML 3**, **Win32 Layered Windows**, **WinINet HTTPS networking**, and **OpenWeatherMap API**.

---

## Overview & Key Features

* **Dual-Window Architecture**:
  * **Main Companion Window**: Displays Totoro with dynamic animations, audio visualizer beat effects, weather interactions, and media player controls.
  * **Catbus Pomodoro Clock Window**: A separate, independently draggable window that displays real-time clock output or operates as a Pomodoro focus/break timer.
* **Live Weather Integration**: Connects asynchronously to the **OpenWeatherMap API** via native WinINet HTTPS requests to fetch local temperatures and weather conditions, auto-switching Totoro between idle and rain sprite states.
* **Audio Player & Beat Visualizer**:
  * Scans `assets/music/` for `.mp3`, `.wav`, `.ogg`, and `.flac` files with random shuffle playback.
  * Real-time audio energy analysis triggers bouncy animation scaling and spawns Susuwatari (Soot Sprite) particle bursts on beat drops.
  * Animated marquee text displays current track details alongside live weather conditions.
* **Interactive Particle Systems**:
  * **Petting Feedback**: Clicking Totoro triggers a squish animation and spawns multi-colored blooming flower particles.
  * **Weather Particles**: Realistic raindrops with leaf/umbrella collision dynamics and splash particle mechanics.
  * **Susuwatari**: Soot sprites that float up and transform into Star Candy (Konpeitō) particles.
* **Native Win32 Transparency & Dragging**: Uses Chroma Keying (`LWA_COLORKEY`) for borderless transparency and forwards window drag events to the OS via `WM_NCLBUTTONDOWN`.
* **BFS Flood-Fill Filtering**: Automatically replaces image background artifacts with chroma key masks at runtime while preserving inner white outlines.

---

## Project Structure

```text
DesktopTotoro/
├── Config.hpp            # Global settings, weather API parameters, and Pomodoro enums
├── Particles.hpp         # Flower, Soot Sprite, Raindrop, and RainSplash structs
├── Utils.hpp             # Win32, WinINet, JSON parsing, and flood-fill declarations
├── Utils.cpp             # Utility implementations (API queries, transparency keying)
├── DesktopCompanion.hpp  # Main application class declaration and state management
├── DesktopCompanion.cpp  # Core loop, rendering, audio visualizer, and particle physics
├── main.cpp              # Application entry point
├── assets/
│   ├── animations/
│   │   ├── totoro_idle.png
│   │   ├── totoro_rain.png
│   │   └── catbus_clock.png
│   ├── fonts/
│   │   └── Comfortaa.ttf
│   └── music/            # Drop your custom .mp3 / .wav audio files here
└── .gitignore            # Build artifact exclusions (.exe, .o, build files)
```

---

## Prerequisites

1. **Operating System**: Windows 10 or Windows 11
2. **Compiler**: MinGW-w64 (`g++` C++17 compliant)
3. **Libraries**: [SFML 3.x](https://www.sfml-dev.org/download.php) (Tested on SFML 3.1.0)
4. **API Key**: Free [OpenWeatherMap API Key](https://openweathermap.org/) (for live weather updates)

---

## Build & Compilation Instructions

### Command Line Compilation (MinGW `g++`)

Open terminal in the project root directory and execute:

```bash
g++ -std=c++17 -g *.cpp -o main.exe \
  -I. -I./SFML-3.1.0/include \
  -L./SFML-3.1.0/lib \
  -static-libgcc -static-libstdc++ \
  -lsfml-audio -lsfml-graphics -lsfml-window -lsfml-system \
  -lgdi32 -lwininet
```

#### Compilation Flag Breakdown
* `-std=c++17`: Enables C++17 filesystem support and SFML 3 requirements.
* `*.cpp`: Compiles all source files (`main.cpp`, `DesktopCompanion.cpp`, `Utils.cpp`).
* `-I. -I./SFML-3.1.0/include`: Adds current directory and SFML header include paths.
* `-lsfml-audio -lsfml-graphics -lsfml-window -lsfml-system`: Links SFML 3 modules.
* `-lgdi32`: Win32 GDI library required for `SetLayeredWindowAttributes` transparency.
* `-lwininet`: Windows Internet API for HTTPS weather fetching.

---

### VS Code Build Task Setup (`.vscode/tasks.json`)

```json
{
    "version": "2.0.0",
    "tasks": [
        {
            "type": "shell",
            "label": "Build Totoro Companion",
            "command": "D:/mingw64/bin/g++.exe",
            "args": [
                "-std=c++17",
                "-g",
                "${workspaceFolder}/*.cpp",
                "-o",
                "${workspaceFolder}/main.exe",
                "-I${workspaceFolder}",
                "-I${workspaceFolder}/SFML-3.1.0/include",
                "-L${workspaceFolder}/SFML-3.1.0/lib",
                "-static-libgcc",
                "-static-libstdc++",
                "-lsfml-audio",
                "-lsfml-graphics",
                "-lsfml-window",
                "-lsfml-system",
                "-lgdi32",
                "-lwininet"
            ],
            "group": {
                "kind": "build",
                "isDefault": true
            }
        }
    ]
}
```

---

## Environment & DLL Configuration

To run `main.exe` without copying SFML and MinGW DLL files into your project folder, add their directories to your Windows User `PATH` via PowerShell:

```powershell
[Environment]::SetEnvironmentVariable("Path", "D:\mingw64\bin;D:\DesktopTotoro\SFML-3.1.0\bin;" + [Environment]::GetEnvironmentVariable("Path", "User"), "User")
```

*(Restart VS Code or terminal windows after running this command to apply changes).*

---

## Controls & Interaction Guide

* **Left Click + Drag**: Drag Totoro or the Catbus window anywhere across your screens.
* **Click Totoro**: Trigger squish animation and spawn blooming flower particles.
* **Hover Over Totoro**: Displays audio media controls (Play/Pause, Previous, Next).
* **Click Catbus Sign**: Toggle Pomodoro Timer modes:
  * **Mode 1**: Real-time Digital Clock (`hh:mm AM/PM`)
  * **Mode 2**: Focus Timer (`FOCUS 25:00`)
  * **Mode 3**: Break Timer (`REST 05:00`)
* **Keyboard Hotkeys**:
  * **`R`**: Toggle manual rain state on/off.
  * **`T`**: Manual weather debug: Decrement temperature by `-10°F`.
  * **`Y`**: Manual weather debug: Increment temperature by `+10°F`.
  * **`ESC`**: Exit application.

---

## Configuration (`Config.hpp`)

Customize default parameters inside `Config.hpp`:

```cpp
namespace Config {
    // OpenWeatherMap Configuration
    const std::string WEATHER_API_KEY   = "YOUR_OPENWEATHERMAP_API_KEY"; 
    const std::string CITY_NAME         = "Austin,US";      
    const std::string DISPLAY_CITY_NAME = "Austin, TX";    
    constexpr int WEATHER_UPDATE_INTERVAL_SEC = 900; // Polls every 15 mins

    // Sprite & Window Settings
    constexpr float FRAME_TIME_SEC      = 5.0f;  
    constexpr float SCALE_FACTOR        = 0.5f;  
    const sf::Color CHROMA_KEY          = sf::Color(255, 0, 255); // Magenta
}
```

---

## Troubleshooting

1. **Undefined Reference Linker Errors**: Ensure `*.cpp` is specified in your build command so `Utils.cpp` and `DesktopCompanion.cpp` are compiled alongside `main.cpp`.
2. **Missing DLL Error (`0xC0000135`)**: Ensure `D:\mingw64\bin` and `SFML-3.1.0\bin` are added to your Windows `PATH` environment variable, or run the app via a local batch script (`run.bat`).
3. **Weather Temperature Stuck at 82°F**: Newly generated OpenWeatherMap API keys take up to 30–60 minutes to activate on their servers. Verify that `Config::CITY_NAME` uses no unencoded spaces (e.g., `"Austin,US"`).