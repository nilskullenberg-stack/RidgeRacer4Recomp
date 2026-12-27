# Web 3.6 implementation notes

The player runs an interpreter and a software PSX renderer. Browser graphics
acceleration is used for the final picture. It does not turn the original
game or its movies into 60 unique frames per second.

## Roadmap coverage

Numbers correspond to the Web 3.4 optimization list.

| Items | Delivered and remaining scope |
| --- | --- |
| 1–9 | 1,024 tagged blocks of up to 16 instructions cache decoded operands and direct targets. Every executed word is checked against guest memory. Common calls, returns and branches can retire with safe delay slots. Byte, halfword and word access retain alignment, dependency, write-barrier and service checks. Interrupt and idle handling have guarded fast paths. Indirect targets remain dynamic. |
| 10–15 | SIMD geometry transforms, fewer redundant interrupt checks and an optional dedicated CPU worker. Non-suspending helpers are isolated. Global Asyncify exclusions remain unsafe around fibers, device service and callbacks. No new runtime Wasm compiler or profile-guided build. |
| 16–21 | WebGL 2 and experimental WebGPU present finished frames, with edge-directed interpolation and bounded sharpening. Retina uses 2× internal rendering and 4× output. The filter is custom. Hardware polygon rasterization and a full FSR implementation remain open. |
| 22–28 | Changed-region GPU uploads, a shadow buffer, duplicate scanout suppression, software clipping and SIMD work. Fractional settings affect GPU output only. The game does not identify HUD primitives separately, so there is no independent HUD raster scale. |
| 29–32 | Adaptive scale and effect reduction, resize hysteresis and SIMD blending. The existing NTSC pacer remains in use. No ProMotion-specific tuning was verified. |
| 33–40 | AudioWorklet, a stereo ring, adaptive fill targets, short fades, pitch-path changes and SIMD SPU/XA processing. The worklet can smooth scheduling gaps. It cannot generate missing guest audio during sustained overload. |
| 41–49 | Low-memory mode streams local tracks with bounded read-ahead. Browser gzip saves accept legacy slots. Scratch buffers and caches are reused, HD pages expire, and the scanout cache is capped at 5 MiB. Wasm memory can still grow and its high-water mark persists until reload. |
| 50–53 | GPU filtering operates on the final picture. Per-texture processing stays in software. Up to 64 local PNG replacements, palette and texture invalidation, and a filtered lower mip level for HD pages. |
| 54–60 | Optional output dithering, edge smoothing, distance-based mip selection and manual scene profiles. No synthetic perspective correction, new subpixel geometry, continuous mip blending or draw-distance override. Submitted polygons lack the original camera depth and the guest decides what to cull. |
| 61–70 | A worker owns emulation and sector reads in streaming mode. Unchanged input is suppressed across the worker bridge. The hosted build preloads Wasm, offers opt-in offline caching, and supports context recovery or fallback. Graph painting is deferred until opened. Fullscreen uses the existing CSS fit. No new fullscreen animation or faster Wasm compiler is assumed. |
| 71–80 | Load estimates, extended calibration, slowdown detection, individual effect reductions, Battery Saver, timing graph, spikes and 1% lows, local recommendations, queue-pressure warnings and repeatable save-slot tests. Estimates include software rasterization in CPU work. They cannot isolate GPU execution time or diagnose thermal throttling. |

## How to compare builds

Use a single foreground tab, the same graphics settings and the same save
slot. Run **Graphics → Race benchmark** with **Extended** checked. Each
scale reloads the chosen slot and replaces unsaved progress. Download the
report before starting another test. Compare speed, audio gaps, 1% lows and
CPU plus draw time. At 59.94 Hz the combined budget is about 16.7 ms.
The FPS meter counts presentations including reused identical images.
Battery Saver and skipped presentations can lower FPS at full game speed.

The browser test programs create synthetic PS-X executables locally. They
exercise boot, self-modifying code, rendering and controller-independent
timing. They contain no game code. Use Chromium and Python Playwright.
Replace STAGE with the directory made by stage-disc.py.

