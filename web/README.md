# Play locally

Web 1.0 supports the US single-track disc (SLUS-00797). Use desktop Chrome
or Chromium with WebAssembly SIMD enabled. The build steps target Linux.
Use a fresh checkout so existing generated code and saves stay intact.

## MacBooks · no Terminal or installation

[Open the browser launcher](https://r4-web-launcher-97.bluishcypress64.chatgpt.site)
in an up-to-date desktop browser. Use Chrome if it is already available.
The launcher needs an existing, trusted personal Web 1.0 build. The public
source ZIP and a BIN/CUE alone cannot start it.

1. If you already built in Codespaces, use its Explorer to download
   `index.js`, `index.wasm` and `index.data` from the same build folder
   (for example, `build-web-optimized/`). Keep the exact names in Finder.
   You can stop the Codespace after downloading.
2. On the launcher page, choose those three files together with Command-click.
   The JS runs as code. Only choose files you built or trust.
3. Choose **Graphics → Performance** before selecting the disc. Use one
   game tab, especially on 8 GB Macs. Leave filtering, blending and forced
   presentation off. On 16 GB machines try High detail if speed stays near
   100%. Higher resolution quadruples the rendered pixel count.
4. Choose your own matching US BIN and CUE together. Use the on-screen
   Fullscreen and Controls buttons if macOS reserves the function keys.

The launcher reads selected files in your browser. Reopen the same link
in the same browser profile for saves. Saves from a Codespace URL stay
on that origin. Do not clear its data. A managed browser can restrict
file selection, WebAssembly or storage. Follow your device policy.

## First build

Install Git, Bash, a C++20 compiler, Make, CMake 3.20+, GNU patch and
Python 3.11+. On Ubuntu 24.04 run the following in a terminal.

```sh
sudo apt update
sudo apt install git build-essential cmake patch python3
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
./emsdk install latest
./emsdk activate latest
source ./emsdk_env.sh
cd ..
git clone --branch master https://github.com/nilskullenberg-stack/RidgeRacer4Recomp.git
cd RidgeRacer4Recomp
mkdir -p input
```

Copy your disc files into `input/`. Keep the BIN name exactly as written
in the CUE. From the repository root run the launcher.

```sh
bash web/play.sh
```

It checks the 621,421,920-byte BIN against the SHA-1 in game.toml, downloads
the pinned framework, builds both compilers, prepares OpenBIOS and game
sources locally, and builds the Release target. Allow several GB of free
disk space. Internet access is required for dependencies. On a low-memory
machine use `JOBS=2 bash web/play.sh`.

Open http://127.0.0.1:8080/ and choose both files. The server only listens
on your computer. Friends should use the public release link and their
own copy. Keep the server terminal open and stop with Ctrl+C. For future
sessions use `bash web/play.sh --serve` from the same folder.

## Rebuild or recover

If Emscripten compilation fails after generation, reactivate the SDK with
`source ../emsdk/emsdk_env.sh` if needed. With generated game and OpenBIOS
sources already in place, run the following from the repository root.

```sh
emcmake cmake -S . -B build/web -DCMAKE_BUILD_TYPE=Release
cmake --build build/web --target psx-runtime --parallel 4
python3 -m http.server 8080 --bind 127.0.0.1 --directory build/web
```

Open http://127.0.0.1:8080/index.html and select one CUE together with all
its BIN tracks. Keep their original filenames. The picker reads files into
the tab's memory under `/disc/`. Reloading clears them. Large discs require
enough free memory for the files and the runtime.

For an existing Codespace, reuse your build directory in all three commands
and keep the same forwarded port to retain access to browser saves. After a
source update, rerun configuration and compilation, then hard-refresh the
page (Command-Shift-R in Chrome on macOS). During play, **Graphics** shows
the active resolution and the Git revision recorded in Wasm at configuration
time. Archives without a Git checkout show `local`. If using the standalone
launcher, replace all three build files together after each rebuild.

Keep `index.html`, `index.js`, `index.wasm` and `index.data` together.
The data package contains OpenBIOS and `game.toml`. Retain the OpenBIOS
license when distributing the build. Keep disc images out of the build tree.

## Maintaining the port

`runtime.cmake` copies selected files into the build directory and applies
`runtime.patch` there. When updating the submodule, check the patch against
the new revision and configure a fresh build. The web target substitutes
`psx_fiber.c` for the POSIX fiber implementation. Frame pacing yields through
Asyncify, using a MessageChannel task when no timer delay is due.

The browser build includes `compiled-cpu.h` only in generated game shards.
It specializes deferred single-cycle charges and instruction-cache hits.
The runtime handles device deadlines, misses and exceptional timing modes.
Generated calls can still yield through device service and fiber switches.
Recheck the timing and interrupt paths when changing the framework pin.

The default configuration uses the software renderer. Requesting a WebGL2
context does not convert desktop GLSL shaders to GLSL ES.

## Browser menu

Click **Save states** or press **F2** (also in fullscreen). The game keeps
running. Save to one of 12 slots and wait for the saved confirmation before
reloading. Load replaces current progress and requires the HLE scheduler.
Open **Controls** to change physical keys. F2, F11 and Escape are reserved.

Browser slots use IndexedDB on the current origin. Reopen the same site
(including the port), select the same disc and use a compatible build.
Clearing site data removes saves and bindings. These slots are separate from
memory cards. Only saves made through the browser panel are persisted there.
The web build targets browsers with WebAssembly SIMD and bulk memory support.

## Frame and audio meter

The top-right meter updates about once per second. FPS counts runtime
presentations, including repeated images. Speed compares simulated vblanks
with the guest clock. A game that presents every other vblank can show
30 FPS at 100% speed. These readings do not measure monitor refresh.

Click the meter to expand it, including in fullscreen. Read it during a race
with the tab in front. Ignore the first interval after switching tabs.

- **Audio queue** measures buffered source audio at the sample time. The
  controller targets 180 ms before a pull. Each 2048-frame pull consumes
  roughly 43–46 ms at 48 or 44.1 kHz.
- **Underrun** measures missing output audio during the last interval.
  Low speed and rising underruns indicate the game is falling behind.
- **Dropped** measures source audio discarded when the ring overflows.
- **Max callback gap** measures the longest time between SDL pulls.
  Long gaps can indicate delayed browser callbacks even with a full queue.
  The counters cannot measure glitches downstream in the audio device.

Run `python3 web/test-panel.py` with Playwright and Chromium installed to
exercise the UI with simulated runtime data.

The expanded meter also splits elapsed time per simulated frame into **Draw**
(final display conversion and presentation), **Wait** (frame pacing yields,
including browser scheduling delays), and **Work** (everything else, including
guest execution and software rasterization). These are wall times, not GPU
timings. **Interpreted** counts dirty-RAM interpreter instructions per guest
frame. Compare readings before and after a slowdown. At 59.94 Hz the total
budget is about 16.7 ms.

After two slow samples the browser can omit one in three ordinary software
presentations if Draw costs at least 2 ms and 18% of Work plus Draw. Simulation, input and audio
continue on every tick. The meter shows how many presentations were omitted
in the last interval. The runtime backs off when speed does not improve or
full cadence fits again. Append `?frameskip=0` to disable this for comparison.

### Testing a CPU-heavy scene

For builds containing the web idle option, append `?idle=1` to the page
address before boot. This enables PSXRecomp's experimental polling loop
optimization for this session. It recognizes repeated register states and
advances guest devices to the next event boundary. The meter shows skipped
guest cycles per simulated frame. A zero reading means no savings from this
path in that sample. Compare the same scene for 30 seconds at 1× with
and without the query. Watch Speed and Underrun. Remove the query and
reload if timing, input or loading changes. The option defaults off.

## Graphics

Open **Graphics** before choosing the disc, or use F2 → Graphics in fullscreen.
Settings persist on this origin. Select 1× for performance or 2× to render
supported 3D scenes at double width and height. Choose the resolution before
loading the disc. Changes during a session take effect on the next launch.
Save progress before reloading. The meter shows the active renderer scale.
Recorded video still has its original detail.

The other options apply during play. Smooth scaling filters the final image.
Bilinear filtering samples neighbouring texture pixels in the software
renderer. Frame blending can soften repeated-frame motion in eligible 3D
scenes at the cost of possible trails. Present every frame disables adaptive
skipping. It cannot increase the source animation rate or make slow hardware
meet the 16.7 ms budget. Restore performance defaults to return to 1× with
smooth display scaling and adaptive presentation.

**Video decode** measures MDEC decode work averaged per simulated frame.
It is included in Work. Compare the same scene at 1× before enabling
enhancements. A zero audio queue with high Work and little Wait suggests
audio production is falling behind real time.

When the browser hides the game tab, the runtime pauses at a frame boundary
and pauses SDL audio. Returning resumes the game and starts a fresh timing
sample. Visible windows can still run simultaneously. Close other copies
when measuring performance.

Drop one CUE and all of its BIN tracks onto the launch card or use **Choose
files**. The picker matches filenames without regard to case and stages them
with the spelling used in the CUE.

**Performance** selects 1× with smooth scaling. **Pixel sharp** selects 1×
with nearest-neighbour scaling. **High detail** selects 2× with texture
filtering. These presets leave brightness, color, the FPS meter and audio
preferences alone. **Reset all settings on this page** restores those too.

Enable **Slow audio when the queue runs low** to trade pitch for fewer gaps
when simulation falls behind. Playback returns to normal as the buffer fills.
This setting is off by default. It cannot recover lost simulation time or
cover a long stall in the browser's audio callback.

## Local checks

With Python Playwright and Chromium installed, run the browser tests from
the repository root. The tests simulate the runtime and use synthetic files.
After configuring the web build, use a native C compiler for the audio and
CPU tests. The CPU test compares timing and cache state with the framework.

```sh
python3 web/test-panel.py
python3 web/test-local.py
cc -O3 -DPSX_ENABLE_BLOCK_CYCLES=1 -DPSX_NO_DEBUG_TOOLS=1 \
    -Ipsxrecomp/runtime/include web/test-cpu.c psxrecomp/runtime/src/psx_icache.c \
    -o build/web/test-cpu
build/web/test-cpu
cc -O3 -Ibuild/web/web-runtime/src web/test-audio.c -lm -o build/web/test-audio
build/web/test-audio
```

## Race photos and picture quality

Click **Capture** during play to save a single frame as your next launcher
cover. You can also use **+ Screenshot** on the launch card to choose a PNG,
JPEG or WebP. The three most recent pictures stay in this browser at up to
960 pixels on the long edge. Choose a thumbnail to change the cover or
**Clear photos** to restore the illustration. Capture stops after one frame.
If capture is unavailable, use a screenshot from your device.

**Crisp** keeps 1× rendering, uses nearest sampling during game presentation
and smooths the final fit to the screen. Try this first on an 8 GB Mac.
**HD Balanced** applies that display treatment to 2× rendering without
bilinear texture filtering or blending. This can still cost four times as
many rasterized pixels. Select the resolution before choosing the disc.
The optional 2× mode cannot restore detail missing from the original movies.

New builds use 1,024 fractional phases for 32-tap stereo resampling. This
adds 64 KiB of coefficient storage and keeps the tap count unchanged. Existing
builds retain their compiled audio implementation. Run the native audio
test above for a fixed-tone comparison and the simulated slowdown test.

Check software rendering parity on Linux after configuring the web build.
Both commands in the loop should emit the same digest. The timing on stderr
covers a synthetic rectangle workload, separate from browser frame times.

```sh
for src in psxrecomp/runtime/src build/web/web-runtime/src; do
  cc -O3 -I"$src" -Ipsxrecomp/runtime/src -Ipsxrecomp/runtime/include \
    -ffunction-sections -fdata-sections web/test-render.c \
    -Wl,--gc-sections -lm -o build/web/test-render || exit 1
  build/web/test-render | sha256sum
done
```
