"""Exercise the staged player with an original PS-X EXE and no game data.

Run with Python Playwright, pycdlib, Pillow and Chromium installed.
"""
import argparse
import io
import json
import mimetypes
import struct
from pathlib import Path
from shutil import which
from statistics import median
from tempfile import TemporaryDirectory
from time import monotonic

import pycdlib
from PIL import Image
from playwright.sync_api import sync_playwright


def write_test_disc(folder, workload=None):
    # Set up a 320x240 display, fill it green, then spin in guest RAM.
    base = entry = 0x80010000
    code = []
    if workload:
        # Use the configured entry PC to trigger the boot handoff, which
        # clears the dirty bitmap. Exercise a cross-page call twice, changing
        # the return delay slot in RAM between calls. A stale instruction,
        # lost delay slot or broken return prevents the green frame.
        base, entry = 0x8007d800, 0x8007d8f4
        sub = base + 2048
        jal = 0x0c000000 | ((sub >> 2) & 0x03ffffff)
        code.extend([
            # JR must sample ra before the slot overwrites it. Trap if
            # the slot was skipped, or if execution returns to the wrong PC.
            # Copy the new link to t7 in the JAL slot. JR then clears ra.
            jal + 2, 0x03e07821, 0x17e0ffff, 0,
            0x3c0e8007, 0x35ced8fc, 0x15eeffff, 0,  # t7 == entry + 8
            # J skips the trap, preserves ra and executes its slot once.
            0x08000000 | (((entry + 12 * 4) >> 2) & 0x03ffffff),
            0x25ef0001, 0x1000ffff, 0,
            0x25ce0001, 0x15eeffff, 0, 0x17e0ffff, 0,
            # The JAL slot replaces a trap at the destination with JR ra.
            # Fetching the old target or skipping its slot traps before video.
            0x3c0a8008, 0x3c0903e0, 0x35290008, 0x24020000,
            jal + 4, 0xad49e010, 0x24090001, 0x1449ffff, 0,
            0x24020000, jal, 0x24420001,       # v0 = 0, call with v0 += 1
            0x3c0a8008, 0x3c092442, 0x35290002,
            0xad49e004,                        # overwrite sub + 4 with addiu v0,v0,2
            jal, 0x24420001,                   # v0 = 2 + 1 + 2
            0x24090005, 0x1449ffff, 0,         # spin if v0 != 5
            # Check word access with a negative offset and a load into
            # the address register. A mismatched value traps before display.
            0x3c0a8010, 0xad49fffc, 0x8d4afffc, 0, 0x1549ffff, 0,
            # Both branches must sample v0 before the delay slot changes it.
            # The next branch also verifies the previous slot did execute.
            0x10490003, 0x24420001, 0x1000ffff, 0,
            0x14490003, 0x2442ffff, 0x1000ffff, 0,
            0x1449ffff, 0,
        ])
    if workload == 'compare':
        # SW patches the immediately following trap into addiu v0,zero,1.
        # A stale fetch or missing store traps before the green frame.
        target = entry + (len(code) + 6) * 4
        code.extend([0x3c0a0000 | (target >> 16), 0x354a0000 | (target & 65535),
                     0x3c092402, 0x35290001, 0x24020000, 0xad490000,
                     0x1000ffff, 0x1040ffff, 0])
        # -1 < 65536 only when signed. 65536 < sign-extended -1 only
        # when unsigned. Trap before the green frame on a wrong result.
        code.extend([0x2402ffff, 0x3c030001, 0x0043202a, 0x1080ffff, 0,
                     0x0043202b, 0x1480ffff, 0, 0x2864ffff, 0x1480ffff, 0,
                     0x2c64ffff, 0x1080ffff, 0])
    code.append(0x3c081f80)  # t0 = 0x1f800000 for the GP0 and GP1 registers

    def gpu(value, reg=0x1814):
        code.extend([0x3c090000 | (value >> 16), 0x35290000 | (value & 65535), 0xad090000 | reg])

    # In 24-bit movie mode the 320-pixel scanout occupies 480 VRAM words.
    # Fill with 0x7fff words. Each RGB channel then reads either 127 or 255.
    movie = workload in ('movie', 'busy', 'stream', 'cadence')
    for value in (0, 0x08000011 if movie else 0x08000001, 0x05000000, 0x06c60260, 0x07042018, 0x03000000):
        gpu(value)
    fill = (0x02ffffff, 0, 0x00f001e0) if movie else (0x0200ff00, 0, 0x00f00140)
    for value in fill:
        gpu(value, 0x1810)
    if workload in ('poll', 'movie'):
        # Wait for an IRQ by polling a stable RAM word, with a load delay
        # slot and branch delay slot as in a typical disc streaming loop.
        code.extend([0x3c0a8010, 0xad400000, 0x8d4b0000, 0, 0x1160fffd, 0])
    elif workload == 'stream':
        # Issue real 24-bit MDEC commands between RAM loops. Each command
        # decodes one flat macroblock. No external movie or disc is needed.
        # The inner loop shifts a word in the branch delay slot.
        code.extend([0x3c0a8010, 0x240b0055])
        start = len(code)
        for value in (0x30000006, *([0xfe000000] * 6)):
            gpu(value, 0x1820)
        code.extend([0x240c2000, 0xad4b0000, 0x8d4d0000, 0x258cffff,
                     0x01ac5826, 0x1580fffb, 0x000b5842])
        code.extend([0x10000000 | ((start - len(code) - 1) & 65535), 0])
    elif workload == 'cadence':
        # Flip one color bit in the RGB24 source about once every two
        # vertical blanks. Both images satisfy the movie pixel check.
        code.extend([0x3c0a8010, 0x240b0055, 0x3c0e02ff, 0x35ceffff])
        start = len(code)
        code.extend([0x39ce0040, 0xad0e1810])
        for value in fill[1:]:
            gpu(value, 0x1810)
        # 94,080 iterations of the six-instruction stream loop.
        code.extend([0x3c0c0001, 0x358c6f80, 0xad4b0000, 0x8d4d0000, 0x258cffff,
                     0x01ac5826, 0x1580fffb, 0x000b5842])
        code.extend([0x10000000 | ((start - len(code) - 1) & 65535), 0])
    elif workload == 'busy':
        # Active 24-bit scanout with the same bounded RAM loop as quads.
        # No GPU writes or stable waits during measurement.
        code.extend([0x3c0a8010, 0x240b0055, 0x240c0100, 0xad4b0000,
                     0x8d4d0000, 0x258cffff, 0x01ac5826, 0x1580fffb,
                     0x256b0001, 0x1000fff8, 0])
    elif workload == 'load':
        # Read back a changing RAM word in a conditional branch slot.
        code.extend([0x3c0a8010, 0x240b0055, 0x240c0400, 0xad4b0000,
                     0x258cffff, 0x01ac5826, 0x1580fffc, 0x8d4d0000, 0x1000fffa, 0])
    elif workload == 'store':
        # Accumulate through RAM and publish each result in the delay slot.
        code.extend([0x3c0a8010, 0x240b0055, 0xad4b0000, 0x240c0400,
                     0x8d4d0000, 0x258cffff, 0x01ac5826, 0x1580fffc,
                     0xad4b0000, 0x1000fff9, 0])
    elif workload in ('memory', 'scratch'):
        # Fixed loop of SW, LW, ADDIU, ADDU, SLL, XOR, ANDI and OR.
        code.extend([0x3c0a1f80 if workload == 'scratch' else 0x3c0a8010, 0x240b0055, 0x240c0064])
        start = len(code)
        for offset in range(0, 32, 4):
            code.extend([0xad4b0000 + offset, 0x8d4d0000 + offset, 0x258c0001, 0x01ab7021,
                         0x000e7840, 0x01ec5826, 0x316effff, 0x01cb5825])
        code.extend([0x10000000 | ((start - len(code) - 1) & 65535), 0x256b0001])
    elif workload == 'sprites':
        # A red direct-color texture with blue bands exercises real filter
        # weights alongside solid interiors. Keep the display center green.
        for value in (0xe3000000, 0xe403bd3f, 0xe5000000, 0xe100010a,
                      0x020000ff, 640, 0x00180020):
            gpu(value, 0x1810)
        for row in (2, 7, 15, 20):
            for value in (0x02ff0000, (row << 16) | 640, 0x00030020):
                gpu(value, 0x1810)
        code.extend([0x3c0a8010, 0x240b0055])
        start = len(code)
        for value in (0x65808080, 0x00240028, 0, 0x00180020):
            gpu(value, 0x1810)
        # Roughly 46 draws per tick, interleaved with main RAM traffic.
        code.extend([0x240c0400, 0xad4b0000, 0x8d4d0000, 0x258cffff,
                     0x01ac5826, 0x1580fffb, 0x256b0001])
        code.extend([0x10000000 | ((start - len(code) - 1) & 65535), 0])
    elif workload in ('quads', 'bands', 'triangles'):
        # Make an opaque red texture at (640,0) in VRAM and draw textured
        # primitives from (40,36). Leave the green center visible.
        for value in (0xe3000000, 0xe403bd3f, 0xe5000000, 0x020000ff, 640, 0x00200020):
            gpu(value, 0x1810)
        code.extend([0x3c0a8010, 0x240b0055])
        clut, page = 0, 0x10a
        if workload in ('bands', 'triangles'):
            # 4-bit texture at x=640. Alternate index 0 and index 1
            # in horizontal stripes. The palette sits at (512,300).
            clut, page = (300 << 6) | 32, 10
            for value in (0xa0000000, (300 << 16) | 512, 0x00010002, 0x7c00001f,
                          0x02000000, 640, 0x00200010):
                gpu(value, 0x1810)
            for row in (2, 7, 15, 20):
                # RGB888 (136,64,32) becomes four packed 1s in RGB555.
                for value in (0x02204088, (row << 16) | 640, 0x00030010):
                    gpu(value, 0x1810)
        start = len(code)
        if workload == 'triangles':
            # A genuine textured triangle avoids the GPU's rectangle
            # shortcut. Use nine words, just like the quad workload.
            packet = (0x34808080, 0x00240028, clut << 16,
                      0x808080, 0x00240068, (page << 16) | 31,
                      0x808080, 0x00540028, 0x001700)
        else:
            packet = (0x2c808080, 0x00240028, clut << 16, 0x00240048, (page << 16) | 31,
                      0x003c0028, 0x001700, 0x003c0048, 0x00171f)
        for value in packet:
            gpu(value, 0x1810)
        # Mix in a bounded load/store loop between draw packets.
        code.extend([0x240c0100, 0xad4b0000, 0x8d4d0000, 0x258cffff,
                     0x01ac5826, 0x1580fffb, 0x256b0001])
        code.extend([0x10000000 | ((start - len(code) - 1) & 65535), 0])
    elif workload == 'branches':
        # Alternate two resume PCs without RAM or MMIO activity. Both slots
        # do real work. An idle skip here would consume guest time incorrectly.
        code.extend([0x10000001, 0x24420001, 0x1000fffd, 0x24630001])
    elif workload == 'compare':
        # Compare a changing counter to register and immediate bounds.
        # Accumulate results, including one in the branch delay slot.
        code.extend([0x0043202a, 0x0043282b, 0x2846ffff, 0x2c47ffff,
                     0x24420001, 0x00852021, 0x00c73021, 0x00862021,
                     0x1000fff7, 0x01445021])
    elif workload == 'calls':
        # Cross the page boundary on each call. The branch alternates
        # between taken and untaken as the subroutine increments v0 by 3.
        code.extend([jal, 0x24420001, 0x304b0001, 0x11600002, 0x258c0001,
                     0x018b6026, 0x1000fff9, 0x01ac6821])
    else:
        code.extend([0x1000ffff, 0])
    exe = bytearray(6144)
    exe[:8] = b'PS-X EXE'
    for offset, value in [(0x10, entry), (0x18, base), (0x1c, 4096), (0x30, 0x801ffff0)]:
        struct.pack_into('<I', exe, offset, value)
    struct.pack_into(f'<{len(code)}I', exe, 2048 + entry - base, *code)
    if workload:
        struct.pack_into('<IIIIII', exe, 2048 + sub - base,
                         0x03e00008, 0x24420001,  # jr ra, v0 += 1
                         0x03e00008, 0x241f0000,  # jr ra, ra = 0
                         0x1000ffff, 0x24420001)  # replaced at runtime
    iso = pycdlib.PyCdlib()
    iso.new(interchange_level=1, vol_ident='DISC_TEST', sys_ident='PLAYSTATION')
    cnf = b'BOOT = cdrom:\\SLUS_007.97;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFFF0\r\n'
    for name, data in [('SLUS_007.97', exe), ('SYSTEM.CNF', cnf)]:
        iso.add_fp(io.BytesIO(data), len(data), iso_path='/'+name+';1')
    image = io.BytesIO()
    iso.write_fp(image)
    iso.close()
    image.seek(0)

    def bcd(v):
        return 16 * (v // 10) + v % 10

    with (folder / 'demo.bin').open('wb') as track:
        i = 150
        while sector := image.read(2048):
            header = bytes([bcd(i//4500), bcd(i//75 % 60), bcd(i % 75), 2])
            track.write(b'\0' + b'\xff'*10 + b'\0' + header + b'\0\0\x08\0'*2 + sector + bytes(280))
            i += 1
        track.truncate(621421920)  # Sparse padding for the US layout check.
    (folder / 'demo.cue').write_text('FILE "demo.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n')


def check(root, folder, workload=None, scale=1, assist=False, throttle=1, bilinear=False, worker=False, windows=6, webgl=False):
    requests = []
    origin = 'https://player.test/'
    assets = {'index.html', 'index.js', 'index.wasm', 'index.data', 'apex.webp'}

    def serve(route):
        request = route.request
        name = request.url.removeprefix(origin).split('?', 1)[0] or 'index.html'
        requests.append((request.method, name))
        if request.method != 'GET' or name not in assets:
            return route.abort()
        route.fulfill(path=root / name, content_type=mimetypes.guess_type(name)[0])

    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=which('chromium'),
                                             args=['--enable-unsafe-swiftshader'])
        page = browser.new_page(viewport={'width': 1200, 'height': 780})
        page.set_default_timeout(60000)
        page.route('**/*', serve)
        page.goto(origin + ('?worker=1' if worker else ''))
        if worker:
            page.wait_for_function('Module.cpuWorker === true')
        picker = page.locator('#pickArea.picker input')
        picker.wait_for(state='attached')
        if workload:
            page.evaluate('''([scale, bilinear, webgl]) => {
                if (webgl || bilinear) document.getElementById('autoScale').checked = false;
                if (bilinear) {
                    document.getElementById('textures').checked = true;
                }
                const picker = document.getElementById('scale');
                if (webgl === 'startup') document.getElementById('upscale').value = 'webgl2';
                picker.value = String(webgl === 'switch' ? 1 : scale);
                picker.dispatchEvent(new Event('change'));
                const report = Module.reportFrame;
                window.samples = [];
                window.filterLost = false;
                Module.reportFrame = (...args) => {
                    if (bilinear && !(Module.videoFlags & 2)) window.filterLost = true;
                    if (webgl === 'startup' && !window.bootSurface && Module.sourceSize?.[1] >= 400) {
                        window.bootSurface = [...Module.sourceSize, Module.presenter.status().backend];
                    }
                    const profile = Module.runtimeProfile;
                    if (profile?.rendererScale && bilinear && !profile.bilinear) window.filterLost = true;
                    const row = [...args, Module.movieStall || 0];
                    row.push(Module.reusedFrames || 0);
                    samples.push(row);
                    return report(...args);
                };
            }''', [scale, bilinear, webgl])
        if workload in ('busy', 'stream', 'cadence') and not assist:
            page.evaluate("""() => {
                const el = document.getElementById('movieAssist');
                if (!el) return;  // Compare earlier builds without assist.
                el.checked = false;
                el.dispatchEvent(new Event('change'));
            }""")
        started = monotonic()
        picker.set_input_files([folder / 'demo.cue', folder / 'demo.bin'])
        page.wait_for_selector('#launch', state='hidden')
        if workload in ('movie', 'busy', 'stream', 'cadence'):
            # The BIOS also flashes white on boot. Wait for the requested
            # 24-bit mode before checking pixels or starting the clock.
            page.wait_for_function('Module.sourceSize?.[3] && Module.sourceSize[0] === 320', polling=250)
        for _ in range(60):
            page.wait_for_timeout(1000)
            png = page.screenshot(timeout=15000)
            r, g, b = Image.open(io.BytesIO(png)).convert('RGB').getpixel((600, 425))
            if workload in ('movie', 'busy', 'stream', 'cadence'):
                if min(r, g, b) >= 120 and max(r, g, b) > 180:
                    break
            elif g > 220 and r < 25 and b < 25:
                break
        else:
            stats = page.evaluate('[Module.sourceSize, Module.presenter?.status()]')
            raise AssertionError(f'Test display mismatch, center pixel {(r,g,b)}, state {stats}')
        startup_seconds = round(monotonic() - started, 3)
        if webgl == 'startup':
            boot = page.evaluate('window.bootSurface')
            assert boot and boot[2] == 1 and boot[-1] == 'sdl', boot
            assert int(page.input_value('#scale')) == scale, 'Lost the saved scale during boot'
            assert page.evaluate('Module.requestedScale') == scale
        if webgl == 'switch':
            # Boot in SDL first. Switching after the test image appears
            # keeps software WebGL initialization outside the measured scene.
            page.evaluate("""scale => {
                document.getElementById('scale').value = String(scale);
                const el = document.getElementById('upscale');
                el.value = 'webgl2';
                el.dispatchEvent(new Event('change'));
            }""", scale)
        if webgl:
            page.wait_for_function("Module.presenter.status().backend === 'webgl2' && "
                                   f"Module.sourceSize[2] === {scale}")
            png = page.screenshot(timeout=15000)
            r, g, b = Image.open(io.BytesIO(png)).convert('RGB').getpixel((600, 425))
            assert g > 220 and max(r, b) < 25, (r, g, b)
        if workload:
            if workload in ('quads', 'bands', 'sprites', 'triangles'):
                rect = page.locator('#canvas').bounding_box()
                image = Image.open(io.BytesIO(png)).convert('RGB')
                x = round(rect['x'] + rect['width'] * 56 / 320)
                if workload == 'quads':
                    point = (x, round(rect['y'] + rect['height'] * 48 / 240))
                    r, g, b = image.getpixel(point)
                    assert r > 220 and g < 25 and b < 25, (point, r, g, b)
                else:
                    # Active scanout can be 232 lines with padding in a
                    # 240-line canvas. Check the stripe sequence across the
                    # shape, ignoring blended pixels along each edge.
                    bands = []
                    for y in range(32, 76 if workload == 'triangles' else 68):
                        point = (x, round(rect['y'] + rect['height'] * y / 240))
                        r, g, b = image.getpixel(point)
                        if g < 25 and max(r, b) > 220 and min(r, b) < 25:
                            color = 'R' if r > b else 'B'
                            if not bands or bands[-1] != color:
                                bands.append(color)
                    expected_order = 'BRBRB' if workload == 'triangles' else 'BRBRBRB'
                    assert expected_order in ''.join(bands), bands
                    if workload == 'triangles':
                        # Inside the bounding box but beyond the diagonal.
                        point = (round(rect['x'] + rect['width'] * 96 / 320),
                                 round(rect['y'] + rect['height'] * 76 / 240))
                        r, g, b = image.getpixel(point)
                        assert g > 220 and max(r, b) < 25, (point, r, g, b)
            # Older players reset the filter at GP1(00h) and only reported
            # the requested setting. Force an actual settings transition
            # after boot on those builds. A new player must pass without it.
            if bilinear:
                page.wait_for_function('samples.length > 0')
            if bilinear and page.evaluate('Module.runtimeProfile?.rendererScale == null'):
                page.evaluate("document.getElementById('textures').click()")
                page.wait_for_function('!(Module.videoFlags & 2) && filterLost')
                page.evaluate("""() => {
                    document.getElementById('textures').click();
                    window.filterLost = false;
                }""")
            # Discard two reporting intervals after the screenshot and boot.
            page.evaluate('samples.length = 0')
            # Distinguish renderer CPU usage from wall time lost to other
            # processes. Use the same reporting intervals as the meter.
            session = page.context.new_cdp_session(page)
            session.send('Performance.enable')

            def counters():
                metrics = session.send('Performance.getMetrics')['metrics']
                values = {item['name']: item['value'] for item in metrics}
                return values.get('ThreadTime'), values['Timestamp']

            # An unconstrained browser may never enter Movie Assist. Apply
            # pressure only after boot and allow several adjustment windows.
            if throttle > 1:
                session.send('Emulation.setCPUThrottlingRate', {'rate': throttle})
                page.evaluate('samples.length = 0')
            warmup = 8 if throttle > 1 else 2
            page.wait_for_function(f'samples.length >= {warmup}', polling=50)
            start_cpu, start_time = counters()
            page.wait_for_function(f'samples.length >= {warmup + windows}', polling=50,
                                   timeout=60000 + 1500 * windows)
            end_cpu, end_time = counters()
            if throttle > 1:
                session.send('Emulation.setCPUThrottlingRate', {'rate': 1})
            session.detach()
            samples = page.evaluate('([n, count]) => samples.slice(n,n+count)', [warmup, windows])
            if bilinear:
                actual = page.evaluate('Module.runtimeProfile?.rendererScale')
                if actual is not None:
                    assert actual == scale, (actual, scale)
                    assert page.evaluate('Module.runtimeProfile.bilinear'), 'Renderer lost filter after reset'
                assert page.evaluate('!filterLost && !!(Module.videoFlags & 2)'), 'Filtering disabled during benchmark'
                if workload == 'bands' and scale > 1:
                    # Sample real stripe boundaries after timing. Keep the
                    # browser's final image scaling the same for both frames.
                    def column():
                        shot = Image.open(io.BytesIO(page.screenshot(timeout=15000))).convert('RGB')
                        return [shot.getpixel((x, y)) for y in range(
                            round(rect['y'] + rect['height'] * 36 / 240),
                            round(rect['y'] + rect['height'] * 60 / 240))]
                    filtered = column()
                    page.evaluate("""() => {
                        samples.length = 0;
                        document.getElementById('textures').click();
                    }""")
                    page.wait_for_function('samples.length >= 2 && filterLost')
                    nearest = column()
                    # The source has only red and blue. Interpolating
                    # along the eight edges should change several pixels,
                    # even when the final resize already smooths the image.
                    changed = sum(abs(a[0] - b[0]) > 25 for a, b in zip(filtered, nearest))
                    assert changed >= 4, f'Filter changed only {changed} stripe pixels'
            names = ['fps', 'speed', 'queue_ms', 'underrun_ms', 'dropped_ms', 'gap_ms',
                     'work_ms', 'draw_ms', 'wait_ms', 'skipped', 'instructions']
            # Guest instruction counts per NTSC tick on the pinned runtime.
            # Catch skipped execution while allowing partial reporting windows.
            if workload == 'stream':
                assert any(row[11] > 0 for row in samples), 'No MDEC activity'
            if workload in ('poll', 'movie'):
                assert all(row[13] > 0 and row[10] > 0 for row in samples), samples
            elif assist:
                cap = 8 if workload == 'stream' else 3
                assert all(row[13] == 0 and 55000 < row[10] < 286000 and
                           row[14] in range(cap + 1) for row in samples), samples
                # With the additional wait on every instruction, including
                # delay slots, the loop costs about 2 + wait cycles per word.
                for previous, row in zip(samples, samples[1:]):
                    if previous[14] == row[14]:
                        assert abs(row[10] * (2 + row[14]) - 564480) < 5645, row
                # Toggle off during playback. Allow the first mixed interval
                # to retire, then require the full baseline CPU budget.
                page.evaluate('''() => {
                    document.getElementById('movieAssist').click();
                    samples.length = 0;
                }''')
                page.wait_for_function('samples.length >= 3')
                restored = page.evaluate('samples.slice(-2)')
                assert all(row[14] == 0 and abs(row[10] - 282500) < 2825
                           for row in restored), restored
            else:
                expected = {
                    'memory': 326804, 'scratch': 564480, 'store': 256664, 'load': 282240,
                    'calls': 564480, 'compare': 564480, 'branches': 564480,
                    'triangles': 284970, 'bands': 284970, 'quads': 284970,
                    'sprites': 282700, 'busy': 282500, 'stream': 282500, 'cadence': 282500
                }[workload]
                assert all(abs(row[10] - expected) < expected * 0.01 and row[12] == scale
                           for row in samples), samples
                # Changing registers or writes must prevent skipping work.
                assert all(row[13] <= 0 for row in samples), samples
            names.extend(['decode_ms', 'scale', 'idle_cycles', 'movie_stall', 'reused'])
            if workload in ('movie', 'busy', 'stream', 'cadence'):
                width, height, factor, movie = page.evaluate('Module.sourceSize')
                assert movie and width == 320 and height > 0 and factor == 1, (width, height, factor, movie)
            if webgl:
                stats = page.evaluate('Module.presenter.status()')
                assert stats['backend'] == 'webgl2' and stats['frames'] > 0, stats
                assert page.evaluate('Module.sourceSize[2]') == scale
                surface = [stats['width'], stats['height']]
            else:
                surface = page.evaluate('[Module.canvas.width, Module.canvas.height]')
            assert surface[0] * 3 == surface[1] * 4 and surface[0] >= 320 * scale, surface
            medians = {name: round(median(col), 4) for name, col in zip(names, zip(*samples))}
            result = dict(workload=workload, worker=worker, scale=scale, canvas=surface, throttle=throttle, bilinear=bilinear,
                          medians=medians, samples=samples)
            if webgl:
                result['presenter'] = stats
                if webgl == 'startup':
                    result.update(boot_surface=boot, startup_seconds=startup_seconds)
            rate = 59.94 * sum(row[1] for row in samples) / len(samples)
            # Chromium's page clock excludes a dedicated worker.
            if (not worker and start_cpu is not None and end_cpu is not None and end_cpu > start_cpu
                    and end_time > start_time and rate > 0):
                result['thread_ms_per_tick'] = round(
                    1000 * (end_cpu - start_cpu) / ((end_time - start_time) * rate), 4)
            print(json.dumps(result), flush=True)
        if not workload:
            # Check actual Wasm scanout, the overlay and the SDL return path.
            if page.locator('#retina').count():
                page.click('#graphics')
                page.click('#retina')
                page.keyboard.press('Escape')
                page.wait_for_function("Module.presenter.status().backend === 'webgl2' && Module.sourceSize[2] === 2")
                assert page.evaluate('Module.presenter.status().width') >= 1280
                png = page.screenshot(timeout=15000)
                r, g, b = Image.open(io.BytesIO(png)).convert('RGB').getpixel((600, 425))
                assert g > 220 and max(r, b) < 25, (r, g, b)
                page.click('#graphics')
                page.click('#performance')
                page.keyboard.press('Escape')
                page.wait_for_function("Module.presenter.status().backend === 'sdl' && Module.sourceSize[2] === 1")
            # Save a real Wasm frame. This synthetic program fills the screen
            # green so an empty, stale or channel-swapped preview is detectable.
            page.click('#states')
            row = page.locator('#slots .row').first
            row.get_by_text('Save', exact=True).click()
            image = row.locator('img')
            image.wait_for()
            pixel = image.evaluate('''async image => {
                await image.decode();
                const ctx = document.createElement('canvas').getContext('2d');
                ctx.drawImage(image, 0, 0);
                return Array.from(ctx.getImageData(64,48,1,1).data);
            }''')
            assert pixel[1] > 220 and max(pixel[0], pixel[2]) < 25, pixel
            load = row.get_by_text('Load', exact=True)
            if load.is_enabled():
                load.click()
                page.wait_for_function("document.getElementById('result').textContent.startsWith('Loaded')")
        assert set(requests) == {('GET', name) for name in assets}, requests
        browser.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--scale', type=int, choices=range(1, 5), default=1)
    parser.add_argument('--benchmark', choices=['branches', 'calls', 'compare', 'memory', 'scratch', 'store', 'load', 'quads', 'bands', 'triangles', 'sprites', 'poll', 'movie', 'busy', 'stream', 'cadence'],
                        help='Report steady-state samples after boot, using the configured entry PC')
    parser.add_argument('--windows', type=int, default=6,
                        help='Number of one-second benchmark reports to collect (6 to 600)')
    parser.add_argument('--worker', action='store_true', help='Use the streaming CPU worker for a benchmark')
    parser.add_argument('--assist', action='store_true', help='Allow adaptive timing on busy or stream benchmarks')
    parser.add_argument('--cpu-throttle', default=1, type=int, choices=range(1, 7),
                        help='Chromium CPU slowdown factor during a benchmark, after boot')
    parser.add_argument('--bilinear', action='store_true', help='Enable bilinear filtering on the fixed-scale quads, bands, triangles or sprites test')
    parser.add_argument('--webgl', choices=('switch', 'startup'), nargs='?', const='switch',
                        help='Switch to WebGL 2 after boot or test a preset selected at startup')
    args = parser.parse_args()
    if args.webgl and (not args.benchmark or args.benchmark in ('movie', 'stream', 'busy', 'cadence')):
        parser.error('--webgl needs a non-movie benchmark')
    if not 6 <= args.windows <= 600 or (args.windows != 6 and not args.benchmark):
        parser.error('--windows requires a benchmark and a value from 6 to 600')
    if args.worker and (not args.benchmark or args.cpu_throttle != 1):
        parser.error('--worker needs a benchmark without main-thread throttling')
    if args.bilinear and args.benchmark not in ('quads', 'bands', 'sprites', 'triangles'):
        parser.error('--bilinear requires --benchmark quads, bands, triangles or sprites')
    if args.cpu_throttle != 1 and not args.benchmark:
        parser.error('--cpu-throttle requires --benchmark')
    if args.assist and args.benchmark not in ('busy', 'stream'):
        parser.error('--assist requires --benchmark busy or stream')
    if args.scale != 1 and not args.benchmark:
        parser.error('--scale requires --benchmark')
    with TemporaryDirectory() as tmp:
        write_test_disc(Path(tmp), args.benchmark)
        check(args.root.resolve(), Path(tmp), args.benchmark, args.scale, args.assist, args.cpu_throttle,
              args.bilinear, args.worker, args.windows, args.webgl)
        if not args.benchmark:
            print('Disc-only player booted the test program locally.')