```sh
python3 web/test-panel.py
python3 web/test-performance.py
python3 web/test-presenter.py
python3 web/test-audio-worklet.py
python3 web/test-disc-only.py STAGE
python3 web/test-worker.py STAGE
python3 web/test-worker.py STAGE --sdl
python3 web/test-offline.py STAGE
python3 web/test-disc-only.py STAGE --benchmark quads --scale 4
python3 web/test-disc-only.py STAGE --benchmark quads --scale 4 --bilinear
em++ -O3 -msimd128 web/test-present-cache.cpp -o /tmp/cache.js && node /tmp/cache.js
```

## Release comparison

These are single paired runs on a two-CPU Linux cloud instance using
headless Chromium with software graphics. Web 3.6 ran first in each pair.
The test discards two reporting intervals and takes the median of six more.
The same guest instruction counts were observed within rounding.

| Synthetic workload | Web 3.5 speed | Web 3.6 speed | 3.5 work / draw (ms) | 3.6 work / draw (ms) |
| --- | ---: | ---: | ---: | ---: |
| Textured quads at 4× | 42.7% | 71.2% | 13.2 / 5.4 | 17.3 / 2.4 |
| Calls and returns at 1× | 33.1% | 86.3% | 37.2 / 1.6 | 16.7 / 0.3 |

The 4× workload reported 86.9 ms of audio gaps across six windows on 3.5
and 23.2 ms on 3.6. Median queue depth increased from 10 to 192 ms.
This tradeoff can add audible delay. The 4× work component increased,
while presentation and wait time fell. Both workloads leave much of the
image unchanged. They favor duplicate-frame reuse. Earlier development
runs varied considerably, even reversing the order of the call results.
These tests do not establish a CPU-only speedup or predict race FPS on Macs.

## Web 3.6.1 follow-up

Automatic resolution previously treated a CPU estimate and a draw time below
2 ms as evidence that a lower scale would be useless. Software raster work
can also produce those numbers. After the usual effect reductions and a
sustained slowdown, the player can now try one step down. It discards the
first report, then looks for at least 8% lower combined work and draw time
or 5 percentage points more speed in two out of three reports. If the test
fails, it rolls back and waits 30 eligible reports before probing again.
A change of display dimensions invalidates the comparison. Fixed resolution
and movie playback stay outside this test.

The AudioWorklet output reserve follows the worst producer gap in each
two-second window. A simulated 100 ms stall followed by a 34 ms gap every
second used to hold the target at 120 ms. It now recovers to 54 ms. A
recurring 70 ms gap keeps at least 90 ms of reserve. With steady 16.7 ms
gaps it can return to 28 ms. These are output targets. Actual end-to-end
latency also includes queued source audio, block size and device buffering.

### Scanout comparison

Run these commands from the root of a checkout containing the Web 3.6 tag.

```sh
git show v3.6.0:web/presenter.js > /tmp/r4-presenter-36.js
node web/test-dirty-rect.js --bench /tmp/r4-presenter-36.js
```

The test replaces the GPU driver with a recorder. It verifies exact changed
rectangles and immediate repeats for 1,000 updates. The optional benchmark
alternates builds, warms up for two batches and takes the median of seven
batches of 32 frames. One Linux Node run at 1280 × 960 gave these times
for comparison and shadow copying, excluding GPU uploads and rendering.

| Changed pixels | 3.6 ms | 3.6.1 ms |
| --- | ---: | ---: |
| None | 2.422 | 1.565 |
| One near the middle row | 1.681 | 1.912 |
| Top left and bottom right | 3.032 | 0.311 |
| Top right and bottom left | 2.977 | 0.340 |
| Narrow vertical strip bounds | 3.043 | 2.476 |
| Near opposite edges | 2.959 | 0.544 |
| One per row | 0.525 | 0.570 |

Wide changes benefit when both edges can be established early. A single
small change and scattered edits can cost more. The measurements cover
the optional WebGL2 and WebGPU presenter code shared by both backends.
They do not measure race speed, the SDL path or Apple hardware.

## Web 3.6.2 · Movie Assist and disc reads

