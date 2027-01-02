# Play locally

Web 3.7 supports the US single-track disc (SLUS-00797). Use desktop Chrome
or Chromium with WebAssembly SIMD enabled. The build steps target Linux.
Use a fresh checkout so existing generated code and saves stay intact.

See [Web 3.7 changes, measurements and remaining work](WEB37.md).

## Web 3.7 · Quick setup

- Start with **Balanced** on an M2. Try **Retina** for a sharper picture
  without paying for 4× software rasterization. **Retina Plus** starts at
  3× and smooths edges. **Ultra** renders at 4× internally.
- **Battery Saver** limits eligible display updates to about 30 per second
  at full speed. Simulation, input and sound keep running. It exempts
  24-bit movies and forced updates. **Automatic** starts at 3×. It turns
  off costly effects first. When drawing looks cheap but CPU work stays
  high, the player briefly tests a lower resolution. It restores the
  previous scale if the change doesn't help. Select a fixed preset to
  keep one internal resolution.
- **Graphics → Advanced** holds display processing, fractional output scales,
  sharpening and manual profiles for menus, races and movies. Save and apply
  each look separately. Applying a look preserves audio and controls.
- For less memory use, click **Low-memory mode** before selecting files.
  This opens a fresh page. A worker runs the CPU and keeps up to 4 MiB of
  track data. Retina can use WebGL 2 when OffscreenCanvas is supported.
  WebGPU requires standard mode.
  Use **Standard mode** to return. Each mode stores its own preferences.
- On supported secure hosts, **Save player offline** caches the player,
  two cover images and notices. After confirmation reopen the same URL.
  Keep your own BIN/CUE. Browser storage may be evicted. To check for
  updates, click the button again from a fresh launch while online.
  When the launcher says **Update saved**, save your progress and close
  all player tabs. Reopen the player and check the version in the header.
  Clearing site data also removes local saves.
- Expand the meter to see estimated load, slow frames and audio pressure.
  Software rendering counts toward work. The CPU label is an estimate.
  Use the extended test with the same save slot for more reliable comparisons.
  It reloads that slot before each scale and replaces unsaved progress.
- **Graphics → Frame timing** shows the latest speed, work plus draw time,
  and audio gaps. A source gap means emulation ran short of samples. Output
  gaps alone point to browser playback. Try **Extra cushion** for occasional
  output gaps. Use **Copy diagnostics** to capture the current figures. If
  clipboard access is blocked, select the summary and press Cmd+C.
- The audio thread uses AudioWorklet when available, with SDL fallback.
  The expanded meter shows the worklet's output target. This is only
  part of the total audio queue. The reserve adapts to callback gaps.
  This cannot restore time lost when the emulated CPU falls behind.
- Save states use gzip when supported and beneficial. The player releases
  temporary files before compression and rolls back incomplete writes to
  keep the last successful save and preview together. Existing uncompressed
  slots remain readable.
  Older players cannot load compressed slots. Use a separate slot if you
  want to keep a save compatible with the previous player.

See [implementation and validation](WEB36.md) for test scope and remaining work.

## Web 3.2 · Audio

In **Graphics → Advanced → Motion & audio**, enable **Adapt audio to slow
frames**, then **Keep pitch during slowdowns**. The second option is off by
default. Both choices persist in this browser. The expanded meter shows
**Stretch** while the most recent callback used time stretching. Downloaded
benchmark reports include the same flag. The rate still measures how quickly
the queue is consumed, even when the music stays close to its original pitch.

The browser bridge uses waveform-similarity overlap-add on 2,048-frame
stereo callbacks. Both channels use the same offset. The previous overlap
fades into the normal stream when playback recovers. At steady full speed,
there is no search or copying. Other callback sizes use the original resampler.
The algorithm can repeat transients or sound grainy at low speeds. Turn off
**Keep pitch** to return to variable pitch while retaining adaptive buffering.

## Web 3.1

