# 3DRenderer

An interactive 3D graphics and GPU ray tracing playground for **macOS** built with C++, SDL3, Metal, GLM, and Dear ImGui.

---

## Run Locally (macOS)

### 1. Install Prerequisites

```bash
xcode-select --install
brew install cmake sdl3 glm
```

*(Requires macOS with Metal support and [Homebrew](https://brew.sh/).)*

### 2. Clone, Build, and Run

```bash
git clone https://github.com/Kolio642/3D-Renderer.git
cd 3D-Renderer
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/3DRenderer
```

Run `./build/3DRenderer` from the `3D-Renderer` folder so it finds `resources/` and `shaders/`.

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

- **Rasterization & Ray Tracing:** Switch live between rasterization and progressive GPU ray tracing.
- **Scene Switcher:** Swap between included scenes in `resources/`, or drop in your own `.obj` files.
- **Live Controls:** Adjust point/directional lights, materials (`Diffuse`, `Mirror`, `Emissive`), bounces, samples, tone mapping, debug views, and camera settings.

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