Movie Assist used to disable the interpreter's short runs as soon as it
added any wait cycles. The new path groups ordinary operations while
charging each guest wait, including a branch's delay slot. Device deadlines
still force a return to the scheduler. The Wasm interpreter tests compare
19,200 cases against single stepping, including pending loads and failed
fast paths. The normal zero-wait path has a separate compiled loop.

### Reproducing the stress test

Use the new test script against both staged builds. Keep one benchmark
active at a time. For the cache test, supply the old bridge from Git.

```sh
python3 web/test-disc-only.py STAGE --benchmark busy --assist --cpu-throttle 3
git show v3.6.1:web/worker-bridge.js > /tmp/r4-bridge-361.js
node web/test-disc-cache.js /tmp/r4-bridge-361.js
```

The browser runs a synthetic RAM loop with a 24-bit display. Chromium
applies a 3× CPU slowdown after boot. Each row covers six reports after
eight warm-up intervals. FPS, queue depth and instructions per guest tick
are medians. CPU time per tick uses Chromium thread counters. Missing
and dropped audio are totals across each run's six reports.

| Run order | Version | FPS | CPU ms/tick | Instructions/tick | Queue ms | Missing ms | Dropped ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 3.6.1 | 19.1 | 43.9 | 112,940 | 141 | 792.4 | 0 |
| 2 | 3.6.2 | 59.2 | 15.3 | 112,940 | 324 | 14.5 | 13.5 |
| 3 | 3.6.2 | 39.3 | 22.9 | 112,940 | 155 | 55.1 | 0 |
| 4 | 3.6.1 | 33.6 | 32.1 | 112,940 | 174 | 357.0 | 0 |

The median wait was three cycles for each run. Run 3 started at two
cycles for its first sample. Both comparisons used less thread time and
reported fewer missing audio samples with the new build. Run 2 also
buffered more audio and dropped 13.5 ms. Absolute speeds varied widely.
These Linux results do not predict retail movie playback or MacBook race
FPS. The synthetic program does not decode video. Each run also switched
Movie Assist off and checked that normal instruction counts returned.

### Streaming cache

Low-memory mode now assigns each file its own range of integer page
numbers. Repeated hits on the newest page skip the Map deletion and
reinsertion. The 4 MiB limit and sector read-ahead stay the same.
The isolated Node comparison reads 102,400 sectors from a warm cache per
batch. It compares the median of seven batches after two warm-ups and
checks returned bytes and cache statistics. This excludes storage latency.
On this host the median fell from 59.11 to 26.60 ms for 102,400 cached
reads. This saves about 0.32 microseconds per read. The larger gain for
movies comes from the interpreter change. The browser streaming test also
checked reads spanning pages, two tracks, EOF, eviction, the 4 MiB cap,
and save/load on both the worklet and SDL paths.

## Web 3.6.3 · Audio output and save states

### Audio thread

The AudioWorklet can now convert a contiguous stereo block directly
when gain is full and at least 128 frames will remain in the output
ring. Fade-in, fade-out, starvation and wraparound use the original
gain rule. Contiguous writes no longer create a temporary typed array view.

Run the processor comparison from the repository root with Node.

```sh
git show v3.6.2:web/audio.js > /tmp/audio362.js
node web/test-sink.js /tmp/audio362.js
```

The test checks every sample in 4,096 callbacks against a reference FIFO.
It varies callback sizes, crosses the ring boundary, overflows, drains and
refills it, and checks queue reports. The optional timing run alternates
processors and reports the median of nine batches after three warm-ups.
Each batch feeds 2,048 stereo packets and renders 32,768 callbacks of 128
frames. Two Linux Node 24 runs took 40.43 and 34.21 ms with 3.6.2, then
25.50 and 23.21 ms with the new code. The saving was under half a
microsecond per callback. This isolates sample handling and excludes
thread scheduling, port transfers, device latency and game execution.
It cannot compensate for sustained CPU slowdowns.

### Slot storage

Both player modes release temporary snapshots before compression. A stream
feeds the existing bytes to gzip without first copying them into an input
Blob. Compression is optional and retains the existing on-disk format.
The browser panel test checks a compressed 1 MiB round trip and rejects
empty replacements. It also forces a metadata write to throw after
queuing the replacement bytes, then reloads and checks the previous
snapshot and its preview. The transaction explicitly aborts on that error.