Start a race, open **Graphics → Test resolution** and keep driving.
For each scale the player discards a transition interval and collects five
roughly one-second reports. It ignores hidden tabs and 24-bit movies. Opening
a player menu cancels the test. Keep the scene comparable and avoid in-game
menus. The test ends early if average speed falls below 80%.

The recommendation uses the highest tested scale averaging at least 98.5%
speed, with no sample below 97%, no recorded underruns or skipped presents,
and no reported audio rate below 97%. When none passes, try 1×. **Use** sets
a fixed scale. Otherwise the original settings return. **Download report**
exports a local JSON file with the timing samples. No disc data is included.

**Graphics → Advanced → Game volume** persists in this browser and ramps
over one output buffer. At 100% the normal audio stream passes unchanged.
The renderer compares HD cache rows in 64-byte groups on WebAssembly SIMD.

## Adaptive resolution and telemetry

- For 2× through 4×, **Graphics → Adaptive resolution** treats your selected
  scale as a ceiling. After three slow reports (two below 70% speed) it first reduces texture detail,
  filtering or blending. Where rendering pressure is likely it can reduce
  the internal scale one level at a time, down to 1×. A five-report cooldown and eight consecutive reports
  with enough headroom guard against repeated resizing. It pauses adjustment
  in menus opened with F2, during comparisons and during 24-bit movies.
  The lower scale is temporary. Disable the checkbox for a fixed scale.
- Expand the meter to see **Frame time p95**. It covers the 95th percentile
  of wall-clock intervals between simulated frames in the last reporting
  window (up to 128 intervals), including pacing. **Audio rate** is the
  adaptive playback multiplier at the most recent callback. At 100% there
  is no adaptive pitch reduction. A zero underrun count alone does not
  establish full-speed playback.
- New saves include a small preview of the last displayed software frame
  when available. Older slots can still be listed without an image.
- The player reads large tracks in 8 MiB slices and releases unsuccessful
  loads. Keep enough memory free for a complete copy of the disc in the tab.

## MacBooks · no Terminal or installation

