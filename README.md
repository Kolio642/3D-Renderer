# 3DRenderer

An interactive 3D graphics and ray tracing playground built from scratch for macOS. Load 3D scenes, fly around freely in first-person, and switch live between classic **Rasterization** and **Ray Tracing** from a built-in control panel.

---

## What It Does

This project is a hands-on graphics learning playground built with C++, SDL3, Metal, and Dear ImGui:

- **Two Rendering Modes:** Explore any scene using traditional Rasterization or switch to GPU-accelerated Ray Tracing once the scene finishes preparing in the background.
- **Live Scene Switching:** Drop any `.obj` model into `resources/` and swap between scenes right from the UI dropdown—your last opened scene is remembered next time you launch.
- **Interactive Control Panel:** Adjust lighting (point or directional, position, color, intensity, ambient light), toggle tone mapping, inspect surface normals or flat colors in ray tracing mode, and track live FPS and ray throughput.
- **Free-Fly Camera:** Fly around rooms, inspect models up close, or snap back to the starting view with a single click.

---

## Included Scenes

The `resources/` folder comes ready with several classic graphics test scenes:

- **Cornell Box** (`resources/CornellBox/`) — Multiple variations including Original, Mirror, Sphere, Glossy, Water, and Empty rooms.
- **Stanford Dragon** (`resources/dragon.obj`) — A detailed ~871k-triangle 3D sculpture.
- **Sponza** (`resources/sponza/`) — A textured architectural atrium.
- **Breakfast Room** (`resources/breakfast_room/`) — A sunlit, textured interior scene.

---

## Controls

Click anywhere on the 3D scene (outside the control panel) to capture the mouse and look around.

| Input | Action |
| :--- | :--- |
| **Left Click** | Capture mouse for camera look |
| **Mouse Move** | Look around |
| **`Esc`** | Release mouse cursor to use the UI panel |
| **`W` / `S` / `A` / `D`** | Move forward, backward, left, right |
| **`Space` / `Left Shift`** | Fly up / fly down |
| **`Left Ctrl`** | Sprint (2.5x movement speed) |

---

## How to Run

### 1. Prerequisites (macOS)

Make sure you have Xcode Command Line Tools installed:

```bash
xcode-select --install
```

Install **SDL3**, **GLM**, and **CMake** with [Homebrew](https://brew.sh/):

```bash
brew install sdl3 glm cmake
```

### 2. Build and Launch

From the root of the repository:

```bash
cmake -B build
cmake --build build
./build/3DRenderer
```

*(Run the binary from the project root so it can locate the `resources/` folder automatically.)*

---

## Asset Attributions

- **Cornell Box:** Created by Guedis Cardenas and Morgan McGuire at Williams College (CC BY 3.0).
- **Breakfast Room:** Created by Wig42 (CC BY 3.0), converted and materials updated by Morgan McGuire & Benedikt Bitterli.
- **Sponza:** Original model by Frank Meinl, fixed OBJ version via McGuire Computer Graphics Archive.
- **Stanford Dragon:** Stanford Computer Graphics Laboratory.
