# Play locally

Web 2.0 supports the US single-track disc (SLUS-00797). Use desktop Chrome
or Chromium with WebAssembly SIMD enabled. The build steps target Linux.
Use a fresh checkout so existing generated code and saves stay intact.

## MacBooks · no Terminal or installation

[Open the browser launcher](https://r4-web-launcher-97.bluishcypress64.chatgpt.site)
in an up-to-date desktop browser. Use Chrome if it is already available.
Use a trusted personal Web 2.0 build for live scaling. Opening the new
launcher with an older build keeps its original renderer and scale limits.
The public source ZIP and a BIN/CUE alone cannot start it.

1. If you already built in Codespaces, use its Explorer to download
   `index.js`, `index.wasm` and `index.data` from the same build folder
   (for example, `build-web-optimized/`). Keep the exact names in Finder.
   You can stop the Codespace after downloading.
2. On the launcher page, choose those three files together with Command-click.
   The JS runs as code. Only choose files you built or trust.
3. Start with **Graphics → Crisp** on an 8 GB Mac. Try **Balanced** for
   2× rendering and check speed during a race. Close other game tabs.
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

## Upgrade an existing Codespace from the browser

1. Open the Codespace where the previous build worked. Keep `generated/`,
   `bios-generated/` and the existing SDK. In Source Control, switch to
   `master` and choose **Pull**. Preserve any local edits if prompted.
2. From the Command Palette choose **Tasks: Run Task → R4: Rebuild web player**.
   This uses the Codespace's Emscripten SDK. It can find an activated SDK or
   one in `~/emsdk` or `../emsdk`. The task only runs when you select it.
3. Wait for **Ready**. Download the three files from the folder printed by
   the task, usually `build-web-optimized/` or `build/web/`. Open them in the
   launcher together. If you already serve that folder on port 8080, keep
   the existing port and hard-refresh the game tab to keep access to saves.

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

When serving the compiled page, keep `index.html`, `sunset.webp`, `index.js`,
`index.wasm` and `index.data` together. The public launcher supplies its
own page and cover image.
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
Choose a preset for immediate changes. **Advanced** contains more presets,
individual graphics settings, texture imports, the FPS meter and audio controls.
It starts collapsed each time you reopen the menu. Presets keep your picture
adjustments, audio and FPS preferences. Choosing a non-HD preset turns off
texture enhancement and keeps any loaded artwork available for later.

Settings persist on this origin. Web 2.0 changes the scale at a frame
boundary and preserves the current game. **Compare 1×** shows two seconds
of the original framebuffer followed by two seconds at your selected scale.
Try it during a race and watch the sloping edges of the car and road. The
game continues running during the comparison.

| Preset | 3D scale | Sampling |
| --- | --- | --- |
| Performance | 1× | Smooth |
| Pixel sharp | 1× | Nearest |
| Crisp | 1× | Retina fit |
| Balanced | 2× | Retina fit |
| High detail | 2× | Bilinear textures and smooth display |
| Ultra | 3× | Retina fit |
| Cinema | 3× | Bilinear textures and smooth display |
| Maximum | 4× | Retina fit |
| Ultra HD | 3× | Retina fit and Extended texture LOD |
| Maximum HD | 4× | Retina fit and All distances texture LOD |

The two HD presets appear when the loaded player supports texture LOD.
Pixel sharp, Crisp, High detail and Cinema are under **Advanced → More presets**.

The Graphics panel and expanded meter show the source frame and canvas
dimensions. A 320×240 scene at 2× produces a 640×480 frame. The larger
canvas and final CSS fit preserve the 4:3 aspect ratio. Retina fit smooths
only the last resize. Higher scales rasterize 4, 9 or 16 times as many
pixels. Movies retain their original detail, as do pre-rendered backgrounds
and texture artwork. Choose Crisp if the speed drops or audio breaks up.

For the sharpest 4× mode, choose **Maximum**. Its Retina fit uses the
browser for the final resize. Leave bilinear texture filtering off for
the faster nearest-texel path. The renderer keeps the full 4× grid and
uses WebAssembly SIMD for eligible triangles and display conversion.
Compare the same stretch of track at each setting. Click the meter and
watch **speed**, **Work**, **Draw** and the audio queue. The scale shown
in Graphics reflects the actual renderer, even when presentations are
skipped. If speed remains below 100%, try **Ultra** at 3×.

### HD textures and texture LOD

Rebuild the player to get **Graphics → Advanced → HD texture pack**. Choose **Ultra**
or **Maximum**, leave bilinear texture filtering off, then select an option
under **Texture LOD**. Original is the default. Nearby and Extended apply
2× edge-aware enlargement when a source texel covers at least one or
one-quarter of a native screen pixel respectively. All distances removes
that threshold. The estimate uses projected triangle area, so the same
texture can switch detail as the camera moves. This affects visible
surfaces only. The game still decides when to draw objects or swap models.

The player generates the enhanced pages from your own disc in memory.
Scale2x smooths diagonal edges but cannot recover artwork missing from the
source. To add detail, open **Custom PNG replacements** during a race.

1. Pick a recent texture page and choose **Save template**. The 512×512
   template contains the original page enlarged with nearest sampling.
2. Edit the artwork you want to replace, keeping the dimensions and the
   filename (for example, `r4-0123abcd.png`).
3. Choose **Load pack** and select up to 32 such PNG files together,
   each at most 2 MiB. A successful import replaces the previous set.
   Transparent areas retain original texels. Original cutouts and
   semi-transparency flags are preserved. **Clear pack** removes the
   imported images. Reopen your files after a page reload.

Only eligible 4-bit and 8-bit indexed triangles in the high-resolution
mirror use these pages. Sprites, movies, wrapped pages, texture windows
and 1× rendering keep the regular renderer. The cache holds 12 pages,
builds at most two per frame and checks each page on first use each frame.
Changes later in that frame can appear one frame late. Uncached surfaces
use original textures. Page IDs hash all decoded pixels, so a palette
change or other artwork on the same page can prevent a match. The player
keeps up to 32 recent templates locally in memory.

### Picture and motion

Adjust brightness, contrast, saturation, color and optional CRT scanlines
independently. Presets keep picture, audio and meter preferences. **Reset
graphics and audio** restores the initial settings. Blending can soften
repeated frames and leave trails. **Present every frame** disables adaptive
skipping. It cannot increase the source animation rate.

**Video decode** measures MDEC decode work averaged per simulated frame.
It is included in Work. Compare the same scene at 1× before enabling
enhancements. A zero audio queue with high Work and little Wait suggests
audio production is falling behind real time.

When the browser hides the game tab, the runtime pauses at a frame boundary
and pauses SDL audio. Returning resumes the game and starts a fresh timing
sample. Visible windows can still run simultaneously. Close other copies
when measuring performance.

Drop one CUE and all of its BIN tracks onto the launch card or use **Choose
disc files**. The picker matches filenames without regard to case and stages them
with the spelling used in the CUE.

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
cc -O3 -DPSX_ENABLE_BLOCK_CYCLES=1 -DPSX_NO_DEBUG_TOOLS=1 \
    -Ipsxrecomp/runtime/include -Ibuild/web/web-runtime/src -Ipsxrecomp/runtime/src \
    -ffunction-sections -fdata-sections web/test-scale.c \
    -Wl,--gc-sections -lm -o build/web/test-scale
build/web/test-scale
```

## Race photos and picture quality

Click **Capture** during play to save a single frame as your next launcher
cover. You can also use **Add photo** on the launch card to choose a PNG,
JPEG or WebP. The three most recent pictures stay in this browser at up to
960 pixels on the long edge. Choose a thumbnail to change the cover or
**Clear photos** to restore the illustration. Capture stops after one frame.
If capture is unavailable, use a screenshot from your device.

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

### Check high-resolution rendering

After configuring the web build, run the following with Emscripten and
Node.js available. Substitute `build-web-optimized` for `build/web` if
that is the directory configured above.

```sh
bash web/test-hires.sh build/web
```

The test compares the pinned renderer and the patched Wasm renderer at
2×, 3× and 4×. It covers flipped and clipped sprites, palette and texture
window addressing, transparency, overlapping copies, wraparound and
display conversion. A mismatch in the checksums fails the test. Timings
cover a synthetic 320×240 scene and exclude game simulation, audio and
the browser compositor. Compare timings on an idle machine.
