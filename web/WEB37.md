# Web 3.7

[Latest measurements and changes for Web 3.7.10](#web-3710)

The [public player](https://r4-web-launcher-97.bluishcypress64.chatgpt.site)
takes the matching US BIN and CUE. No index files or installation are needed.
If an offline copy still shows the old version, open the player while online,
close all its tabs and reopen it. Clearing browser storage removes saves.

## Set up a MacBook

1. On an 8 GB Mac, start in [Low-memory mode](https://r4-web-launcher-97.bluishcypress64.chatgpt.site/?worker=1).
   The CPU runs in a dedicated worker. The disc cache is limited to 4 MiB.
   Try **Balanced** or **Retina**. Both start at 2× internal resolution.
   Retina upscales the result on the GPU when WebGL 2 is available.
   Compare with **Ultra** only if you have headroom. It draws four times as
   many internal pixels as 2×. Movies keep their native resolution.
2. In a race, save your progress. Run **Graphics → Optimize My Mac** in
   the foreground. A saved slot makes runs more comparable. Choosing one
   reloads it for each scale and replaces unsaved progress. Live tests
   measure whatever scene you drive through. The extended test applies a
   passing scale and keeps a recommendation for the selected scene and
   player mode. Open a menu to stop the test.
3. Run **Stress test** for 30 seconds, 2 minutes or 5 minutes on the busiest
   section. Use **Download report** and **Compare results** to check another
   setup. Keep the same slot, scene, player mode and graphics settings.
   A report contains timing samples and configuration, without the disc or
   snapshot. A short run may miss slowdowns later in the session.
4. If settings are causing trouble, open [safe mode](https://r4-web-launcher-97.bluishcypress64.chatgpt.site/?safe=1).
   It starts at 1× and keeps the main graphics settings temporary. It still
   uses the normal save database. Return to the regular URL to restore the
   usual graphics settings.

## Read the meter

Simulation speed near 100% is the goal. The counter includes identical
frames reused by the player. The extra submitted FPS estimate in the
report excludes those. Neither value measures unique game animation frames.
At 59.94 Hz a tick takes about 16.7 ms.

Open **Graphics → Advanced → Performance, audio and accessibility**.

- **Profile drawing and CPU cache** adds timing overhead. Turn it on briefly.
  Raster time is part of Work. Other work includes the interpreter and device
  emulation. Draw covers presentation, including the time spent submitting
  the frame. It cannot measure asynchronous GPU completion.
- **Two-way instruction cache** is an experiment for the disc-only player.
  It lets two decoded blocks share an index. Compare conflicts and secondary
  hits, then rerun the same scene with profiling off. A hit still checks
  instruction words against memory. Keep the default unless your test improves.
- **Output reserve** sets a floor on the adaptive AudioWorklet target.
  Responsive uses 18 ms, Adaptive 28 ms and Extra cushion 72 ms. Observed
  callback gaps can raise the target up to 120 ms. The player sends 2,048
  stereo frames at a time, so actual queue lengths can exceed the target.
  A source gap indicates the emulation side ran short of samples. An output
  gap indicates the worklet ran dry. The two may overlap. Try extra cushion
  for occasional output gaps. For sustained low speed, compare 1× with
  2× and check Work. Buffering cannot recover missing simulation time.

Drag the meter to a corner or choose a compact display. Option or Alt with
1, 2 or 3 selects Performance, Balanced or Retina. Hold Option or Alt with B
to compare native output. F2 opens the menu even with the toolbar hidden.

## Save protection and controllers

- Keep important progress in a manual slot. Under **Backups & storage**,
  rename, pin or download it. A .r4save file contains your private state.
  Import your own backups into an empty manual slot. The player checks the
  structure, SHA-256 checksum and running snapshot header. A checksum detects
  accidental damage. It cannot establish who created a file.
- Option or Alt + S makes a quick save. Option or Alt + L loads the latest
  rotating save. Optional autosaves every 2, 5 or 10 minutes share those three
  slots. Saving before loading uses a separate recovery slot. Loading the
  recovery slot and benchmark replays skip this step. Loading still requires
  the HLE scheduler.
- In **Controls**, select two controllers, keyboard vs controller or shared
  keyboard. Then choose Two Player Battle in the game. The 1× split-screen
  shortcut only adjusts graphics. Click **Controller setup & live test** to
  assign a port, save one of four driver profiles, remap buttons or tune the
  stick. Steering produces digital directions and the D-pad takes priority.
  Menu navigation and gear-button vibration are optional. Vibration depends
  on the browser and controller.

## Engineering coverage

This extends the [previous implementation and benchmark notes](WEB36.md).
The roadmap groups below distinguish shipped work from experiments.

| Area | Changes and boundaries |
| --- | --- |
| CPU and scheduling | Optional second cache way, conflict counters and regression tests for both modes. No guest JIT, new idle-loop assumptions, PGO, JSPI or blanket Asyncify exclusions. |
| Graphics and memory | Worker WebGL 2 output, changed-region buffer reuse, fewer texture preview transfers, scale buffer reuse, and SIMD shortcuts for transparent and opaque pixels. Software still draws polygons. Fractional output, sharpening and mip selection cannot recover culled geometry. No new high-resolution textures are bundled. |
| Audio | Transferable stereo buffer recycling, adaptive reserve choices, device-change handling, separate source and output metrics and optional device latency estimate. The SDL fallback remains available. No shared-memory requirement. |
| Measurement | Resolution cost estimates, rollback of unsuccessful trials, scene and mode recommendations, stress tests, pacing statistics and report comparison. No inference of temperature or CPU core assignment. |
| Launcher and access | Quick start, loading feedback, offline status, local cover rotation, safe mode, shortcuts, high contrast, adjustable counter and toolbar. |
| Saves and input | Rotating and recovery slots, local backup management, controller profiles, remapping, live test, menu navigation and split-screen setup. Online play is outside this release. |

Validation used Chromium and Node on Linux with synthetic data. Retail disc
playback, physical controllers, Safari, ProMotion and sustained thermal
behavior on M2–M4 MacBooks remain unverified.

## Measurements

The renderer comparison used the same Web 3.7 runtime and test harness
with only `hires.h` swapped between versions. The table shows median
milliseconds per synthetic frame from four Node runs per version in
ABBA ABBA order, A being the old header. Lower is better. Rendered
digests matched. The separate reference check also matched the pinned
renderer from 1× through 4×, including native VRAM and dirty rows.

| Internal scale | Mixed 3.6.4 | Mixed 3.7 | Filtered 3.6.4 | Filtered 3.7 | Blended triangle 3.6.4 | Blended triangle 3.7 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 2× | 4.19 | 4.25 | 14.31 | 14.60 | 2.96 | 2.81 |
| 3× | 7.85 | 7.25 | 25.06 | 26.31 | 5.48 | 4.85 |
| 4× | 10.79 | 10.48 | 39.58 | 39.54 | 9.05 | 8.52 |

Blended triangles improved in all three comparisons. The scaled sprite
case went from 1.75 to 1.93 ms at 2×, 1.94 to 1.71 at 3× and 2.14 to
2.21 at 4×. Timing varied in both directions. A full filtered frame at
4× still consumed more than twice the 16.7 ms budget in this workload.

The browser comparison used the complete staged players in headless
Chromium with software graphics, one run of six measured intervals per
version. CPU is browser thread time in milliseconds per emulated tick.
FPS and speed are medians. Gaps and drops are totals in milliseconds.
The busy loop exercises movie timing with a simulated 3× CPU slowdown.
The 4× test draws a small uniform quad with bilinear filtering enabled.
Neither benchmark runs a retail race. Variability across runs can exceed
differences between builds.

| Synthetic disc | Version | FPS | Speed | CPU | Gaps | Drops |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Busy loop | 3.6.4 | 54.85 | 91.52% | 17.02 | 0 | 0 |
| Busy loop | 3.7.0 | 57.75 | 96.35% | 15.60 | 5.80 | 0 |
| 4× quad | 3.6.4 | 58.50 | 97.59% | 13.28 | 2.90 | 0 |
| 4× quad | 3.7.0 | 59.73 | 99.64% | 12.37 | 0 | 0 |

The test checked about 112,940 interpreted instructions per tick with
Movie Assist active and 284,970 in the quad test. Both runs used the
default one-way cache. The new busy run recorded a brief audio gap, so
these results do not establish that audio starvation is fixed.

To repeat the browser runs on a staged player, set STAGE to its directory.

```sh
python3 web/test-disc-only.py "$STAGE" --benchmark busy --assist --cpu-throttle 3
python3 web/test-disc-only.py "$STAGE" --benchmark quads --bilinear --scale 4
python3 web/test-worker.py "$STAGE"
python3 web/test-worker.py "$STAGE" --sdl
python3 web/test-offline.py "$STAGE"
```

## Web 3.7.2

The SIMD sampler now inlines neighboring texture reads. The table shows
median milliseconds per synthetic frame in Node, using the Wasm build
of `web/test-hires.c` with four runs per version in ABBA ABBA order.
Pixel digests matched. Small differences can include timing noise.

| Scene | Web 3.7.1 | Web 3.7.2 |
| --- | ---: | ---: |
| 2× mixed | 4.67 | 5.15 |
| 2× filtered | 15.67 | 15.12 |
| 3× mixed | 8.50 | 8.52 |
| 3× filtered | 33.15 | 28.54 |
| 4× mixed | 15.35 | 13.94 |
| 4× filtered | 54.96 | 48.23 |

These are renderer timings on the test host. The 4× filtered scene
still exceeds 16.7 ms before CPU emulation or browser presentation.

The SDL fallback samples 16 pixels after a mismatch to defer new
snapshots while motion continues. It still compares every pixel before
reuse. Counting snapshot copies in 600 consecutive 640×480 frames with
every pixel changing gave 300 copies before and one after. This is a
best case for the sampling pattern. Local motion can miss all probes.
Run `web/test-present-cache.cpp` to check motion, recapture, changes
outside the probes and mode switches.

## Web 3.7.3

The Wasm compiler now inlines the four-pixel bilinear sampler and shader
inside their span loops. This keeps the same filtering and blending rules.
To compare just the header against 3.7.2, run the following after configuring
the web build and activating Emscripten. The baseline commit must be present
locally. Run on an otherwise idle machine.

```sh
bash web/compare-hires.sh build-web-optimized 202a551
```

Each build gets four runs in ABBA ABBA order. The script checks all output
digests, then reports median milliseconds per synthetic frame in Node.
Run `web/test-hires.sh` separately for the pinned renderer comparison.

| Scene | 3.7.2 | 3.7.3 |
| --- | ---: | ---: |
| 2× mixed | 5.44 | 5.35 |
| 2× filtered | 16.23 | 15.96 |
| 3× mixed | 9.54 | 9.52 |
| 3× filtered | 32.15 | 31.04 |
| 4× mixed | 15.33 | 14.67 |
| 4× filtered | 51.75 | 47.40 |
| 4× blended triangle | 11.44 | 10.71 |

Compare within this table. Host timing varies between runs, particularly
during warmup. For example, the 3.7.2 filtered 4× runs ranged from 45.67
to 59.63 ms. These are synthetic renderer measurements, not full-game
timings. Both filtered 4× medians exceed a 16.7 ms frame budget.

## Web 3.7.4

Filtered sprites now decode two source rows in chunks of up to 256 texels.
A temporary 1,040-byte array holds the vertical pairs and their neighbors.
It is local to the current row so it cannot retain an old palette. At 1×,
2× and 4×, each group of four output pixels has a fixed horizontal sampling
pattern. The 3× path keeps the original floating-point division because
rounding can change the weight of the middle subpixel. Potentially
overlapping VRAM reads still follow the original pixel order.

At 1×, ordinary unmasked rectangle copies now use the same per-row memmove
as the high resolution path. Fills split at the horizontal wrap boundary
and native display conversion processes eight pixels at a time.

### Renderer comparison

Run from the repository root with a configured web build and Emscripten.
The optional `--renderer` argument compares both the header and the patch
to gpu_sw_renderer.c, using the same submodule and staged support headers.

```sh
bash web/compare-hires.sh build-web-optimized fb49872 --renderer
bash web/test-hires.sh build-web-optimized
```

Median ms per synthetic frame in Node, four runs per build in ABBA ABBA
order. Each run produced the same image digests. Compare within this table
because test host load changes across sessions.

| Scene | 3.7.3 | 3.7.4 |
| --- | ---: | ---: |
| 1× fill, copy and display conversion | 0.49 | 0.08 |
| 2× mixed | 4.08 | 3.98 |
| 2× filtered | 13.44 | 10.00 |
| 3× mixed | 7.23 | 7.35 |
| 3× filtered | 24.90 | 21.06 |
| 4× mixed | 11.31 | 11.73 |
| 4× filtered | 39.83 | 31.19 |

The 1× case isolates three operations on a 320×240 buffer. The mixed and
filtered cases include sprites, triangles and scanout. The 4× mixed median
rose by 0.42 ms, and 4× filtered still exceeds a 16.7 ms frame budget.
These results cannot establish sustained gameplay speed on a MacBook.

The separate correctness tests compare native VRAM, scaled surfaces,
dirty rows, texture cutouts, all 65,536 native pixel values, 262,144
individual samples and 5,632 sprite rows. The row cases include nonzero
clip offsets, wrapped texture pages, palette changes, multiple chunks
and untouched tails.

### Browser comparison

Run the staged player in Chromium with a synthetic PS-X program. This
requires Python Playwright, Pillow and pycdlib. Supply the directory from
`stage-disc.py` for each build.

```sh
python web/test-disc-only.py /path/to/staged-player --benchmark sprites --scale 4 --bilinear
```

The program draws a striped 32×24 direct-color sprite about 46 times per
tick, interleaved with RAM loads and stores. The test checks the stripes,
filter, scale, guest instruction count and idle skipping. It discards two
reporting windows after boot, then collects six. The same small rectangle
is redrawn repeatedly, so this isolates filtering in the player without
the presentation cost of a continuously changing scene.

With 4× bilinear filtering in headless Chromium, two runs per build in
ABBA order gave these medians over 12 reporting windows per build.
The thread estimate uses one value per run from Chromium's thread clock.

| Metric | 3.7.3 | 3.7.4 |
| --- | ---: | ---: |
| Work including rasterization, ms per tick | 8.01 | 7.89 |
| Draw including presentation, ms per tick | 2.61 | 2.37 |
| Estimated main-thread CPU, ms per tick | 11.62 | 11.37 |
| Presented FPS | 59.78 | 59.80 |
| Interpreted instructions per tick | 282,584 | 282,584 |

Both builds recorded zero skipped presentations, underruns and dropped
audio in those windows. The small CPU difference is comparable to
run-to-run variation. Draw measures submission time and cannot establish
a filtering gain. The isolated renderer test above shows where the
larger savings occur. The browser test does not cover race or movie audio.

## Web 3.7.5

A slow intro can sound stretched even when the audio queue is full.
For example, at 57% game speed with 112 ms queued and zero missing audio,
the player produces less sound per real second. Adaptive audio lowers the
playback rate to match. With 28 ms of work, 0.9 ms of drawing and 0.3 ms
of waiting per tick, even free drawing would miss the 16.68 ms target.

The disc player now executes more branches and their following shifts or
logical operations together. It still checks the next device deadline and
charges both instructions. This optimization applies with Movie Assist
on or off. Its effect depends on which instructions the game executes.

Movie Assist can now go beyond +3 during sustained CPU overload with
active 24-bit video decoding. That reduces the number of guest instructions
available per tick. If decoder activity falls too far, the player returns
to the previous limit. The meter shows **Decoder protection active**.
See [the timing rules and tradeoffs](README.md#slow-intro-movies).
If a movie skips or loses sync, turn off **Graphics → Advanced → Help
slow movies keep pace**. Normal race timing is unchanged.

### Worker comparison

Use the same test script for both staged releases. Run in the order
3.7.4, 3.7.5, 3.7.5, 3.7.4. The first command uses the streaming worker
and disables Movie Assist to hold guest work constant.

```sh
python3 web/test-disc-only.py "$STAGE" --benchmark stream --worker
python3 web/test-disc-only.py "$STAGE" --benchmark stream --assist --cpu-throttle 5
g++ -std=c++17 -O2 -Wall -Wextra -Werror web/test-movie-timing.cpp -o /tmp/r4-timing
/tmp/r4-timing
```

The worker test sends synthetic macroblocks to the video decoder between
short RAM loops. One shift in a branch delay slot repeats thousands of
times, deliberately stressing the new optimization. The display is static.
Each headless Chromium run discards two warmup windows and collects six.
Timing values below are medians across 12 windows per build.

| Worker at 1× | 3.7.4 | 3.7.5 |
| --- | ---: | ---: |
| Work per tick | 19.15 ms | 8.26 ms |
| Draw per tick | 0.88 ms | 1.38 ms |
| Speed | 70.9% | 100.0% |
| Meter FPS | 42.47 | 59.96 |
| Interpreted instructions per tick | 282,309 | 282,309 |
| Total missing audio | 290.2 ms | 0 ms |

Both builds reported zero skipped presentations and dropped audio.
Median work per run varied from 17.83 to 22.49 ms on 3.7.4 and from
8.05 to 8.51 ms on 3.7.5. Work is elapsed time and includes scheduling
delays. The browser's main-thread CPU clock excludes worker execution.

The second command is a separate stress test with assist enabled on the
main thread. In one run per build at 5× CPU slowdown, median speed rose
from 25.8% to 31.9%. Both still ran out of audio. In the measured windows
3.7.5 returned from +7 to +3 as the synthetic decoder command rate fell.
Disabling assist restored the full guest instruction budget in both builds.

The C++ test exercises overload, recovery, counter wrap, prolonged decoder
silence and falling decoder throughput. The WebAssembly interpreter tests
also check 6,720 branch pairs and 81,920 timing cases against stepped
execution. These tests do not measure the retail movie, race speed,
audio sync or sustained performance on Apple silicon.

## Web 3.7.6

A downloaded update now changes the offline button in each launcher tab.
Save progress, close all player tabs and reopen the player. The old version
remains active while it has open tabs. Keep your browser storage intact.

The disc player handles aligned reads and writes in the PlayStation's
1 KiB scratchpad directly. It can also execute a branch and a following
store, variable shift, SUBU or NOR together. The store path checks the
address and write handler before committing the branch. A store after
JAL still goes through the ordinary decoder because it can change the
callee. Device accesses, watched code and imminent device deadlines
keep their existing handling. Full-word accesses have their own path so
the compiler can remove the narrower load and store checks.

An earlier candidate handled more instructions but slowed down ordinary
RAM loops. Its median work was 14.62 ms per tick across 30 reports
in the filtered 2× worker test. The baseline took 13.41 ms. We tested
different ways to compile the memory operations with alternating synthetic
WebAssembly loops, then rebuilt the player for the browser tests below.

This release preserves guest timing, Movie Assist, graphics defaults
and audio buffering. The gain depends on the instructions a scene uses.
The meter counts presentations including reused frames. **Speed** shows
how quickly emulated time advances. Adaptive skipping can raise Speed
while lowering displayed FPS.

### Reproduce the comparison

[All 342 one-second measurements](benchmarks/v3.7.6.csv) include the
test name, worker flag, internal scale, run and report index. Speed is a
ratio, so 1.0 means 100%. The quads tests requested bilinear filtering.
The other tests used the default filter.

> **Correction in 3.7.7.** In earlier browser tests a GPU reset could
> disable bilinear filtering even though the settings still showed it as
> enabled. Treat the older browser results marked “filtered” as having
> unknown filter state. The isolated renderer tests set filtering directly
> and are unaffected.

Use the 3.7.6 test script with each staged disc-only build. Set STAGE
to the directory containing the build's index.html. The script generates
its own small test program and checks the displayed pixels, instruction
budget and requested scale.

```sh
python3 web/test-disc-only.py "$STAGE" --benchmark scratch --worker --windows 75
python3 web/test-disc-only.py "$STAGE" --benchmark memory --worker
python3 web/test-disc-only.py "$STAGE" --benchmark quads --scale 2 --bilinear --worker --windows 30
for run in 1 2; do
  for test in store stream calls; do
    python3 web/test-disc-only.py "$STAGE" --benchmark "$test" --worker
  done
  python3 web/test-disc-only.py "$STAGE" --benchmark quads --scale 4 --bilinear
  python3 web/test-disc-only.py "$STAGE" --benchmark quads --scale 4 --bilinear --worker
done
```

Headless Chromium discarded two warmup reports per run. Each table row
uses medians over the indicated number of one-second reports per build.
Twelve reports combine two six-report runs. Work measures elapsed time
per emulated tick and can include host scheduling delays. No measured
window used idle skips or Movie Assist. The stream test sends synthetic
data to the video decoder with a static display. The quads test draws
filtered textured polygons between RAM loops.

| Workload | Reports | Work 3.7.5 (ms) | Work 3.7.6 (ms) | FPS 3.7.5 | FPS 3.7.6 | Instructions/tick |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Scratchpad, worker 1× | 75 | 25.83 | 11.16 | 35.50 | 59.93 | 564,480 |
| Branch store, worker 1× | 12 | 16.27 | 7.47 | 52.19 | 59.93 | 256,664 |
| RAM, worker 1× | 6 | 7.54 | 6.14 | 59.96 | 59.94 | 326,804 |
| Stream, worker 1× | 12 | 7.84 | 8.19 | 59.94 | 59.94 | 282,309 |
| Calls, worker 1× | 12 | 23.27 | 19.97 | 37.62 | 44.99 | 564,480 |
| Quads, main thread 4× | 12 | 12.29 | 11.22 | 47.74 | 54.93 | 284,970 |
| Quads, worker 2× | 30 | 13.41 | 12.98 | 59.42 | 59.78 | 284,970 |
| Quads, worker 4× | 12 | 12.86 | 11.92 | 43.82 | 48.88 | 284,970 |

### Sustained scratchpad test

The scratchpad loop repeatedly reads and writes a small working set.
It deliberately stresses the faster path. Each build ran once for 75
reports. Both executed the same median number of guest instructions
per tick. Neither skipped a presentation.

| Scratchpad, 75 reports | 3.7.5 | 3.7.6 |
| --- | ---: | ---: |
| Median speed in first 15 reports | 54.70% | 100.00% |
| Median speed in last 15 reports | 60.65% | 100.01% |
| Reports at or above 95% speed | 0 | 69 |
| Reports with missing audio | 29 | 6 |
| Total missing audio | 1,782.13 ms | 197.37 ms |
| Total dropped audio | 0.00 ms | 0.00 ms |

The longer loop cut median work per tick by 57%. The longest run below
95% speed fell from all 75 reports to three consecutive reports. Missing
audio fell by 89% but still appeared in six reports. The CPU and the
browser can still fall behind the audio clock.

### What to expect in other scenes

In the filtered 2× worker test, median speed was near 100% on both
versions. Nine of 30 reports on 3.7.6 were below 95% speed, compared
with seven on 3.7.5. Missing audio rose from 64 to 96 ms in total. A
similar median can hide a different pattern of stalls. No presentations
were skipped in either 2× run.

Timings varied between runs on the same build. For example, the two
3.7.5 branch store runs had median work of 33.48 and 14.15 ms. An
initial calibration run had the wrong instruction estimate and was
excluded. Both builds were tested with the corrected store budget of
256,664 instructions per tick. The comparison uses earlier 3.7.5
measurements on the same host. Browser tests ran one at a time.

At 4× in worker mode, the median speed rose from 74.7% to 81.5%.
Skipped presentations fell from 16 to zero and total missing audio
fell from 107 to 20 ms across 12 reports. This is still below full speed.
For a MacBook, start with 2× in Balanced or Retina and check **Speed**
in the busiest section of a race before trying 4×.

The stream test sustained 59.94 FPS on both builds but used an extra
0.35 ms of work per tick in 3.7.6. Total missing audio rose from zero
to 17 ms across 12 reports. A movie that behaves differently on
your hardware may still run slowly.

The tests use original synthetic programs. They do not measure the
retail intro, split-screen play or races on an M2, M3 or M4 MacBook.
Audio counters measure buffer events. They cannot verify pitch or sync.
For a comparison on your Mac, load the same saved scene and run the
stress test in the foreground with the same player mode and resolution.

The WebAssembly checks include 8,192 scratchpad loads, 3,456 branch
stores, 9,520 arithmetic and logical branch pairs per cache mode and
81,920 Movie Assist timing cases per cache mode. The offline test stages
a second version in a temporary directory. It checks the update notice
in two tabs, launches the new version offline after both close and
verifies that a local storage marker survives.

## Web 3.7.7

Expand the FPS meter to see the actual internal resolution and texture
filter reported by the renderer. A recorded movie still uses its original
resolution. This release leaves Movie Assist, the simulated clock,
audio buffers and quality settings unchanged.

### What changed

* On the disc player the interpreter can run a branch together with an
  aligned RAM load in its delay slot. This covers signed and unsigned byte
  and halfword reads, word reads and the separate LUI instruction. It
  checks device deadlines and cycle batch limits before retiring either
  instruction. The slot sees the new link on a call. Returns and conditional
  branches still use the register value from before the load.
* A GPU reset used to clear bilinear filtering without updating the
  checkbox. The renderer now restores the filter on reset. Each report
  includes the active scale and filter, even when running in a worker.
* For magnified bilinear triangles and stretched rectangles, the renderer
  can resolve palette entries inside the texture bounds once per draw.
  The enlarged surface is independent of the native video memory used
  as the texture source.
  A 128 KiB scratch buffer holds only the current draw's colors. Every
  later draw reads its own palette and texture again. This avoids stale
  colors after animated textures, palette changes and save restores.
* For a uniform texture region, the renderer can reuse one color. This
  requires equality of all 16 bits across the entire clamped region.
  For two solid rows in a rectangle, the horizontal filter has the same
  result across a whole output line. Gradients, masks and transparency
  still use the normal shading rules. Texture windows, small triangles
  and the native surface keep the existing path.

### Reproduce the tests

Use the 3.7.7 scripts for both staged players. In each case set STAGE
to the directory containing that version's index.html. The synthetic
programs run locally in Chromium and use no retail files.

```sh
for test in load stream calls; do
  python3 web/test-disc-only.py "$STAGE" --benchmark "$test" --worker
done
for test in bands quads; do
  python3 web/test-disc-only.py "$STAGE" --benchmark "$test" --worker --bilinear --scale 4
done
python3 web/test-disc-only.py "$STAGE" --benchmark bands --worker --bilinear --scale 2 --windows 30
bash web/compare-hires.sh build-web-optimized v3.7.6 --renderer
bash web/test-hires.sh build-web-optimized
```

The load program reads back a changing RAM word at a branch. The stream
test issues synthetic MDEC commands between shifts and RAM operations.
Calls exercise transfers across a page boundary. The graphics tests
combine a CPU loop with textured polygons. Quads uses a solid direct
color. Bands checks the visible stripe order of a 4-bit indexed texture.
The first calibration of the load loop assumed the instruction budget
of the store loop. That run failed its count check and was discarded.
The final comparison checks both builds against 282,240 instructions
per tick for this program.

On 3.7.6 the script switches the filter off after boot, waits for a
report with it off, then switches it back on. On 3.7.7 the script
requires filtering to survive startup and checks the renderer's
reported setting. Both builds discard two intervals before measurement.
The comparison uses the same scenes in worker mode on Linux Chromium.
These tests use no idle skips or Movie Assist. FPS counts presentations,
including repeated images. Speed measures emulated time per real second.

### Browser results

[All 156 one-second reports](benchmarks/v3.7.7.csv) came from Chromium
156 on Linux with a two-core CPU quota. Each column shows the median
across the reports for that version. Work measures elapsed time inside
emulation per tick, excluding the final draw and wait. The CPU workloads
ran twice per build with the order reversed. Each graphics workload ran
once per build. We checked instruction counts against the same budgets
on both builds. Neither build skipped presentations in these runs.

| Workload | Reports per version | 3.7.6 work ms | 3.7.7 work ms | 3.7.6 FPS | 3.7.7 FPS | Work change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Bands 2× | 30 | 24.57 | 13.49 | 36.24 | 59.85 | -45.1% |
| Bands 4× | 6 | 61.37 | 13.35 | 14.41 | 46.06 | -78.2% |
| Solid quads 4× | 6 | 36.80 | 12.34 | 22.06 | 48.59 | -66.5% |
| Branch and load | 12 | 14.93 | 9.60 | 58.35 | 59.94 | -35.7% |
| Video stream | 12 | 9.06 | 7.30 | 59.93 | 59.94 | -19.3% |
| Calls | 12 | 22.29 | 19.75 | 40.73 | 44.57 | -11.4% |

The 2× striped texture test spent eight reports below 95% speed, down
from all 30. Missing audio fell from 130.6 to 26.1 ms. Dropped audio rose
from zero to 2.2 ms. The 4× tests are deliberately favorable to color
reuse. The stripe test improved substantially, but all six reports still
fell below 95% speed at 4×. The solid texture test had 11.6 ms of missing
audio on 3.7.7. Neither test measures a retail track.

The branch and load test took 14.76 and 14.93 ms per tick in the two old
runs and 8.90 and 11.11 ms in the new runs. Each retired 282,240 guest
instructions per tick. Total missing audio rose from zero to 5.8 ms.
The synthetic video stream had no missing audio in either version.

The calls test was noisy. Its second run took 27.13 ms on 3.7.7 versus
25.68 ms on 3.7.6. Missing audio over both runs rose from 81 to 534 ms.
This case still overloads the CPU. A higher median FPS can coexist with
long stalls. The browser measurements cannot establish consistent 60 FPS,
movie synchronization or performance on an M2–M4 MacBook.

### Renderer comparisons

Each pass used the median of four Node 24 WebAssembly runs per build,
alternating their order. The table records milliseconds per synthetic
frame. The two passes are independent. The mixed scene includes sprites,
triangles and scanout. The filtered scene draws the same geometry with
bilinear filtering. The palette and rectangle tests isolate enlarged
textures.

| Scene | 3.7.6 pass 1 | 3.7.7 pass 1 | 3.7.6 pass 2 | 3.7.7 pass 2 |
| --- | ---: | ---: | ---: | ---: |
| 2x mixed | 4.04 | 4.19 | 3.88 | 4.17 |
| 2x filtered | 11.27 | 10.77 | 10.44 | 11.96 |
| 2x magnified palette | 6.06 | 4.51 | 6.21 | 4.75 |
| 2x filtered rectangle | 8.80 | 7.22 | 9.09 | 7.73 |
| 2x scaled sprite | 1.88 | 1.92 | 1.98 | 2.02 |
| 2x blended triangle | 2.62 | 2.78 | 2.77 | 3.01 |
| 3x mixed | 7.17 | 7.62 | 7.90 | 8.90 |
| 3x filtered | 22.60 | 20.33 | 22.02 | 20.33 |
| 3x magnified palette | 11.13 | 8.69 | 11.44 | 8.32 |
| 3x filtered rectangle | 16.97 | 13.64 | 18.08 | 14.36 |
| 3x scaled sprite | 2.26 | 1.97 | 2.03 | 1.97 |
| 3x blended triangle | 5.47 | 5.34 | 6.33 | 6.33 |
| 4x mixed | 11.67 | 12.88 | 11.92 | 13.29 |
| 4x filtered | 31.58 | 34.62 | 41.56 | 31.90 |
| 4x magnified palette | 19.38 | 14.00 | 20.02 | 15.05 |
| 4x filtered rectangle | 29.50 | 22.89 | 33.22 | 24.36 |
| 4x scaled sprite | 2.33 | 2.43 | 2.41 | 2.74 |
| 4x blended triangle | 11.16 | 9.08 | 9.52 | 9.56 |
| 1x fill/copy/scanout | 0.09 | 0.09 | 0.08 | 0.10 |

The magnified palette and filtered rectangle scenes got faster in both
passes at every scale. At 4× the palette scene took 25–28% less time,
while the unfiltered mixed scene took 10–12% more. The 4× filtered
mixed scene was slower in the first pass and faster in the second.
On a MacBook start with Balanced at 2×, then compare a saved race with
the same settings on both versions.

The renderer matched the pinned framework's output, native VRAM, scaled
surface and dirty rows from 1× through 4×. Tests include changing palettes,
clipped and reversed rectangles, modulated colors, transparent areas and
mask bits. The CPU tests passed 17,280 load slots, 10,080 branch pairs
and 81,920 Movie Assist timing cases per cache mode. The staged player
also passed boot, worker, SDL fallback, save-state and offline checks.
An upgrade test loaded 3.7.6 in two tabs, installed 3.7.7, closed both
tabs, then started the worker offline and verified the cached runtime
files and a persistent storage marker.

## Web 3.7.8

The disc player can follow up to 16 short code blocks across calls,
returns and conditional branches without going back through the full
dispatcher each time. It still checks interrupts at each transfer and
fetches live code after the delay slot. Device deadlines, pending
interrupts, overlay candidates and maintenance checks return control to
the regular path. Movie Assist retains its separate timing path while
it adds wait cycles.

For nearest-neighbor triangles without perspective correction or HD
textures, the renderer selects a simpler four-pixel loop once per
scanline. Other modes keep their existing sampling rules. The player
keeps your graphics settings, audio targets and save format.

### Browser measurements

These are synthetic programs running in the published disc-only build
and its predecessor on Linux Chromium 156. Both used a dedicated worker,
the same resolution per workload and two warm-up reports. Each CPU test
ran first on 3.7.7 and then on 3.7.8, followed by another run in reverse
order. Calls had 6 and 30 one-second reports per version. The other CPU
tests had 6 in each direction. The triangle test had one 12-report run
per version, old first. Work and presentation FPS are medians over all
reports. Missing audio is the sum of reported underruns in milliseconds.

| Workload | Work ms 3.7.7 → 3.7.8 | FPS 3.7.7 → 3.7.8 | Missing audio ms 3.7.7 → 3.7.8 |
| --- | ---: | ---: | ---: |
| Calls 1× | 20.07 → 18.52 | 44.46 → 47.89 | 116.10 → 75.46 |
| Branches 1× | 22.89 → 20.46 | 39.54 → 43.29 | 37.73 → 17.41 |
| Branch with load 1× | 9.50 → 8.98 | 59.97 → 59.93 | 0 → 0 |
| Video stream 1× | 7.84 → 8.01 | 59.95 → 59.94 | 0 → 0 |
| Striped triangles 3× | 61.94 → 61.31 | 14.13 → 14.39 | 4,107.03 → 3,918.37 |

Calls and branches retired a median 564,480 instructions per tick on
both versions. Both still exceeded the 16.7 ms budget. Calls took 7.7%
less work per tick overall. The initial six reports showed a 13% drop
and the longer reverse pass showed 5%. Branches took 10.6% less work
overall. The stream test issued synthetic video decoder commands between
RAM loops. Median CPU work rose slightly in both passes, with playback
near 59.94 Hz and no missing audio. The retail opening movie can have
very different CPU and disc activity.

[Per-second results](benchmarks/v3.7.8.csv) ·
[How to reproduce the browser tests](README.md#comparing-disc-only-builds)

### Renderer comparisons

Two independent runs of
`bash web/compare-hires.sh build/web v3.7.7 --renderer` measured median
milliseconds per frame in WebAssembly under Node 24. The mixed scene
includes textured triangles, sprites and scanout.

| Mixed scene | Pass 1, old → new | Pass 2, old → new |
| --- | ---: | ---: |
| 2× nearest | 4.10 → 4.15 | 4.15 → 4.08 |
| 3× nearest | 7.52 → 6.90 | 7.73 → 7.08 |
| 4× nearest | 13.88 → 11.42 | 11.73 → 12.40 |
| 2× bilinear | 11.42 → 10.56 | 10.65 → 10.75 |
| 3× bilinear | 20.65 → 19.67 | 20.10 → 20.08 |
| 4× bilinear | 32.23 → 27.23 | 27.77 → 28.48 |

The 3× nearest scene took about 8% less time in each of those runs.
The 4× measurements changed direction between runs. The striped
triangle browser test also showed large swings. Both builds spent over
60 ms per tick on that workload and missed several seconds of audio.
The small difference in those medians is inconclusive.

The new `--paired` check alternates the old and new renderer in one Node
process, comparing the last image of each batch. Each row below shows
three trials in process CPU milliseconds per frame. The last column is
the median percentage change within the 15 pairs of trial 3. This helps
distinguish changes within a pair from shifts in the two medians.

| Mixed scene | Trial 1 | Trial 2 | Trial 3 | Paired change in trial 3 |
| --- | ---: | ---: | ---: | ---: |
| 2× nearest | 5.13 → 5.18 | 6.83 → 9.82 | 5.43 → 5.10 | −4.2% |
| 3× nearest | 8.33 → 8.41 | 9.28 → 8.59 | 8.67 → 8.74 | −4.4% |
| 4× nearest | 13.98 → 13.38 | 14.13 → 13.88 | 15.35 → 14.95 | +1.1% |
| 2× bilinear | 15.21 → 15.01 | 14.80 → 14.00 | 14.91 → 14.86 | −0.2% |
| 3× bilinear | 25.79 → 25.45 | 25.56 → 29.24 | 24.99 → 23.99 | −2.3% |
| 4× bilinear | 33.91 → 35.01 | 34.95 → 35.56 | 32.91 → 33.13 | +0.2% |

At 2× nearest in trial 2, the median time rose 44% even though the
new renderer won nine of 15 pairs. Trial 3 did not reproduce that
slowdown. At 4× bilinear the new median was slightly slower in all
three paired trials. All images matched. These tests provide little
evidence of a consistent graphics speedup across presets.

### Verification

The two interpreter cache modes each passed 7,200 cases covering timing,
interrupt checks, return and exit conditions. Another 1,280 cases per
mode compared the exact CPU state, pending charges and next instruction
across pages with the previous block-at-a-time execution. Additional
tests replaced live code from a delay slot and checked overlay handoff.
Both modes passed 81,920 Movie Assist timing cases each.

The renderer matched the pinned output and VRAM at 1× through 4×.
Checks covered 262,144 filtered samples, 5,632 sprite rows, texture
detail, palette changes and cutouts. A separate main-thread stream test
with Chromium's 4× CPU throttling activated Movie Assist and verified
that switching it off restored the normal instruction count. Median
presentation rate under that artificial load was only 30.27 FPS with
assistance active.

The staged player passed worker and main-thread boot, SDL fallback,
audio, controllers, save states, settings and offline checks. The
upgrade test opened two tabs of 3.7.7, installed 3.7.8, closed both
tabs and relaunched offline. It checked a persistent storage marker
and verified the cached JavaScript, WebAssembly and data against
the new build.

The browser and renderer measurements cannot predict game speed on
an M2–M4 MacBook. Start with Balanced at 2×, then try **Graphics →
Optimize My Mac** from the same saved race. Save progress before
comparing builds and keep your browser's site data intact.

## Web 3.7.9

### Starting with a high resolution selected

The disc-only player draws the BIOS at native resolution through SDL.
It switches to the current graphics setting at game entry, when loading
a state or after 600 vertical blanks, whichever comes first. This keeps
the boot screen from growing to 2560 × 1912 when you choose 4×. The
player preserves the selected scale during startup.

On Linux Chromium 156 with software WebGL 2, Web 3.7.8 did not reach
the green test scene within 60 checks at 4×. Each check waited a second
and then took a screenshot. Web 3.7.9 reached it in 11.2 seconds from
file selection. The test observed a 640 × 478 source at 1× during boot
and a 1280 × 960 canvas at 4× in the scene. The presenter reported
4,751,360 bytes uploaded to WebGL 2 by the end of the test. This excludes
SDL's own uploads. The previous build timed out, so there is no precise
startup speed ratio.

### Comparing frames before upload

For packed images up to 5 MiB, the player now compares 16 pixels at a
time in WebAssembly. It checks for changes and uploads only the rectangle
covering those changes. This helps most when a menu or scene stays still.
Movies continue to use SDL. The player also avoids constructing an array
on audio refills and a shortcut function when polling controllers.

| 1280 × 960 image | 3.7.8 JS, ms | 3.7.9 Wasm, ms |
| --- | ---: | ---: |
| Unchanged | 1.953 | 0.258 |
| One pixel midway through the buffer | 1.836 | 0.256 |
| Narrow vertical strip | 1.927 | 0.290 |
| Opposite corners | 0.230 | 0.230 |
| Changes in every row | 0.373 | 0.378 |

These are median CPU times per frame in Node 24 using the recording
presenter in [test-dirty-rect.js](test-dirty-rect.js). Seven rotating
batches of 32 frames followed two warm-ups. The test excludes driver
time, actual uploads and drawing. It measures one part of a frame.

### Browser measurements

The [per-second results](benchmarks/v3.7.9.csv) use synthetic discs,
a dedicated worker and a two-core CPU quota. Each run discards two
warm-up reports. For comparable WebGL 2 measurements, both versions
started at 1× and switched to 4× after loading. We reversed the order
between runs for both WebGL 2 and video streaming. Each version ran
first once per workload. The WebGL 2 runs used 10 reports per version
and the streams used 12 with Movie Assist off. The stripes test used
eight per version with 3.7.9 first. The separate startup test used 10
reports on 3.7.9.

Each column shows 3.7.8 → 3.7.9. Work, Draw and FPS are medians.
Underruns and dropped audio are totals in milliseconds.

| Workload | Work ms | Draw ms | FPS | Underrun ms | Dropped ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 4× WebGL 2, first pair | 7.32 → 12.20 | 3.75 → 2.92 | 59.94 → 59.73 | 0.00 → 26.12 | 89.57 → 0.00 |
| 4× WebGL 2, second pair | 8.86 → 9.41 | 4.53 → 2.67 | 59.93 → 59.89 | 55.15 → 0.00 | 0.00 → 0.00 |
| 1× stream, first pair | 10.88 → 8.51 | 1.61 → 1.27 | 53.77 → 59.95 | 119.00 → 23.22 | 0.00 → 72.54 |
| 1× stream, second pair | 7.93 → 7.65 | 1.27 → 1.33 | 59.94 → 59.94 | 0.00 → 2.90 | 0.00 → 0.00 |
| 2× bilinear stripes | 15.24 → 13.14 | 0.88 → 0.82 | 54.35 → 59.34 | 26.12 → 14.51 | 0.00 → 0.00 |

Both 4× pairs spent less time on Draw, saving 0.83 and 1.86 ms per
tick. Work increased in both runs. The static scene stayed near the
59.94 Hz limit, so the change did little for FPS. The stripes test
ran faster in its single pair. It uses SDL and does not exercise the
new GPU comparison. The stream uses SDL too. Scheduling varied on the
shared test host, so these tests cannot isolate the audio change.

Both stream tests hit about 59.94 FPS on the new build. In the second
pair, both versions reached the same median rate. The 3.7.9 runs still
recorded 23.22 and 2.90 ms of underruns. No sustained movie speedup
or elimination of audio gaps has been demonstrated.

### Experiments left out

- Caching the decoded branch delay slot helped some small loops. The
  candidate including this change fell from 48.37 to 44.19 FPS in the
  worker call test over 12 reports. Branches stayed close at 45.58 and
  45.64 FPS. This was a single screening pass with several changes, so
  it cannot isolate the cost of the cache. The release keeps the earlier
  decoder and adds a regression test for stores that change a delay slot.
- A different bilinear sampler accumulated RGB555 channels in place.
  Its output matched the reference. In 15 pairs of alternating batches
  per scale, median CPU time within a pair rose 2.2% at 2×, fell 4.6%
  at 3× and rose 0.9% at 4×. That gave little reason to change the
  filter for the recommended 2× preset.
- Following more CPU branches while Movie Assist was active lost speed
  in two synthetic stream tests. Under Chromium's 4× CPU slowdown on the
  main thread, the median fell from 59.12 to 55.76 FPS, then from 59.89
  to 48.88 FPS in reverse order. The adaptive wait level varied. A
  separate fixed-wait test also slowed down. The release keeps the
  3.7.8 CPU and Movie Assist paths.

### Verification

The presentation tests checked 2,412 packed frames, padded rows, memory
growth, page flips, the 5 MiB boundary and recovery from a failed
allocation. The pinned and web renderers matched at 1× through 4×.
The controller tests covered both ports, remapping and split-screen
settings. Both instruction cache modes passed the live delay-slot
replacement and 81,920 Movie Assist timing checks.

Worker and main-thread boot, save states, audio callbacks, SDL fallback,
offline caching and a two-tab upgrade passed. After both 3.7.8 tabs
closed, an offline launch retained the storage marker and loaded the
3.7.9 JavaScript, WebAssembly and data files with matching checksums.

These tests used synthetic programs on Linux. On an M2–M4 MacBook,
start with Balanced or Retina at 2×. Compare the same saved race with
the same settings if you switch versions. If the meter shows high
Work and low Draw during a movie, changing display scale is unlikely
to resolve the slowdown.

## Web 3.7.10

The player now keeps the first changed movie image for comparison with
the next tick. With a 30 FPS movie on a 60 Hz display, the old cache
could spend the second tick saving the image and miss every repeat.
Small 24-bit surfaces up to 307,200 pixels now bypass the motion
cooldown. The player checks every pixel before reusing an image and
still refreshes long static scenes. Input, simulation, audio and movie
timing continue at the same rate. For video that changes every tick,
this can cost an extra frame copy with no uploads saved.

### Movie conversion and frame reuse

The Wasm helper expands 16 packed RGB pixels at a time. The player fills
only the letterbox bands with black before applying the original margin
and cutover rules. In the Node row benchmark, a 320-pixel row took
2.105 µs in the previous loop and 0.220 µs in the new one. At 640 pixels
the times were 7.639 and 0.655 µs. These are medians of eight batches of
24,000 rows per width after two warm-ups, alternating the order. User CPU
time varied on this host. The benchmark excludes emulation, decoding
and uploading frames.

The cache test changes one pixel per new image and starts during a
large-frame cooldown. Counts below cover 120 ticks, including the
transition to the movie.

| Ticks per image | Uploads avoided in 3.7.9 | Uploads avoided in 3.7.10 |
| ---: | ---: | ---: |
| 1 | 0 | 0 |
| 2 | 0 | 60 |
| 3 | 38 | 80 |
| 4 | 58 | 90 |

### Browser tests

The [48 one-second reports](benchmarks/v3.7.10.csv) compare synthetic
discs on Linux Chromium in worker mode under a two-core CPU quota.
Each run discards two warm-up reports and records eight. The cadence
test alternates two pictures roughly every two vertical blanks.
The stream test exercises MDEC with a steady display. Movie Assist
was disabled. The first pair ran 3.7.9 first and the second pair
reversed the order. Stream ran 3.7.9 first.

Work, Draw, and FPS are medians. FPS counts emulation presentations,
including reused images. Reuse and missing audio are totals per run.
Missing audio adds source and output counters, which can overlap.

| Test | Version | Work ms | Draw ms | FPS | Speed | Reused | Missing ms | Dropped ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cadence 1 | 3.7.9 | 17.71 | 15.21 | 28.78 | 48.0% | 0 | 63.79 | 0.00 |
| Cadence 1 | 3.7.10 | 16.80 | 6.38 | 35.30 | 58.9% | 149 | 40.63 | 0.00 |
| Cadence 2 | 3.7.9 | 29.69 | 23.78 | 17.11 | 28.5% | 0 | 1258.03 | 0.00 |
| Cadence 2 | 3.7.10 | 20.20 | 8.82 | 27.94 | 46.6% | 109 | 258.32 | 0.00 |
| Stream | 3.7.9 | 16.70 | 1.40 | 43.28 | 72.2% | 282 | 63.85 | 0.00 |
| Stream | 3.7.10 | 12.76 | 0.57 | 56.86 | 94.9% | 380 | 0.00 | 11.20 |

The changed movie screen avoided 149 uploads in the first run and 109
in the second. The old build reused none on this workload. Median Draw
fell by 58% and 63% respectively. Both builds executed about 282,243
guest instructions per tick. The difference in Work between runs shows
that host conditions also changed, so the FPS gains cannot be attributed
entirely to the new code. There were still audio gaps and neither version
sustained full speed here.

The single stream pair reached 56.86 FPS on the new build and had no
reported underruns, but 11.20 ms of audio was dropped. That case does
little drawing and the host's CPU timings varied widely. These runs
do not establish a sustained improvement for the game's decoder or
predict real race performance on Apple silicon.

### Other changes and checks

The steady AudioWorklet path multiplies by the reciprocal of 32,768
to convert signed stereo samples. The gain ramps and queue policy
stay the same. The synthetic sink test passed 4,096 callbacks. This
change alone cannot repair audio starvation from slow emulation.

We tested alternative CPU branch dispatch, a shortcut for empty
branch slots and direct RAM instruction fetch. Faster arithmetic in
some loops came with slower performance in others, including movie
wait loops. The interpreter stays at 3.7.9. The streaming cache
continues to reuse aligned sector views within its 4 MiB limit.

The row comparison passed all 1,049,600 combinations of even VRAM
byte offsets and output counts from 0 through 1,024. An additional
comparison of the two staging functions checked 5,040 combinations
of widths, clipping, margins, vertical wrapping and scene changes.
The frame buffers and cutover counts matched exactly.