### Interpreter experiment held back

I tested following short calls and returns for up to 32 guest instructions
per run. The prototype passed 4,096 timing, return and interrupt cases.
I removed it from the release because it produced inconsistent speed
results and more missing audio in both call tests and both branch tests.

Each row compares a Web 3.6.2 run to the prototype in Linux Chromium at
1×. Runs used synthetic programs with six measured intervals after two
warm-ups. The second comparisons ran the prototype first. The memory
test had only one comparison. Missing audio is the sum across the six
reports. CPU time uses the browser's thread counter per emulated tick.

| Test | 3.6.2 FPS | Trial FPS | 3.6.2 CPU ms | Trial CPU ms | 3.6.2 missing ms | Trial missing ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Calls | 30.28 | 24.92 | 31.11 | 34.99 | 55 | 241 |
| Calls, reversed | 29.63 | 33.19 | 31.99 | 28.74 | 87 | 160 |
| Branches | 27.35 | 26.33 | 35.74 | 34.27 | 116 | 235 |
| Branches, reversed | 26.59 | 26.72 | 35.72 | 35.11 | 241 | 498 |
| Memory | 59.95 | 32.52 | 11.42 | 17.74 | 6 | 0 |

Guest instruction counts stayed within the existing tolerances. Host load
varied, so these measurements do not establish how much of the difference
was caused by the prototype. Web 3.6.3 uses the unchanged 3.6.2 Wasm file.

## Web 3.6.4 · Bilinear texture filtering

The Wasm renderer now filters groups of four pixels on textured triangles
and sprites. It reuses the nearest path's shading, blend and mask logic.
Tails and possible source/destination overlaps stay on the scalar path.
The texture sampler tests compare 262,144 results with the pinned scalar
sampler. Scene tests also compare VRAM, scaled output and dirty tracking.

The following are median milliseconds per frame for three Node runs per
build on Linux. Each run used six warm-up and 24 timed frames at each
scale. Both builds used the same test program and compiler flags. The
filtered scene includes sprites, 80 textured triangles and scanout. All
output digests matched the reference.

| Internal scale | 3.6.3 filtered | 3.6.4 filtered | Time saved | 3.6.3 nearest | 3.6.4 nearest |
| --- | ---: | ---: | ---: | ---: | ---: |
| 2× | 28.208 | 13.750 | 51.3% | 4.000 | 4.125 |
| 3× | 56.833 | 26.125 | 54.0% | 7.375 | 7.292 |
| 4× | 94.542 | 44.292 | 53.2% | 11.625 | 12.542 |

Nearest timings varied in both directions. The 4× nearest median increased
by 0.92 ms, with overlapping ranges (11.46–15.92 and 11.83–12.58 ms).
At 3× and 4×, even the improved filtered scene exceeds the entire 16.7 ms
frame budget before emulation. Start with High detail at 2× or use Crisp
for more headroom. Movie playback uses a separate path.

The full player comparison used headless Chromium on the same Linux host
with software graphics. Each row summarizes six intervals after two
warm-ups, with the builds run in the order shown. The synthetic disc draws
a uniform 32×24 red quad on a green field between load/store loops. This
exercises the flat-color shortcut. It does much less filtering than the
mixed scene above. The benchmark checks the image, 1280×960 canvas, fixed
4× scale, bilinear setting and ~284,970 guest instructions per tick.

| Version | Median FPS | Median work ms | CPU ms/tick | Total missing audio ms |
| --- | ---: | ---: | ---: | ---: |
| 3.6.3 | 50.31 | 11.97 | 15.19 | 0 |
| 3.6.4 | 56.62 | 11.06 | 13.95 | 23.22 |
| 3.6.4 | 52.63 | 11.78 | 14.97 | 0 |
| 3.6.3 | 53.41 | 11.70 | 15.07 | 0 |

Browser FPS improved in the first pair and went down slightly in the
second. The renderer measurements isolate filtering cost. These synthetic
tests cannot predict race FPS on Apple Silicon or establish an audio fix.
