# Totoro Desktop Companion

A transparent, interactive desktop companion widget for Windows featuring Studio Ghibli's Totoro. Built using **C++17**, **SFML 3**, and native **Win32 API** layered window management.

---

## Overview & Features

* **Layered Window Transparency**: Utilizes native Win32 Chroma Keying (`LWA_COLORKEY`) to strip window borders and background frames, rendering a floating desktop overlay.
* **BFS Flood-Fill Filtering**: Automatically runs a 4-directional Breadth-First Search on startup to replace checkerboard grid backgrounds with a magenta key mask while preserving Totoro's white belly, eyes, and inner outlines.
* **Smooth OS Dragging**: Relays mouse drag events directly to the Windows OS window manager via `WM_NCLBUTTONDOWN`, ensuring seamless drag-and-drop across transparent pixel regions without losing focus.
* **Dynamic Grid Animation**: Calculates frame bounds dynamically from image dimensions across a 4x2 grid (8 frames total).
* **Always-On-Top**: Stays pinned above all active desktop windows.

---

## File Structure

```text
DesktopTotoro/
├── main.cpp                                     # Source code
├── Gemini_Generated_Image_dfln8fdfln8fdfln.png  # 4x2 Idle sprite sheet
├── README.md                                    # Documentation & complete guide
└── .gitignore                                   # Ignore rules for build artifacts (.exe, .o)
```

---

## Prerequisites & Setup

Ensure the following tools and libraries are installed on your system:

1. **Operating System**: Windows 10 or Windows 11
2. **Compiler**: MinGW-w64 (`g++` supporting C++17 or later)
3. **Graphics Library**: [SFML 3.x](https://www.sfml-dev.org/download.php) (Configured for SFML 3.1.0)

---

## Build and Compilation Instructions

### Step 1: Open Terminal in Project Directory
Open Command Prompt, PowerShell, or Git Bash inside the directory containing `main.cpp` and `Gemini_Generated_Image_dfln8fdfln8fdfln.png`.

### Step 2: Compile via MinGW-w64 (`g++`)
Run the compilation command below. Replace `C:/SFML-3.1.0/include` and `C:/SFML-3.1.0/lib` with the actual path to your SFML 3 installation:

```bash
g++ -std=c++17 main.cpp -o TotoroCompanion.exe \
  -I"C:/SFML-3.1.0/include" \
  -L"C:/SFML-3.1.0/lib" \
  -lsfml-graphics -lsfml-window -lsfml-system -lgdi32 \
  -static-libgcc -static-libstdc++
```

#### Flag Explanations
* `-std=c++17`: Required for `std::optional` and SFML 3 C++17 API standards.
* `-I`: Path to SFML header files.
* `-L`: Path to SFML compiled libraries.
* `-lsfml-graphics -lsfml-window -lsfml-system`: Links core SFML modules.
* `-lgdi32`: Links native Windows GDI library required for `SetLayeredWindowAttributes` window transparency.
* `-static-libgcc -static-libstdc++`: Statically links C++ runtime dependencies so the app can run without external DLLs.

### Step 3: Run Executable
```bash
./TotoroCompanion.exe
```

---

## Controls & Usage

* **Left Click + Drag**: Hold and move anywhere on Totoro's body to drag him across screens.
* **Escape (ESC)**: Instantly close the companion widget.

---

## Configuration & Customization

Modify application parameters directly inside `namespace Config` at the top of `main.cpp`:

* **`FRAME_TIME_SEC`**: Adjust sprite animation switch speed (default: `5.0f` seconds).
* **`SCALE_FACTOR`**: Adjust widget size (default: `0.5f` for 50% scale; change to `0.35f` for smaller displays).
* **`CHROMA_KEY`**: Set transparency keying color (default: Magenta `RGB(255, 0, 255)`).

---

## Git & GitHub Setup Guide

### Initial Repository Connection
```bash
# Initialize local repo
git init

# Stage and commit files
git add .
git commit -m "Initial commit: Totoro Desktop Companion"

# Rename branch to main
git branch -M main

# Link remote repo
git remote add origin [https://github.com/wolazm/DesktopTotoro.git](https://github.com/wolazm/DesktopTotoro.git)

# Pull remote files if GitHub generated a default README
git pull origin main --allow-unrelated-histories
```

> **Vim Editor Fix**: If `git pull` triggers a command-line Vim screen (`MERGE_MSG`), press `Esc`, type `:wq`, and press `Enter` to write and exit.

```bash
# Push code to GitHub
git push -u origin main
```

### Daily Workflow Commands
To push future updates:
```bash
git add .
git commit -m "Update documentation and project files"
git push origin main
```

---

## Troubleshooting & Common Fixes

1. **`sf::Sprite` Compilation Errors**: SFML 3 deleted the default `sf::Sprite()` constructor. The project wraps `sf::Sprite` inside `std::optional<sf::Sprite>` to delay initialization until the texture finishes loading.
2. **Git Push Rejected (`[rejected] main -> main (fetch first)`)**: Run `git pull origin main --allow-unrelated-histories`, exit the Vim merge message using `:wq`, and re-run `git push origin main`.
3. **Black Box Around Character**: Ensure `gdi32` is linked in your build command (`-lgdi32`).