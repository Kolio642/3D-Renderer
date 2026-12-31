# 3DRenderer

An interactive 3D rasterizer and progressive GPU path tracer for **macOS (Metal)**, **Linux (Vulkan)**, and **Windows (Vulkan)** built with C++, SDL3 GPU, GLM, and Dear ImGui.

---

## Screenshots

![Sponza Atrium — Path-traced textures, alpha cutouts, and normal maps](docs/screenshots/sponza.jpg)

| **Conference Room** *(Windows / Vulkan, Diffuse GI & Glossy Reflections)* | **Šibenik Cathedral** *(Bump-to-Normal Maps & Stained Glass)* |
| :---: | :---: |
| ![Conference Room on Windows](docs/screenshots/conference_room_windows.jpg) | ![Šibenik Cathedral](docs/screenshots/sibenik.jpg) |
| **Cornell Box Water** *(Glass/Water Refraction, Mirror & Area Lights)* | **Sports Car** *(Sky Dome, Glossy Paint & Glass Cockpit)* |
| ![Cornell Box Water](docs/screenshots/cornell_water.jpg) | ![Sports Car](docs/screenshots/sports_car.jpg) |

---

## Run Locally

### 1. Prerequisites

- **macOS (Metal):**
  ```bash
  xcode-select --install
  brew install cmake sdl3 glm
  ```
- **Windows (Vulkan):** [Git](https://git-scm.com/), [CMake (`>= 3.24`)](https://cmake.org/download/), **Visual Studio Build Tools** (*Desktop development with C++* workload only), and an up-to-date Vulkan-capable GPU driver (NVIDIA/AMD/Intel).
- **Linux (Vulkan):** A Vulkan driver (`mesa-vulkan-drivers` or NVIDIA), CMake (`>= 3.24`), C++17 compiler, and X11/Wayland dev headers (plus `libsdl3-dev` / `libglm-dev` if available in your distro).

*(No `vcpkg` or Vulkan SDK needed: if system `SDL3` or `glm` are not found, CMake automatically fetches lightweight archives (~20 MB total) and links `SDL3` statically. Precompiled SPIR-V shaders are already checked into `shaders/spv/`.)*

### 2. Clone, Build, and Run

**macOS & Linux:**
```bash
git clone https://github.com/Kolio642/3D-Renderer.git
cd 3D-Renderer
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/3DRenderer
```

**Windows (PowerShell):**
```powershell
git clone https://github.com/Kolio642/3D-Renderer.git
cd 3D-Renderer
cmake -B build
cmake --build build --config Release -j
.\build\Release\3DRenderer.exe
```

You can run `3DRenderer.exe` from PowerShell or double-click `build\Release\3DRenderer.exe` directly (keep `shaders/` and `resources/` alongside it if moved elsewhere, and always pass `--config Release` on Windows).

---

## Controls

Click anywhere on the 3D scene (outside the control panel) to look around. Press `Esc` to release the mouse.

| Input | Action |
| :--- | :--- |
| **Left Click** | Capture mouse |
| **`Esc`** | Release mouse |
| **Mouse Move** | Look around |
| **`W` / `S` / `A` / `D`** | Move |
| **`Space` / `Left Shift`** | Fly up / down |
| **`Left Ctrl`** | Sprint (2.5x speed) |

---

## Features

- **Rasterization & GPU Path Tracing:** Switch live between real-time rasterization and progressive GPU ray tracing powered by a binned SAH BVH built asynchronously on scene load (Metal `.msl` on macOS, Vulkan SPIR-V `.spv` on Linux and Windows).
- **Physical Materials:** Supports diffuse + glossy lobes (`Kd`, `Ks`, `Ns`), dielectric glass and water refraction with Schlick Fresnel (`Ni`, `Tf`), and emissive surfaces (`Ke`).
- **Textures, Cutouts & Normal Maps:** Renders `map_Kd` diffuse textures (with sRGB decoding), `map_d` alpha cutouts in both modes, and tangent-space/height normal maps (`map_Disp` / `map_bump`) with live strength and toggle controls.
- **Global Illumination & Lighting:** Cosine-weighted indirect diffuse bounces with Russian Roulette, emissive area-light soft shadows, procedural sky/sun lighting, optional camera headlamp, point lights, and automatic interior/exterior default lighting.
- **Scene Switcher & Debug Views:** Auto-discovers `.obj` files in `resources/` and provides live Dear ImGui controls for camera, lights, per-material tuning, tone mapping, BVH wireframe depth bounds, and `Lit` / `Albedo` / `Normals` / `Depth` / `BVH Heatmap` modes.

---

## Included Scenes

- **Cornell Box** (`resources/CornellBox/`) — Original, Mirror, Sphere, and Water
- **Šibenik Cathedral** (`resources/sibenik/`)
- **Conference Room** (`resources/conference/`)
- **Sports Car** (`resources/sportsCar/`)
- **Stanford Dragon** (`resources/dragon.obj`)
- **Sponza** (`resources/sponza/`)
- **Breakfast Room** (`resources/breakfast_room/`)

---

## Asset Attributions

- **Cornell Box:** Guedis Cardenas and Morgan McGuire at Williams College (CC BY 3.0)
- **Šibenik Cathedral:** Marko Dabrovic, holes corrected by Kenzie Lamar, textures by Morgan McGuire
- **Conference Room:** Anat Grynberg and Greg Ward (LBNL), recreated by Kenzie Lamar
- **Sports Car:** Yasutoshi Mori, converted via McGuire Computer Graphics Archive
- **Breakfast Room:** Wig42 (CC BY 3.0), updated by Morgan McGuire & Benedikt Bitterli
- **Sponza:** Frank Meinl, fixed OBJ version via McGuire Computer Graphics Archive
- **Stanford Dragon:** Stanford Computer Graphics Laboratory
