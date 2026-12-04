# Totoro Desktop Companion

A transparent, interactive C++17 desktop companion and utility widget for Windows featuring Studio Ghibli’s Totoro and the Catbus. Built with **SFML 3**, **Win32 Layered Windows**, **WinINet HTTPS networking**, and **OpenWeatherMap API**.

---

## Overview & Key Features

* **Dual-Window Architecture**:
  * **Main Companion Window**: Displays Totoro with dynamic animations, audio visualizer beat effects, weather interactions, and media player controls.
  * **Catbus Pomodoro Clock Window**: A separate, independently draggable window that displays real-time clock output or operates as a Pomodoro focus/break timer.
* **Live Weather Integration**: Connects asynchronously to the **OpenWeatherMap API** via native WinINet HTTPS requests to fetch local temperatures and weather conditions, auto-switching Totoro between idle and rain sprite states.
* **Reacts to Any Music on Your PC**:
  * Listens to your PC's audio output (WASAPI loopback), so Totoro bops and Soot Sprites burst on the beat whether music comes from Spotify, YouTube, or anything else.
  * Media controls drive the app that's playing (via standard media keys), and the marquee shows the current Spotify track or YouTube tab title.
  * A built-in **Local** player is still available for `.mp3`, `.wav`, `.ogg`, and `.flac` files in `assets/music/` or any folder you choose (see [Music Sources](#music-sources)).
  * Animated marquee text displays current track details alongside live weather conditions.
* **Interactive Particle Systems**:
  * **Petting Feedback**: Clicking Totoro triggers a squish animation and spawns multi-colored blooming flower particles.
  * **Weather Particles**: Realistic raindrops with leaf/umbrella collision dynamics and splash particle mechanics.
  * **Susuwatari**: Soot sprites that float up and transform into Star Candy (Konpeitō) particles.
* **Tray Icon & Settings**: A system tray icon with media controls, show/hide, "Start with Windows", and quit, plus a **Settings** window for weather, music, hotkeys, and Pomodoro options. Changes apply instantly; window positions are remembered (see [Settings](#settings-settingsini)).
* **High-DPI Aware**: Renders sharply at any Windows display scale (125%, 150%, 200%...). Windows resize to match each monitor's scaling, including when dragged between monitors with different settings.
* **Native Win32 Transparency & Dragging**: Uses Chroma Keying (`LWA_COLORKEY`) for borderless transparency and forwards window drag events to the OS via `WM_NCLBUTTONDOWN`.
* **BFS Flood-Fill Filtering**: Automatically replaces image background artifacts with chroma key masks at runtime while preserving inner white outlines.

---

## Project Structure

```text
DesktopTotoro/
├── Config.hpp            # Build-time constants (asset paths, sprite grid, frame rates) and enums
├── Settings.hpp/.cpp     # User settings: load/save %APPDATA%\DesktopTotoro\settings.ini
├── Tray.hpp/.cpp         # Tray icon + menu, global hotkeys, "Start with Windows"
├── SettingsWindow.hpp/.cpp # Native settings form (opened from the tray)
├── Particles.hpp         # Flower, Soot Sprite, Raindrop, and RainSplash structs
├── Utils.hpp             # Win32, WinINet, JSON parsing, and flood-fill declarations
├── Utils.cpp             # Utility implementations (API queries, media keys, transparency keying)
├── AudioMonitor.hpp/.cpp # WASAPI loopback capture of system audio for beat detection
├── DesktopCompanion.hpp  # Main application class declaration and state management
├── DesktopCompanion.cpp  # Core loop, rendering, audio visualizer, and particle physics
├── main.cpp              # Entry point (single-instance guard, working directory)
├── weather_api_key.txt   # Your OpenWeatherMap key (gitignored, create locally)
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
3. **Libraries**: [SFML 3.x](https://www.sfml-dev.org/download.php) (Tested on SFML 3.1.0, MinGW 64-bit build)
4. **API Key**: Free [OpenWeatherMap API Key](https://openweathermap.org/) (for live weather updates)

---

## SFML Setup (kept outside the repo)

SFML is **not** stored in this repository (it is ~300 MB). It is only needed to **build**; the app links SFML statically, so `main.exe` runs on its own with no SFML DLLs. The build expects SFML at:

```text
D:\Libraries\SFML-3.1.0\
├── include\  # headers (needed to compile)
└── lib\      # static libraries *-s.a plus FLAC/vorbis/ogg/freetype (needed to link)
```

1. Download the **SFML 3.1.0 GCC MinGW (SEH) 64-bit** package from the [SFML download page](https://www.sfml-dev.org/download.php). It must match your MinGW compiler version.
2. Extract it so the folder above exists at `D:\Libraries\SFML-3.1.0`.

**Using a different location?** Replace `D:/Libraries/SFML-3.1.0` everywhere it appears:

* `.vscode/tasks.json`: the `-I.../include` and `-L.../lib` arguments (in both tasks)
* `.vscode/c_cpp_properties.json`: `includePath` (for IntelliSense)

`SFML-*/` is gitignored, so an SFML copy accidentally placed inside the project won't be committed.

---

## Build & Compilation Instructions

### Command Line Compilation (MinGW `g++`)

Open terminal in the project root directory and execute:

```bash
g++ -std=c++17 -g -DSFML_STATIC *.cpp -o main.exe \
  -ID:/Libraries/SFML-3.1.0/include \
  -LD:/Libraries/SFML-3.1.0/lib \
  -static \
  -lsfml-audio-s -lsfml-graphics-s -lsfml-window-s -lsfml-system-s \
  -lvorbisenc -lvorbisfile -lvorbis -logg -lFLAC -lfreetype -lharfbuzz \
  -lopengl32 -lwinmm -lgdi32 -lwininet -lole32 -lshell32 -ladvapi32
```

#### Compilation Flag Breakdown
* `-std=c++17`: Enables C++17 filesystem support and SFML 3 requirements.
* `-DSFML_STATIC`: Tells the SFML headers you are linking the static (`-s`) libraries.
* `*.cpp`: Compiles all source files (`main.cpp`, `DesktopCompanion.cpp`, `Utils.cpp`, `AudioMonitor.cpp`, `Settings.cpp`, `Tray.cpp`).
* `-I.../include` / `-L.../lib`: SFML header and library search paths.
* `-static`: Bakes SFML and the MinGW runtime into `main.exe`, so it needs no DLLs beyond those built into Windows.
* `-lsfml-*-s`: Static SFML modules. **Order matters**: each library must come before the ones it depends on.
* `-lvorbis… -logg -lFLAC -lfreetype -lharfbuzz`: Third-party codec/font libraries SFML's static modules depend on (shipped in SFML's `lib` folder).
* `-lopengl32 -lwinmm -lgdi32`: Windows system libraries used by SFML's window/graphics and layered-window transparency.
* `-lwininet`: Windows Internet API for HTTPS weather fetching.
* `-lole32`: COM runtime, used by WASAPI to capture system audio.
* `-lshell32 -ladvapi32`: Tray icon (`Shell_NotifyIcon`) and the "Start with Windows" registry entry.

---

### VS Code Build Tasks (`.vscode/tasks.json`)

Two tasks are provided (run via **Terminal → Run Task**):

* **Build SFML Totoro** (default, `Ctrl+Shift+B`): debug build (`-g -Wall`) with a console window for `[Debug]` logs.
* **Build SFML Totoro (Release)**: optimized build (`-O2 -mwindows`) with no console window, for everyday desktop use.

---

## Running

`main.exe` is fully self-contained: no PATH setup or DLL copying is needed. Keep it **next to the `assets/` folder** (and `weather_api_key.txt`, if you use one). It always loads them from its own folder, so shortcuts and "Start with Windows" work from anywhere.

Only one copy runs at a time; launching it again while it's running opens its **Settings** window.

---

## Tray Icon

Totoro adds an icon to the notification area (it may be under the **^** overflow arrow; drag it onto the taskbar to keep it visible). Left- or right-click it for:

* **Play / Pause**, **Next track**, **Previous track** (with their hotkeys shown)
* **Music source** → System or Local playlist
* **Show Totoro** / **Show Catbus clock**: hide either window without quitting
* **Reset window positions**: move both back to their default corners
* **Start with Windows**: launch automatically when you sign in
* **Settings...**: opens the settings window (see [Settings](#settings-settingsini))
* **Quit**

---

## Music Sources

Totoro reacts to **any** audio playing on your PC, whichever source is selected. The source only decides where the media controls go and what the marquee shows:

| Source | Play/Pause, Next, Previous | Marquee shows |
|---|---|---|
| **System** (default) | Sent as media keys to the app that's playing (Spotify, YouTube in a browser, most players) | Spotify's current track, or the YouTube tab title |
| **Local** | Built-in shuffle player for files in the music folder (`assets/music/` by default) | The file name |

* Switch with the tray menu, **`M`** (Totoro focused), or **`Ctrl+Alt+M`** (anywhere). Switching to System pauses the Local player. The choice is remembered.
* Track names come from window titles: Spotify desktop's `Artist - Song` title, or a browser tab whose title contains ` - YouTube` (only the active tab of a browser window is visible to Windows). Other apps still get controls and beat effects; the marquee just says "Now Playing".
* Brief sounds (notifications) are ignored; audio must play for ~0.4 s to count as music. Adjust `audio_threshold` in `settings.ini` if quiet music isn't detected.

---

## Controls & Interaction Guide

* **Left Click + Drag**: Drag Totoro or the Catbus window anywhere across your screens. Positions are remembered.
* **Click Totoro**: Trigger squish animation and spawn blooming flower particles.
* **Hover Over Totoro**: Displays audio media controls (Play/Pause, Previous, Next).
* **Click Catbus Sign**: Toggle Pomodoro Timer modes:
  * **Mode 1**: Real-time Digital Clock (`hh:mm AM/PM`)
  * **Mode 2**: Focus Timer (`FOCUS 25:00`, length set by `focus_minutes`)
  * **Mode 3**: Break Timer (`REST 05:00`, length set by `break_minutes`)
* **Global Media Hotkeys** (work from any app, no need to focus Totoro):
  * **`Ctrl+Alt+P`**: Play / Pause.
  * **`Ctrl+Alt+N`**: Next track.
  * **`Ctrl+Alt+B`**: Previous track ("back").
  * **`Ctrl+Alt+M`**: Switch music source (System ↔ Local).
  * Change or disable the letters in the `[hotkeys]` section of `settings.ini`. If another app already owns a combo, a warning is printed and that hotkey is skipped.
* **Keyboard Hotkeys** (when Totoro's window is focused):
  * **`Space`**: Play / Pause.
  * **`→` / `←`**: Next / Previous track.
  * **`M`**: Switch music source (System ↔ Local).
  * **`R`**: Toggle manual rain state on/off.
  * **`T`** / **`Y`**: Weather debug: lower / raise the temperature by 10°.
  * **`ESC`**: Exit application.
* **`Alt+F4`** on the Catbus hides it (bring it back from the tray menu); on Totoro it quits.

---

## Settings (`settings.ini`)

Open **Settings...** from the tray menu, or launch the app again while it's running. The window covers everything in the table below. **Save** applies changes within a second, with no restart; invalid values are pointed out before anything is saved.

Behind the window is a plain text file, **`%APPDATA%\DesktopTotoro\settings.ini`**, created with defaults on first run. **Edit as text...** in the Settings window opens it, and saved edits also apply live. Invalid values in the file are ignored (a warning is printed) and the default is kept.

| Section | Key | Default | Meaning |
|---|---|---|---|
| `[weather]` | `city` | `Austin,US` | OpenWeatherMap query: `City,CountryCode` (spaces are fine) |
| | `display_city` | `Austin, TX` | Label in the marquee; empty = same as `city` |
| | `api_key` | *(empty)* | OpenWeatherMap key; empty = use `weather_api_key.txt` / `OPENWEATHER_API_KEY` |
| | `units` | `imperial` | `imperial` (°F) or `metric` (°C) |
| | `update_minutes` | `15` | How often to fetch weather (minimum 5) |
| `[music]` | `source` | `system` | `system` or `local` |
| | `folder` | `assets/music` | Local player folder; absolute, or relative to the app folder |
| | `audio_threshold` | `0.01` | Loudness that counts as "music playing" |
| `[hotkeys]` | `play_pause`, `next`, `previous`, `toggle_source` | `P`, `N`, `B`, `M` | `Ctrl+Alt+<letter or digit>`, or `none` |
| `[pomodoro]` | `focus_minutes`, `break_minutes` | `25`, `5` | Timer lengths |
| `[windows]` | `show_totoro`, `show_catbus` | `true` | Window visibility (also set from the tray) |
| | `totoro_position`, `catbus_position` | *(empty)* | `x, y`; saved automatically when you drag. Empty = default corner. A position on a disconnected monitor falls back to the default. |

### Weather API Key

The key is **not** stored in source. Provide it in any of these ways (first match wins):

1. `api_key` in `settings.ini`,
2. the `OPENWEATHER_API_KEY` environment variable, or
3. a `weather_api_key.txt` file next to `main.exe` containing just the key (gitignored).

If none is present, live weather is disabled and the debug hotkeys still work.

### Build-time Constants (`Config.hpp`)

Things that only change with the artwork stay in `Config.hpp`: asset paths, sprite-sheet grid (`GRID_COLS`/`GRID_ROWS`), animation timing, `SCALE_FACTOR`, frame rates, and the `CHROMA_KEY` transparency color.

---

## Troubleshooting

1. **Undefined Reference Linker Errors**: Ensure `*.cpp` is specified in your build command so every source file is compiled alongside `main.cpp`.
2. **"sfml-*.dll was not found" (`0xC0000135`)**: `main.exe` was built the old dynamic way. Rebuild with the VS Code task (or the command above); the static build has no SFML DLL dependency. Check with `objdump -p main.exe | grep "DLL Name"`: no `sfml-` entries should appear.
3. **`SFML/Graphics.hpp: No such file or directory`**: SFML isn't at `D:\Libraries\SFML-3.1.0`, or `.vscode/tasks.json` points somewhere else. See [SFML Setup](#sfml-setup-kept-outside-the-repo).
4. **Weather Temperature Stuck at 82°F**: Check that an API key is available (see [Weather API Key](#weather-api-key)); the console prints `[Info] No OpenWeatherMap API key or city set` otherwise. Newly generated OpenWeatherMap API keys take up to 30–60 minutes to activate on their servers. Check `city` in `settings.ini` (e.g. `London,GB`).
5. **Launching opens Settings instead of a new Totoro**: Another copy is already running. Look for its tray icon (check the **^** overflow area).
6. **Totoro is off-screen or lost**: Use **Reset window positions** in the tray menu, or clear `totoro_position` in `settings.ini`. (Saved positions are pulled back on-screen automatically if your resolution or display scale changed.)
