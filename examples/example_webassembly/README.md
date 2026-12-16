# HorusUI WebAssembly Demo

This builds the HorusUI demo with Emscripten, SDL3 and WebGL2 and runs it in the browser.

## Prerequisites

- [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) (emsdk) installed and activated
- CMake, Ninja (recommended) or another generator supported by Emscripten
- Ninja for the bundled Windows/Linux build scripts (falls back to the default generator if not found)
- Python for serving the generated files locally

If `EMSDK` is not already in your environment, set it to your emsdk folder before running the build script:

```
set EMSDK=C:\path\to\emsdk
```

or on Linux:

```
export EMSDK=/path/to/emsdk
```

## Building

Windows:

```bat
build_web.cmd
```

Linux:

```sh
sh ./build_web.sh
```

Or manually:

```sh
emcmake cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The output goes to `bin`:

- `example_webassembly.html` (self-contained: the wasm runtime and demo assets are embedded)

The theme files and fonts used by the demo are embedded at build time, so the demo's theme selector, icons and file based assets work directly from the virtual filesystem.

## Running

Open `bin/example_webassembly.html` directly in a WebGL2 capable browser; no web server is required.

If you need to serve it instead (for example to test over a network), run:

```sh
cd bin
python -m http.server 8000
```

Then open http://localhost:8000/.

## Notes

- The demo uses the SDL3 Emscripten backend and the WebGL2 / OpenGL ES 3 renderer path.
- Native file dialogs (for example the texture browse button) are not available in the browser; the web build stubs them out.
- Theme hot-reloading from disk is replaced by selecting a theme or pressing F5, which reloads the selected theme from the packaged files.
- Layout usable for docking is kept inside the single browser canvas.