[Open the browser launcher](https://r4-web-launcher-97.bluishcypress64.chatgpt.site)
in an up-to-date desktop browser. You can select files while the player loads.
Click **Choose disc files**, then Command-click your US BIN and CUE in the
same dialog. Keep the BIN filename exactly as it appears inside the CUE.
You can also drag both files onto the launcher together.

The default player interprets game code directly from your local disc.
No index files, installation or Codespace are required. Start with the
Performance preset. Interpreted gameplay may be slower than a personal build.

If you already have a recompiled player, choose **Use a personal build**
or [open the optional file loader](https://r4-web-launcher-97.bluishcypress64.chatgpt.site/personal.html).
Only this mode asks for a matching trusted set of `index.js`, `index.wasm`
and `index.data` before choosing your disc.

The launcher reads selected files in your browser. Reopen the same link
in the same browser profile for saves. Saves from a Codespace URL stay
on that origin. Do not clear its data. A managed browser can restrict
file selection, WebAssembly or storage. Follow your device policy.

## Controllers and local multiplayer

In the hosted disc player, choose **Controls → Local players** before starting a match.
Connect a standard browser gamepad via USB or Bluetooth and press a button in
the active tab. Use the D-pad or left stick for digital movement. The lower
face button accelerates, the left brakes and the right confirms. Shoulder
buttons shift. A D-pad direction takes priority over stick input on that axis.

Choose keyboard vs controller, two controllers or shared keyboard. Then
select **Two Player Battle** in the game. This is same-device split-screen.
On a shared keyboard, Player 2 uses I/J/K/L for movement, U/O for acceleration
and braking, P for confirm and ] for Start. Those keys take priority over
custom Player 1 bindings. Some keyboards cannot register every combination.

The choice is saved per browser. Return to single player to disconnect the
second virtual port. The previous player and older personal builds lack
the new input bridge and need a rebuild for these options.

## Optional personal build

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
   the task, usually `build-web-optimized/` or `build/web/`. Open them together via
   **Use a personal build**. If you already serve that folder on port 8080, keep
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

When serving the compiled page, keep `index.html`, `apex.webp`, `paddock.webp`, `index.js`,
`index.wasm` and `index.data` together. The public launcher supplies its
own page and cover image.
The data package contains OpenBIOS and `game.toml`. Retain the OpenBIOS
license when distributing the build. Keep disc images out of the build tree.

## Building the hosted player

For maintainers only. In a fresh checkout with the prerequisites above,
initialize submodules, build the BIOS compiler and generate OpenBIOS.
No game files are needed. Use the Emscripten ports directory from your
active SDK (set `EM_PORTS` to its absolute path if needed).

```sh
git submodule update --init --recursive
cmake -S psxrecomp/recompiler -B build/tools -DCMAKE_BUILD_TYPE=Release -DPSXRECOMP_ENABLE_CHD=OFF
cmake --build build/tools --target psxrecomp-bios --parallel 2
PSXRECOMP_BIOS_BUILD="$PWD/build/tools" bash psxrecomp/tools/regen_bios.sh --config bios/OpenBIOS.toml
mkdir -p bios-generated
ln -s ../psxrecomp/generated/OpenBIOS_{full,dispatch}.c bios-generated/
emcmake cmake -S . -B build/disc -DR4_DISC_ONLY=ON -DPSXRECOMP_BIOS_STEMS=OpenBIOS -DCMAKE_BUILD_TYPE=Release
cmake --build build/disc --target psx-runtime --parallel 2
python3 web/stage-disc.py build/disc build/hosted "$EM_PORTS"
```

Run `python3 web/test-disc-only.py build/hosted` with Chromium, Playwright,
Pillow and pycdlib installed to test a synthetic disc. Publish only the
staged files from `build/hosted`. The staging
script checks the generated source manifest, BIOS registry and preload, and
copies the license notices. Keep the noncommercial license terms in mind.
Never stage the output of a personal game build.

### Slow intro movies

In **Graphics → Advanced**, **Help slow movies keep pace** is on by default
for the disc player. The expanded meter shows **Movie assist** during CPU
overload. A low audio rate with a nonempty queue and zero missing audio
means that playback has slowed with emulation. Extra buffering won't
recover that time.

After two consecutive slow reports during 24-bit playback, the player can
give the interpreted CPU fewer instructions per tick. Device clocks keep
their usual rate. The player can now go above +3 to a maximum of +8 extra
cycles per instruction while the video decoder is active. At +3 the
player measures the rate of decoder commands per guest tick. If the rate
falls below 60% of that reference for two reports or no commands arrive
for 18 ticks, **Decoder protection active** indicates a return to the +3
limit. This measures decoder activity and cannot verify audiovisual sync.

This can sacrifice movie frames. Turn off the setting if a movie stutters,
stalls or falls out of sync. The player clears the adjustment on leaving
24-bit playback, disabling assist, saving, loading or resuming a hidden tab.

### Comparing disc-only builds

Use the same Chromium version and machine, with one test running at a time.
Run each command against both staged directories. Repeat in reverse order
to check for background load and warm-up effects.

```sh
python3 web/test-disc-only.py build/hosted --benchmark stream --worker
python3 web/test-disc-only.py build/hosted --benchmark stream --assist --cpu-throttle 5
python3 web/test-disc-only.py build/hosted --benchmark movie --scale 2
python3 web/test-disc-only.py build/hosted --benchmark busy
python3 web/test-disc-only.py build/hosted --benchmark busy --assist
python3 web/test-disc-only.py build/hosted --benchmark busy --assist --cpu-throttle 3
python3 web/test-disc-only.py build/hosted --benchmark memory
python3 web/test-disc-only.py build/hosted --benchmark cadence --worker --windows 8
python3 web/test-disc-only.py build/hosted --benchmark scratch --worker --windows 75
python3 web/test-disc-only.py build/hosted --benchmark store --worker
python3 web/test-disc-only.py build/hosted --benchmark load --worker
python3 web/test-disc-only.py build/hosted --benchmark load --worker --webgl startup --scale 4 --windows 10
python3 web/test-disc-only.py build/hosted --benchmark load --worker --webgl switch --scale 4 --windows 10
python3 web/test-disc-only.py build/hosted --benchmark bands --worker --bilinear --scale 2
python3 web/test-disc-only.py build/hosted --benchmark triangles --worker --scale 3 --windows 12
python3 web/test-disc-only.py build/hosted --benchmark calls --worker --windows 30
python3 web/test-disc-only.py build/hosted --benchmark compare
python3 web/test-disc-only.py build/hosted --benchmark branches
python3 web/test-disc-only.py build/hosted --benchmark poll
python3 web/test-disc-only.py build/hosted --benchmark quads --scale 4
python3 web/test-disc-only.py build/hosted --benchmark quads --scale 4 --bilinear
python3 web/test-disc-only.py build/hosted --benchmark sprites --scale 4 --bilinear
```

Use `--webgl startup` to verify that the disc-only player boots the BIOS
in SDL at native resolution and switches to the selected scale and WebGL 2
at game entry. This avoids scaling the high-resolution boot animation.
Loading a state also ends this delay, and the player waits at most 600
vertical blanks if it never recognizes the entry point. For comparisons
with older versions, `--webgl switch` selects WebGL 2 once the test image
appears. Both tests check the active scale and report upload counters.
The load test holds a single image on screen while the CPU runs, so it
can measure the cost of detecting duplicate frames. Use
`--benchmark bands` for filtered geometry. Recordings use native output.

The cadence test changes a 24-bit picture approximately once per two
vertical blanks while running a RAM loop. The `reused` field counts exact
repeats per reporting interval. A higher count means fewer redundant
SDL uploads. Always check speed, CPU instructions and the audio counters
alongside it. The stream test exercises the video decoder separately.

The scratch test runs the memory loop against the PSX scratchpad. The store
test writes a result in a conditional branch delay slot each iteration.
Both check the expected instruction budget and reject idle skipping. For
sustained measurements, use `--windows` to collect 6 to 600 one-second
reports after warmup. Compare early and late samples from the same run to
spot slowdowns that a single median can hide.

The stream test issues 24-bit MDEC commands to decode a synthetic flat
macroblock between RAM loops with a shift instruction in a branch delay
slot. The `--worker` flag uses the streaming backend. This omits the
main-thread CPU estimate because it excludes the worker. CPU throttling
is available only in main-thread tests. Run without `--assist` for a
fixed guest instruction budget. The stream test uses a static display
and does not simulate a retail cinematic or continuous disc reads.

The busy test keeps the 24-bit display active and writes to RAM in a loop
so idle detection cannot fast-forward it. Run without assist to compare
raw throughput at fixed work. With assist, compare instruction counts as
well as speed. This test also switches the setting off and checks that
normal timing returns. Neither test decodes actual video.

If Movie Assist never activates, use `--cpu-throttle 3` to slow Chromium's
main thread after boot. This leaves eight warm-up reports for the controller
to settle. Check `movie_stall` and `instructions` for each sample. Compare
runs at the same wait count to separate CPU savings from changes in guest
work. Throttling is local to the benchmark session.

These tests boot an original test program at the configured game entry PC.
They verify that a JAL delay slot reads the new link, that J leaves the link
register at zero after the return slot clears it, and that the jump slot
runs exactly once. A call also replaces a trap at its own target with a
return instruction in the delay slot. The tests change a return delay slot in RAM between
cross-page calls and check word loads and conditional branches before
drawing. The movie test puts the display in 24-bit mode, checks that scanout
stays at native resolution and polls a stable RAM word. It measures waiting
and scanout only. It does not play or decode an actual movie. The memory
test loops over cached loads, stores and integer operations. The calls test
stresses jumps, conditional branches and returns. The compare test checks
signed and unsigned bounds before drawing, including sign extension of
the SLTIU immediate. It then accumulates comparison results for a changing
counter. A store replaces the following trap before execution to check that
the interpreter fetches modified code. The branches test alternates between
two distinct targets without stores and requires full instruction retirement.
The poll test repeatedly checks a stable word and requires
idle skipping to activate. The quads test submits
textured draw packets between bounded memory loops and checks the result
in the browser. The bands and sprites tests check stripe order in the
displayed image, using an indexed polygon and a direct-color rectangle
respectively. The triangles test draws a striped triangle that cannot use
the rectangular sprite shortcut. It checks for stripes inside and the
background color beyond the diagonal. All four drawing tests support
`--bilinear` and check the active filter after boot when it is requested.
The load test reads a changing RAM word in the delay slot of a branch.
Use `--scale 1` through `--scale 4` to isolate internal
resolution from other preset options. By default each test reports six samples
after warm-up as JSON. Compare median `work_ms` at the same interpreted
instruction count. `speed` is a fraction of real time. These synthetic workloads
do not measure music quality or actual race FPS.

When Chromium exposes its thread clock, the top-level `thread_ms_per_tick`
estimates renderer main-thread CPU time per emulated NTSC tick. It divides
the thread time accumulated over the six reporting intervals by estimated
ticks from the mean speed and wall time. This includes browser work on that
thread and excludes GPU process time. Compare multiple runs on the same host.

### Comparing interpreter changes

Release builds of the disc-only player use LLVM link-time optimization
for the interpreter and seven runtime dependencies. This lets LLVM inline
small helpers across files while keeping the BIOS and frontend out of
the optimization pass. The scheduler, Asyncify and guest clock stay enabled.

For a repeatable comparison, stage both builds, close competing tabs and
run the following on the same machine. Repeat in reverse order to check
for thermal or background load effects.

```sh
for workload in busy calls memory; do
  for build in baseline candidate; do
    python3 web/test-disc-only.py "build/$build" --benchmark "$workload" > "$build-$workload.json" || exit 1
  done
done
```

The busy test disables movie assistance. Check that `movie_stall` and
`idle_cycles` stay at zero and compare `instructions` before interpreting
the change in `work_ms`. Check `wait_ms` separately because the browser
can spend extra time waiting after the CPU finishes early.

## Maintaining the port

`runtime.cmake` copies selected files into the build directory and applies
`runtime.patch` there. When updating the submodule, check the patch against
the new revision and configure a fresh build. The web target substitutes
`psx_fiber.c` for the POSIX fiber implementation. Frame pacing yields through
Asyncify, using a MessageChannel task when no timer delay is due.

The hosted build has no generated game code. After the BIOS transfers
control, the runtime clears the dirty-page bitmap. Disc-only mode keeps
application RAM in the interpreter even when those bits are clear, so
straight-line execution can continue locally. Kernel RAM, ROM and exits
to the caller keep their standard checks. The interpreter skips native
game entry lookups in this mode. Keep the adapter linked for BIOS dispatch.

The browser build includes `compiled-cpu.h` only in generated game shards.
It specializes deferred single-cycle charges and instruction-cache hits.
The runtime handles device deadlines, misses and exceptional timing modes.
Generated calls can still yield through device service and fiber switches.
Recheck the timing and interrupt paths when changing the framework pin.

The default configuration uses the software renderer. Requesting a WebGL2
context does not convert desktop GLSL shaders to GLSL ES.

### Measuring screen updates

For movie output, check the original scalar conversion against the SIMD
helper and test repeat detection separately. The row benchmark uses Node
user CPU time. It excludes video decoding and texture uploads.

```sh
emcc -O3 -msimd128 web/test-movie-row.c -o /tmp/r4-row.js
node /tmp/r4-row.js
em++ -O3 -msimd128 web/test-present-cache.cpp -o /tmp/r4-cache.js
node /tmp/r4-cache.js
```

Retina and other GPU output modes compare packed frames in WebAssembly
before uploading the smallest rectangle that contains every changed
pixel. The comparison handles 16 RGBA pixels per iteration, with smaller
steps at the edges. A single snapshot grows on demand up to 5 MiB and
is released on presenter shutdown. Padded frames, larger surfaces and
builds without the helper use the JavaScript comparison. SDL keeps its
own display path.

Run the same comparisons against a recording presenter with Node and
Emscripten. The two timing columns give median milliseconds per frame
for JavaScript and WebAssembly. They exclude GPU transfer and rendering.

```sh
emcc web/scanout.c -O3 -msimd128 -mbulk-memory -sMODULARIZE \
  -sWASM_ASYNC_COMPILATION=0 -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH \
  --no-entry -sEXPORTED_FUNCTIONS=_malloc,_free -o /tmp/r4-diff.js
node web/test-dirty-rect.js --bench --wasm /tmp/r4-diff.js
```

## Browser menu

Click **Save states** or press **F2** (also in fullscreen). The game keeps
running. Save to one of 12 manual slots and wait for the saved confirmation before
reloading. Load replaces current progress and requires the HLE scheduler.
**Backups & storage** can export a slot, import a trusted .r4save into
an empty slot or enable a backup before loading. Option or Alt + S and L
save and load the latest rotating snapshot. Autosave shares these three
slots. Download important saves before clearing site data.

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

The disc-only browser player detects guest loops waiting for events.
It requires repeated matching registers and cycle counts without CPU stores
or memory-mapped I/O. It skips whole iterations, then executes the iteration
that crosses the next observable event normally. Changing counters do not
qualify. Expand the meter to see **Idle skip** in guest cycles per tick.
Zero means no work was skipped in that sample.

For comparison, append `?idle=0` to the URL before boot. Use this option if
loading, input or timing changes. Personal builds retain their configured
default and can opt in with `?idle=1`. Use the same scene and settings when
comparing **Work**, **Speed** and **Underrun**.

## Graphics

Open **Graphics** before choosing the disc, or use F2 → Graphics in fullscreen.
Choose a preset for immediate changes. **Advanced** contains more presets,
individual graphics settings, texture imports, the FPS meter and audio controls.
It starts collapsed each time you reopen the menu. Presets keep your picture
adjustments, audio and FPS preferences. Choosing a non-HD preset turns off
texture enhancement and keeps any loaded artwork available for later.

Settings persist on this origin. The player changes the scale at a frame
boundary and preserves the current game. **Compare 1×** shows two seconds
of the original framebuffer followed by two seconds at your selected scale.
Try it during a race and watch the sloping edges of the car and road. The
game continues running during the comparison.

| Preset | 3D scale | Sampling |
| --- | --- | --- |
| Automatic | 1–3× | Adaptive effects and resolution |
| Battery Saver | 1× | Alternate eligible display updates |
| Performance | 1× | Smooth |
| Retina | 2× | GPU upscale to 4× |
| Retina Plus | 3× | GPU upscale to 4× with edge smoothing |
| Pixel sharp | 1× | Nearest |
| Crisp | 1× | Retina fit |
| Balanced | 2× | Retina fit |
| High detail | 2× | Bilinear textures and smooth display |
| High | 3× | Retina fit |
| Cinema | 3× | Bilinear textures and smooth display |
| Ultra | 4× | Retina fit |
| Ultra HD | 3× | Retina fit and Extended texture LOD |
| Maximum HD | 4× | Retina fit and All distances texture LOD |

The two HD presets appear under **Advanced → More presets** when the loaded player supports texture LOD.
Pixel sharp, Crisp, High detail and Cinema are under **Advanced → More presets**.

For smoother textures, try **High detail** first. It keeps the internal
scale at 2×. The player filters four pixels together on eligible triangles
and sprites. Web 3.7.4 also reuses decoded texels along each filtered
sprite row. For sharper edges on distant textures, use an HD
preset instead. Bilinear filtering pauses HD texture generation.

The Graphics panel and expanded meter show the source frame and canvas
dimensions. Starting with Web 3.7.7, the **Renderer** line also shows the
active internal scale and texture filter during gameplay. A GPU reset
preserves the chosen filter. A 320×240 scene at 4× produces a 1280×960 frame. Once the
display mode settles, the canvas matches that frame, saving an extra
stretch to 2560×1920. A 640×480 scene can still use all 2560×1920 pixels
at 4×. CSS fits the canvas to the screen at 4:3. Retina fit smooths
only the last resize. Higher scales rasterize 4, 9 or 16 times as many
pixels. Movies retain their original detail, as do pre-rendered backgrounds
and texture artwork. Choose Crisp if the speed drops or audio breaks up.

For the sharpest 4× mode, choose **Ultra**. Its Retina fit uses the
browser for the final resize. Leave bilinear texture filtering off for
the faster nearest-texel path. The renderer keeps the full 4× grid and
uses WebAssembly SIMD for eligible triangles and display conversion.
Compare the same stretch of track at each setting. Click the meter and
watch **speed**, **Work**, **Draw** and the audio queue. The scale shown
in Graphics reflects the actual renderer, even when presentations are
skipped. If speed remains below 100%, try **High** at 3×.

### HD textures and texture LOD

Open **Graphics → Advanced → HD texture pack**. Choose **High**
or **Ultra**, leave bilinear texture filtering off, then select an option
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
3. Choose **Load pack** and select up to 64 such PNG files together,
   each at most 2 MiB. A successful import replaces the previous set.
   Transparent areas retain original texels. Original cutouts and
   semi-transparency flags are preserved. **Clear pack** removes the
   imported images. Reopen your files after a page reload.

Only eligible 4-bit and 8-bit indexed triangles in the high-resolution
mirror use these pages. Sprites, movies, wrapped pages, texture windows
and 1× rendering keep the regular renderer. The cache holds 24 pages,
builds at most two per frame and evicts pages after 180 unused frames.
Writes invalidate overlapping texture and palette data. A filtered 256×256
level reduces shimmer on distant surfaces. Uncached surfaces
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

Enable **Adapt audio to slow frames** to reduce gaps
when simulation falls behind. Playback returns to normal as the buffer fills.
New profiles enable this by default. Saved preferences still apply. It cannot recover lost simulation time or
cover a long stall in the browser's audio callback.

## Interpreter checks

After configuring a web build in `build/web`, test arithmetic, register
dependencies, cycle deadlines and fallback guards against the runtime headers.

```sh
emcc -O3 -msimd128 -mbulk-memory -sASYNCIFY -DPSX_ENABLE_BLOCK_CYCLES=1 \
    -DPSX_NO_DEBUG_TOOLS=1 -DR4_DISC_ONLY=1 -Ipsxrecomp/runtime/include \
    -Ibuild/web/web-runtime/src -Ipsxrecomp/runtime/src web/test-interp.c \
    -o build/web/test-interp.js
node build/web/test-interp.js
emcc -O3 -msimd128 -mbulk-memory -sASYNCIFY -DPSX_ENABLE_BLOCK_CYCLES=1 \
    -DPSX_NO_DEBUG_TOOLS=1 -DR4_DISC_ONLY=1 -Ipsxrecomp/runtime/include \
    -Ibuild/web/web-runtime/src -Ipsxrecomp/runtime/src web/test-stores.c \
    -o build/web/test-stores.js
node build/web/test-stores.js
emcc -O3 -msimd128 -mbulk-memory -sASYNCIFY -DPSX_ENABLE_BLOCK_CYCLES=1 \
    -DPSX_NO_DEBUG_TOOLS=1 -DR4_DISC_ONLY=1 -Ipsxrecomp/runtime/include \
    -Ibuild/web/web-runtime/src -Ipsxrecomp/runtime/src web/test-edges.c \
    -o build/web/test-edges.js
node build/web/test-edges.js
```

After a RAM branch, the disc interpreter can finish interrupt bookkeeping
directly when no interrupt, cycle batch or maintenance check needs service.
A changed target, store or device access invalidates the old idle snapshot.
Repeated polls still enter the regular detector. Every 64th fast check goes
through the original handler so queued save requests remain visible.

For aligned RAM word loads, the interpreter can reserve the maximum eight
cycles in the current batch and charge only the cycles actually consumed.
When the charge might reach a device deadline, it uses the original timed
load instead. The test checks all base and destination register pairs
against the framework.

The disc interpreter groups consecutive integer operations and ordinary
aligned RAM accesses within a page. It still checks each instruction's
cache tag, timing and register dependencies. It fetches the next word
after committing a store, so changes to code take effect immediately.
In the disc player, up to 16 blocks can run together across local branches
when the interrupt check finishes immediately. The next instruction is
read from the target after the delay slot, even across pages. An interrupt,
maintenance check, return to the caller or possible overlay handoff sends
control back to the dispatcher. Standalone delay slots still execute one
instruction. When extra waits are active, Movie Assist can group safe
operations, including a branch and its delay slot. Each instruction keeps
its own wait. A failed fast path restores pending charges and leaves the
next instruction to the regular scheduler.

The short store path requires the standard memory callback and an ordinary
application RAM address. Kernel memory, cache isolation, watched pages,
text guards and custom handlers use the normal write callback. The store
test checks mirrored addresses, observer calls and fallback conditions.

When a RAM load leaves cycles pending, a subsequent integer operation
can still use the fast path. An absorbed instruction leaves the batch
pending. A charged instruction publishes it only when the combined cost
stays strictly below the device deadline. At the deadline the original
decoder handles service. The test compares the clock, pending cycles and
registers against the runtime's `interp_cyc_step` for batches of 1–63 cycles.

Use `python3 web/test-disc-only.py STAGED_DIRECTORY --benchmark poll` for a
synthetic RAM wait loop. The memory, calls and quads workloads check that
active work still runs. These tests need Chromium, Playwright, pycdlib and Pillow.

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
cc -O3 -Ibuild/web/web-runtime/src web/test-pitch.c -lm -o build/web/test-pitch
build/web/test-pitch
cc -O3 -DPSX_ENABLE_BLOCK_CYCLES=1 -DPSX_NO_DEBUG_TOOLS=1 \
    -Ipsxrecomp/runtime/include -Ibuild/web/web-runtime/src -Ipsxrecomp/runtime/src \
    -ffunction-sections -fdata-sections web/test-scale.c \
    -Wl,--gc-sections -lm -o build/web/test-scale
build/web/test-scale
```

## Race photos and picture quality

**Switch cover** changes between the overhead cars and the paddock portrait.
The player remembers your choice locally and only fetches the selected art.
Saved photos take priority over either illustration.

Click **Capture** during play to save a single frame as your next launcher
cover. You can also use **Add photo** on the launch screen to choose a PNG,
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

To isolate a change in `web/hires.h` against a revision with the same
renderer interface, use `bash web/compare-hires.sh build/web v3.7.7 --paired`.
This compiles the same renderer with both headers. It alternates the order
of the two builds in Node and verifies the last image of every batch.
It reports median process CPU time in ms per frame, the percent change
in those medians, the median change within a pair and how often the new
build finished faster across 15 measured pairs after four warm-up pairs.
Use `--renderer` when comparing changes to the renderer patch as well.
