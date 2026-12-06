<img width="1919" height="1029" alt="image" src="https://github.com/user-attachments/assets/45f7d388-8bd7-42d8-8eae-91a70991fd57" />

# PixPeek

**PixPeek** is a lightweight, native **Windows x64** image viewer and editor written in **C++17 + Win32** (zero Electron, zero Chromium, zero GPU driver overhead).

It distributes as a **single portable `PixPeek.exe`** (~7.4 MB) with all extended format decoders packed inside as compressed resources and extracted lazily on demand.

---

## Key Features

- **Ultra-fast & lean:** ~1.9 MB idle resident Working Set (no tray icon), ~10–12 ms file open handoff, clean 5-DLL static IAT (`advapi32`, `dwmapi`, `gdi32`, `kernel32`, `user32`).
- **20+ image formats:**
  - Built-in: PNG, APNG, JPEG, WebP (static & animated), GIF, BMP, TIFF (multipage), ICO, QOI, TGA, PCX, Netpbm (PBM/PGM/PPM), EMF.
  - Lazy plugins (embedded inside `PixPeek.exe`): **HEIC/HEIF**, **AVIF**, **Camera RAW** (CR2/CR3/NEF/ARW/DNG/ORF/RW2/RAF), **SVG/SVGZ**, **JPEG 2000** (JP2/J2K), **JPEG-LS**, **JPEG XL**, **PDF**, **ECW**.
- **Smooth navigation:** background neighbor preloader (`+1/-1/+2/-2`), fullscreen browsing (`←` / `→`) with top-left path & counter overlay, built-in Explorer folder/file panel (`Ctrl+E`), thumbnail browser (`T`), slideshow (`W`), and Windows Taskbar Jump List history.
- **Built-in editor (`F12`):** multithreaded brushes up to 5000 px, eraser, healing, clone stamp, styled live text, 12 analytic SDF vector shapes, exact 1:1 clipboard paste (`Ctrl+Shift+V`), crop, resize, color adjustments, and batch convert/rename (`B`).
- **UI:** Dark & Light themes, full **English** and **Russian** localization (switchable live in Settings), full EXIF/GPS & color statistics inspector (`I`).

---

## Build Requirements (Windows x64)

- **Windows 10 / 11 (x64)**
- **Visual Studio 2019 or 2022** (or Visual Studio Build Tools with **Desktop development with C++** + Windows 10/11 SDK)
- **CMake 3.20+**
- **Ninja** (or Visual Studio MSBuild generator)
- **Python 3.8+** (used during build by `cmake/pack_plugins.py` to compress plugin DLLs into `RCDATA` resources)
- **Git for Windows** (or Perl in `PATH` — required by `libaom` for AVIF; CMake auto-detects `Git\usr\bin\perl.exe`)
- **Internet connection** on first configure (CMake `FetchContent` downloads pinned third-party codec releases automatically; no third-party source copies are stored in this repository)

---

## Step-by-Step Build

Open **x64 Native Tools Command Prompt for VS** (or run `vcvars64.bat`) in the repository root:

```cmd
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Or using PowerShell (example for VS 2019 Build Tools — adjust the path for VS 2022 if needed):

```powershell
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build'
```

### Build Outputs

- **`build\bin\PixPeek.exe`** — the standalone single-file executable (~7.4 MB) with all 9 codec plugins embedded inside. You can copy this single file anywhere and run it without any companion DLLs.
- **`build\bin\plugins\pp_*.dll`** — the standalone plugin DLLs built before packing (useful if you want to distribute or override individual plugins manually).

### Optional CMake Flags

| Flag | Default | Description |
|---|---|---|
| `-DPIXPEEK_EMBED_PLUGINS=ON` | `ON` | Compress and embed all plugin DLLs into `PixPeek.exe` resources for single-file portability |
| `-DPIXPEEK_BUILD_PLUGINS=ON` | `ON` | Build extended format plugin DLLs (`OFF` builds a minimal core-only ~1.6 MB viewer) |
| `-DPIXPEEK_BUILD_TESTS=ON` | `ON` | Build unit tests (`m1_tests`, `m2_codec_tests`, `m34_editor_paste_tests`) |

---

## How the Single-File Executable Works

1. CMake builds the 9 extended codec plugins (`pp_heif`, `pp_avif`, `pp_raw`, `pp_svg`, `pp_jp2`, `pp_jls`, `pp_jxl`, `pp_pdf`, `pp_ecw`) as independent DLLs.
2. `cmake/pack_plugins.py` compresses each DLL with `zlib` (level 9), prefixes a 12-byte header (`PZDL` magic + uncompressed size + CRC32), and generates `embedded_plugins.rc` (`RCDATA` IDs `5001`–`5009`).
3. `rc.exe` compiles the resources directly into `PixPeek.exe`. Windows does not page unused `.rsrc` sections into RAM, so startup latency and idle memory are unaffected.
4. At runtime, when you open a format handled by a plugin:
   - PixPeek first checks `<exe_dir>\plugins\<name>.dll` (so any plugin can be overridden manually).
   - Otherwise, `PluginManager` extracts the compressed DLL on demand to `%LOCALAPPDATA%\PixPeek\plugins_cache\<CRC32>_<name>.dll` using a unique temporary file and CRC32 verification, loads it securely via `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)`, and unloads it on window close.
   - Stale cached DLLs with outdated CRCs are cleaned up automatically in a low-priority background thread after startup.

---

## Licenses & LGPL Plugin Substitution

- **PixPeek** is licensed under the **MIT License** (see [LICENSE](LICENSE)).
- Full third-party notices are in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt) and accessible in-app via **Help → About → Licenses**.
- **LGPL compliance (`libheif` / `libde265` / `LibRaw`):** `pp_heif.dll` and `pp_raw.dll` are dynamically loaded plugins using the ABI in [`include/PixPeekPlugin.h`](include/PixPeekPlugin.h). You can replace any plugin with your own modified build at any time by placing your DLL (and any companion DLLs such as `libde265.dll`) into a `plugins\` folder next to `PixPeek.exe`.
