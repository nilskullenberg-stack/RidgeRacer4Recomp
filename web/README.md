# Browser build

Initialize the pinned submodule and generate the game and OpenBIOS C sources
as described in the root README. Use an activated Emscripten SDK, CMake 3.20+
and GNU patch. Run these commands from the repository root.

```sh
emcmake cmake -S . -B build/web -DCMAKE_BUILD_TYPE=Release
cmake --build build/web --target psx-runtime --parallel 4
python3 -m http.server 8080 --bind 127.0.0.1 --directory build/web
```

Open http://127.0.0.1:8080/index.html and select one CUE together with all
its BIN tracks. Keep their original filenames. The picker reads files into
the tab's memory under `/disc/`. Reloading clears them. Large discs require
enough free memory for the files and the runtime.

Keep `index.html`, `index.js`, `index.wasm` and `index.data` together.
The data package contains OpenBIOS and `game.toml`. Retain the OpenBIOS
license when distributing the build. Keep disc images out of the build tree.

## Maintaining the port

`runtime.cmake` copies selected files into the build directory and applies
`runtime.patch` there. When updating the submodule, check the patch against
the new revision and configure a fresh build. The web target substitutes
`psx_fiber.c` for the POSIX fiber implementation. Frame pacing yields through
Asyncify, including a zero-delay yield for frames that bypass pacing.

The default configuration uses the software renderer. Requesting a WebGL2
context does not convert desktop GLSL shaders to GLSL ES.
