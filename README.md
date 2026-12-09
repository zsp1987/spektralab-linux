# SpektraLab Linux (`spektralab-linux`)

An **unofficial** Linux Qt 6 / Vulkan desktop port of [SpektraLab](https://github.com/JamesQiu2005/SpektraLab) (`JamesQiu2005/SpektraLab`), a physically modelled spectral film and darkroom print simulator derived from [spektrafilm](https://github.com/andreavolpato/spektrafilm) by Andrea Volpato (GPL-3.0-or-later).

Open a camera RAW file, pick a film stock and photographic paper, and render a physically traced print—through 81 wavelengths, film dye layers, paper curves, grain, halation, glare, DIR couplers, and enlarger filtration—natively on Linux using the C++20/Vulkan engine and a Qt Quick (`SpektraLabQt`) interface.

![SpektraLab Linux (Qt 6 / Vulkan): DSC_9711.NEF rendered on Kodak Portra 160 and Fujifilm Crystal Archive Type II with Photo Library filmstrip and Nikon Quartz Date Back](screenshots/linux_qt.jpg)

| RAW decode ⟷ film and paper (upstream) | grain at 1:1 (upstream) |
|---|---|
| ![Before and after](screenshots/natural_halation.png) | ![Grain at 1:1](screenshots/physically_accurate_grain.png) |

## Features (Linux Qt Build)

- **Native C++/Vulkan Engine + Qt 6 Quick UI (`SpektraLabQt`)**: Links directly against `spk_desktop_host` and `spektralab_engine` via `volk` (`libvulkan.so.1`) with no Python, Node.js, browser, or render subprocess required at runtime.
- **Spectral Film & Paper Simulation**: Light traced across 81 wavelengths (colour negative, slide, cine negative/print, and colour/B&W papers) with physical-unit grain, halation, scatter, glare, DIR couplers, and enlarger filter pack controls.
- **Direct Slide Scanning**: Automatically scans slide/positive stocks (e.g., Provia 100F, Velvia 100, Ektachrome 100, Kodachrome 64) directly without paper controls, restoring paper settings when switching back to negative stocks.
- **Native RAW Decoding**: Built-in static **LibRaw 0.22.2** decoding with per-photo exposure/decode mode (`compatible16` / `headroom`), white-balance controls, and fast embedded RAW thumbnail + EXIF probing.
- **Photo Library & Batch Folder Import**: Switch seamlessly between **图库 (Library)** and **冲印 (Develop)** (`G` shortcut), recursively import RAW folders (`Ctrl+Shift+O`, case-insensitive extension matching), persist folder catalogs in `library.json`, browse smart collections (`All` / `Recent` / `Edited`), rate (`0`–`5`), color-label (`0`–`7`), filter/sort, copy/sync settings across selected photos, and non-destructively save edits.
- **Nikon Quartz Date Back (`日期后背`)**: Authentic amber in-film date/time stamps simulated physically at the film exposure layer (with realistic dye halation), supporting automatic **EXIF** capture timestamps or **manual** `YYYY-MM-DD` / `HH:MM` input, 7 Nikon/ISO/custom formats (`'YY MM DD`, `'YY.MM.DD`, `MM DD 'YY`, `DD MM 'YY`, `DD HH:MM`, `'YY MM DD HH:MM`, custom text), 7-segment LCD and 5×7 dot-matrix glyphs, 4 corners, scale, and exposure/glow EV.
- **Non-Destructive Post-Render Geometry**: Free and aspect-ratio crop (`1:1`, `3:2`, `4:3`, `16:9`), 90° rotations, horizontal/vertical flips, and `-45°` to `+45°` straightening applied consistently to preview and export.
- **Single & Batch Export**: Native POSIX **16-bit RGB TIFF** writer (with embedded bundled `sRGB.icc`), **8/16-bit PNG**, and **8-bit JPEG** (with configurable quality and optional max long-edge downsize) using atomic no-overwrite file publication.

## Requirements

- **OS / Architecture**: Linux `x86_64`
- **Runtime**: A working Vulkan driver (`libvulkan.so.1`) and Qt 6 runtime libraries
- **Build tools**:
  - Qt 6.8 or later (`Core`, `Gui`, `Qml`, `Quick`, `QuickControls2`, plus `QtQuick.Dialogs` at runtime)
  - C++20 compiler (GCC or Clang)
  - `glslangValidator` (SPIR-V shader compilation)
  - `curl`, `tar`, `unzip`, `python3` (for dependency verification and tests only)
  - CMake `3.22–3.31` and Ninja (if system CMake is `>= 4.0` or missing, `./build-linux-qt.sh` automatically downloads pinned CMake `3.31.6` into `build/deps/`)

## Build & Run from Source

```bash
# Fetch and checksum-verify pinned build deps (LibRaw 0.22.2, Vulkan-Headers),
# configure, and compile SpektraLabQt into build/linux-qt/app/
./build-linux-qt.sh

# Optionally build and run the CTest suite:
./build-linux-qt.sh --test

# Useful flags:
#   --no-deps   Skip engine/setup-deps.sh once build/deps is populated
#   --fresh     Remove build/linux-qt before reconfiguring
```

Run the compiled application:

```bash
./build/linux-qt/app/SpektraLabQt
```

By default, `SpektraLabQt` looks for `resources/` beside the executable (or `../share/spektralab/resources` when packaged in an AppDir/AppImage).

## Build an AppImage

After building `SpektraLabQt` with `./build-linux-qt.sh`, package a portable `x86_64` AppImage:

```bash
./packaging/linux/build-appimage.sh
```

This creates `build/appimage/SpektraLab-Linux-<version>-x86_64.AppImage` and its `.sha256` checksum using `linuxdeploy` and `linuxdeploy-plugin-qt` (downloaded and cached under `build/deps/linuxdeploy/`).

Run the AppImage:

```bash
./build/appimage/SpektraLab-Linux-*-x86_64.AppImage

# If FUSE 2 is not installed on your distribution:
APPIMAGE_EXTRACT_AND_RUN=1 ./build/appimage/SpektraLab-Linux-*-x86_64.AppImage
```

## GitHub Actions CI & Releases

[`.github/workflows/linux-qt-appimage.yml`](.github/workflows/linux-qt-appimage.yml) runs on `ubuntu-24.04` for pushes/PRs to `main`, `v*` tags, and manual `workflow_dispatch`:

1. Provisions Qt `6.8.3`, `glslang-tools`, and Mesa lavapipe (`mesa-vulkan-drivers`).
2. Builds `SpektraLabQt` and runs CTest (`./build-linux-qt.sh --test`).
3. Validates `packaging/linux/spektralab-linux.desktop` and packages the `x86_64` AppImage.
4. Runs CLI (`--help`) and offscreen QML startup smoke tests against the AppImage.
5. Uploads `spektralab-linux-qt-x86_64-appimage` (`.AppImage` + `.sha256`) as a workflow artifact, and automatically publishes a GitHub Release with those assets on successful `main` and `v*` tag builds (PRs upload artifacts only).

## Repository Layout

| Path | Description |
|---|---|
| [`windows_UI/`](windows_UI/) | Cross-platform Qt 6 Quick/QML frontend (`SpektraLabQt`) and Qt tests |
| [`engine/`](engine/) | C++20 spectral engine, Vulkan compute shaders, `spk_desktop_host`, LibRaw integration, and POSIX `image_writer` |
| [`packaging/linux/`](packaging/linux/) | Desktop entry (`spektralab-linux.desktop`) and AppImage packaging script (`build-appimage.sh`) |
| [`build-linux-qt.sh`](build-linux-qt.sh) | One-step Linux Qt dependency bootstrap, CMake/Ninja build, and CTest runner |
| [`.github/workflows/linux-qt-appimage.yml`](.github/workflows/linux-qt-appimage.yml) | CI workflow for building, testing, and packaging the Linux Qt AppImage |
| [`app/SpektraLab/`](app/SpektraLab/), [`desktop/`](desktop/) | Upstream macOS (SwiftUI/Metal) and Tauri desktop sources |
| [`ARCHITECTURE.md`](ARCHITECTURE.md), [`AGENTS.md`](AGENTS.md) | Upstream engine architecture and engineering notes |

## Credits and Licences

**The SpektraLab engine is derived from [spektrafilm](https://github.com/andreavolpato/spektrafilm) by Andrea Volpato (GPL-3.0-or-later)**, and this repository is forked from [JamesQiu2005/SpektraLab](https://github.com/JamesQiu2005/SpektraLab). See [`license/NOTICE.md`](license/NOTICE.md) and [`engine/resources_product/NOTICE.md`](engine/resources_product/NOTICE.md) for full provenance.

| Component | Licence |
|---|---|
| Application and render engine | GPL-3.0-or-later ([`license/LICENSE`](license/LICENSE)) |
| spektrafilm film/paper profiles and print LUTs | CC BY-SA 4.0 ([`license/SPEKTRAFILM_LICENSE.txt`](license/SPEKTRAFILM_LICENSE.txt)) |
| [LibRaw](https://github.com/LibRaw/LibRaw) (`0.22.2`) | LGPL-2.1 (of LGPL-2.1 / CDDL-1.0) |
| `volk` (`engine/third_party/volk`) | MIT |
| `Vulkan-Headers` | Apache-2.0 OR MIT |
| `stb_image` / `stb_image_write` / `stb_truetype` | MIT / Public Domain |
| Qt 6 | LGPL-3.0 / GPL-3.0 |

## Trademark & Unofficial Fork Notice

This project (`spektralab-linux`) is an **unofficial** Linux Qt port/fork based on [SpektraLab](https://github.com/JamesQiu2005/SpektraLab) and is not endorsed by or affiliated with Guangzhou Songzi Intelligent Technology Services Co., Ltd. or the upstream SpektraLab project.

SpektraLab™ and the SpektraLab icon are managed by Guangzhou Songzi Intelligent Technology Services Co., Ltd. Film and paper names are their respective owners' trademarks and identify the published data from which profiles were built.
