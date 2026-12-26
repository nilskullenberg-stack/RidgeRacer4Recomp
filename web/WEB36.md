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
