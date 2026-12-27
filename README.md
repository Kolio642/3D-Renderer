# 3DRenderer

An interactive 3D graphics and GPU ray tracing playground built from scratch for **macOS** using **C++17**, **SDL3**, **Metal** (via SDL3's GPU API), **GLM**, and **Dear ImGui**. Load 3D `.obj` scenes, fly around freely in first-person, and switch live between classic **Rasterization** and progressive **Ray Tracing**.

---

## Requirements

- **OS:** macOS with a Metal-capable GPU (Apple Silicon or Intel Mac)
- **Tools & Libraries:**
  - Xcode Command Line Tools (`clang++`, `git`)
  - [Homebrew](https://brew.sh/) packages: `cmake` (>= 3.24), `sdl3`, `glm`
- **Internet on first configure:** CMake automatically downloads Dear ImGui (~2 MB) on the first `cmake -B build` if `vendor/imgui` is not present locally.

---

## How to Get It and Run Locally (Step by Step)

### 1. Install Xcode Command Line Tools

Open **Terminal** and run:

```bash
xcode-select --install
```

*(If a popup says the tools are already installed, you can move on to Step 2.)*

### 2. Install Dependencies with Homebrew

If you don't already have Homebrew installed, install it from [brew.sh](https://brew.sh/). Then install **CMake**, **SDL3**, and **GLM**:

```bash
brew install cmake sdl3 glm
```

*(Apple Silicon Macs: make sure Homebrew's `/opt/homebrew/bin` is in your `PATH`.)*

### 3. Clone the Repository

Choose a folder where you want to keep the project (for example, `~/Projects` or `~/Downloads`), then clone and enter the directory:

```bash
git clone https://github.com/Kolio642/3D-Renderer.git
cd 3D-Renderer
```

*(The repo includes several ready-to-run 3D scenes in `resources/`, so the download is ~130 MB.)*

### 4. Configure and Build

From the root of the `3D-Renderer` folder:

**Recommended (Release build — fastest FPS & ray tracing):**
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

*(Or run `cmake -B build && cmake --build build -j` for a default Debug build with GPU validation enabled.)*

On the first configure, CMake automatically fetches Dear ImGui into `build/_deps/imgui-src` and compiles everything into `build/3DRenderer`.

### 5. Run the Application

Run the executable **from the repository root** (`3D-Renderer/`):

```bash
./build/3DRenderer
```

> **Important:** Always launch `./build/3DRenderer` from the project root directory (not from inside `build/`). The app loads `resources/` and `shaders/` relative to your current working directory, and saves your last opened scene to `last_scene.txt` there.

---

## Controls & UI Guide

### Camera Controls

Click anywhere on the 3D viewport (outside the **Renderer Controls** panel) to capture your mouse cursor and look around. Press `Esc` to release the cursor and interact with the UI.

| Input | Action |
| :--- | :--- |
| **Left Click** (on scene) | Capture mouse for first-person look |
| **`Esc`** | Release mouse cursor to use the control panel |
| **Mouse Move** | Look around (when captured) |
| **`W` / `S` / `A` / `D`** | Move forward / backward / left / right |
| **`Space` / `Left Shift`** | Fly up / fly down |
| **`Left Ctrl`** | Sprint (2.5x movement speed) |

### Renderer Controls Panel

- **Scene:** Switch between any `.obj` scene found inside `resources/`. Your selection is remembered across launches in `last_scene.txt`. To load your own models, drop an `.obj` (and optional `.mtl` / textures) into `resources/` and restart.
- **Renderer Mode:** Start immediately in **Rasterization**, then switch to **Ray Tracing** once the background BVH build finishes.
- **Ray Tracing:** Adjust `Shadow Bias`, `Jitter (AA)`, `Max Bounces`, `Max Samples`, monitor progressive convergence / `M rays/s`, or click **Reset Accumulation**.
- **Debug Views (Ray Tracing):** Inspect `Lit (Final)`, `Albedo (Flat)`, `Normals`, `Depth`, `BVH Heatmap`, and `Show BVH Bounds`.
- **Lighting & Materials:**
  - *Rasterization:* Toggle point vs. directional light, position/direction, color, intensity, ambient light, and `Tone Map + Gamma`.
  - *Ray Tracing:* Add, remove, and edit multiple point lights, and inspect or edit scene materials live (`Diffuse`, `Mirror` with roughness, or `Emissive` HDR).
- **Camera:** Adjust `Position`, `FOV`, `Move Speed`, or click **Reset Camera**.

---

## Included Scenes

The `resources/` directory comes with several standard graphics test scenes:

- **Cornell Box** (`resources/CornellBox/`) — Original, Mirror, Sphere, Glossy, Glossy Floor, Water, and Empty variants.
- **Stanford Dragon** (`resources/dragon.obj`) — High-detail ~871k-triangle sculpture.
- **Sponza** (`resources/sponza/`) — Textured architectural atrium.
- **Breakfast Room** (`resources/breakfast_room/`) — Textured sunlit interior scene.

---

## Troubleshooting

- **`Could not find a package configuration file provided by "SDL3"` (or `glm`)**
  Run `brew install cmake sdl3 glm`. If you are on Apple Silicon and CMake still cannot find Homebrew packages, check `which cmake` and ensure `eval "$(/opt/homebrew/bin/brew shellenv)"` is loaded in your shell.
- **First `cmake -B build` fails to download ImGui**
  Ensure you have an active internet connection for the initial configure step, then clear the cache and re-run:
  ```bash
  rm -rf build
  cmake -B build -DCMAKE_BUILD_TYPE=Release
  ```
- **App opens with no scenes listed or missing shaders**
  You likely ran `./3DRenderer` from inside the `build/` directory. Change back to the repo root (`cd ..`) and run `./build/3DRenderer`.
- **Low FPS in Ray Tracing mode**
  Make sure you built with `-DCMAKE_BUILD_TYPE=Release` (Debug builds enable SDL GPU/Metal validation layers, which add significant per-frame overhead), and lower `Max Bounces` if needed.

---

## Asset Attributions

- **Cornell Box:** Created by Guedis Cardenas and Morgan McGuire at Williams College (CC BY 3.0).
- **Breakfast Room:** Created by Wig42 (CC BY 3.0), converted and materials updated by Morgan McGuire & Benedikt Bitterli.
- **Sponza:** Original model by Frank Meinl, fixed OBJ version via McGuire Computer Graphics Archive.
- **Stanford Dragon:** Stanford Computer Graphics Laboratory.
