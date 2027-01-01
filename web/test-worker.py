"""Exercise the dedicated worker, local sector reads and save-state transfers.

Run with the dependencies of test-disc-only.py and a built player directory.
"""
import argparse
from io import BytesIO
from mimetypes import guess_type
from pathlib import Path
from runpy import run_path
from shutil import which
from tempfile import TemporaryDirectory
from urllib.parse import urlsplit

from PIL import Image
from playwright.sync_api import sync_playwright


def check(root, folder, sdl):
    origin = 'https://player.test/'
    assets = {'index.html', 'index.js', 'index.wasm', 'index.data', 'apex.webp', 'paddock.webp'}
    errors = []

    def serve(route):
        request = route.request
        name = urlsplit(request.url).path.lstrip('/') or 'index.html'
        if request.method != 'GET' or not request.url.startswith(origin) or name not in assets:
            errors.append(request.url)
            return route.abort()
        route.fulfill(path=root / name, content_type=guess_type(name)[0])

    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=which('chromium'),
                                             args=['--enable-unsafe-swiftshader'])
        page = browser.new_page(viewport={'width': 1200, 'height': 780})
        page.set_default_timeout(60000)
        page.on('pageerror', lambda error: errors.append(str(error)))
        page.route('**/*', serve)
        page.goto(origin + '?worker=1' + ('&audio=sdl' if sdl else ''))
        picker = page.locator('#pickArea.picker input')
        picker.wait_for(state='attached')
        assert page.evaluate('Module.cpuWorker && typeof Module.streamDisc === "function"')
        # No continuous controls traffic before a disc has been selected.
        page.evaluate("""() => {
            window.polls = 0;
            const read = Module.readPads;
            Module.readPads = () => { ++window.polls; return read(); };
        }""")
        page.evaluate("new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)))")
        assert page.evaluate('window.polls') == 0
        # Exercise reads straddling cache boundaries, interleaved tracks,
        # read-ahead, EOF, and an old page after eviction.
        page.workers[0].evaluate("""() => {
            const n = 16 * 2352, source = new Uint8Array(120 * n + 3);
            for (let i = 0; i < source.length; ++i) source[i] = i % 251;
            const nodes = {};
            const fs = {mkdirTree() {}, create(path) { return nodes[path] = {stream_ops:{}}; }};
            const stats = installDisc(fs, [new File([source], 'a.bin'), new File(['abc'], 'b.bin')],
                                      new Map([['a.bin', 'A.BIN']]));
            const read = nodes['/disc/A.BIN'].stream_ops.read;
            const buf = new Uint8Array(n + 16);
            function check(pos, count) {
                const size = read(null, buf, 7, count, pos);
                if (size !== Math.min(count, source.length - pos)) throw Error('Length mismatch');
                for (let i = 0; i < size; ++i)
                    if (buf[i + 7] !== source[pos + i]) throw Error('Corrupt sector');
            }
            check(n - 4, 8);
            check(3 * n, n);
            if (stats.reads !== 2 || stats.bytes !== n * 5) throw Error('Read-ahead failed');
            nodes['/disc/b.bin'].stream_ops.read(null, buf, 0, 3, 0);
            if (buf[0] !== 97 || buf[2] !== 99) throw Error('Wrong track');
            // Page zero from two tracks must remain distinct even after
            // repeated hits and after a partial final page is cached.
            check(0, 4);
            check(2352, 2352);
            check(2352, 2352);
            check(n - 2352, 2352);
            check(n - 2352, 2352);
            const before = stats.hits;
            for (let i=0; i<64; ++i) check(i * 128, 256);
            if (stats.hits !== before + 64 || stats.reads !== 3)
                throw Error('Repeated sector reads missed');
            for (let page = 4; page <= 120; ++page) check(page * n, n);
            check(source.length, 7);
            const reads = stats.reads;
            check(0, 4);
            if (stats.reads !== reads + 1 || stats.cached > 4194304) throw Error('LRU failed');
        }""")
        # Browser File objects must reach the worker without a full read.
        page.evaluate("""() => {
            for (const id of ['profileWork','twoWay']) {
                const el = document.getElementById(id);
                el.checked = true;
                el.dispatchEvent(new Event('change'));
            }
            window.originalRead = Blob.prototype.arrayBuffer;
            Blob.prototype.arrayBuffer = () => { throw Error('Unexpected main-thread disc copy'); };
        }""")
        picker.set_input_files([folder / 'demo.cue', folder / 'demo.bin'])
        page.wait_for_selector('#launch', state='hidden')
        page.wait_for_function('Module.discCache?.hits > 0')
        for _ in range(60):
            png = page.screenshot(timeout=15000)
            r, g, b = Image.open(BytesIO(png)).convert('RGB').getpixel((600, 425))
            if g > 220 and r < 25 and b < 25:
                break
            page.wait_for_timeout(1000)
        else:
            raise AssertionError('Worker did not display the synthetic green frame')
        assert page.evaluate('window.polls') > 0
        stats = page.evaluate('Module.discCache')
        assert 0 < stats['cached'] <= 4 * 1024 * 1024, stats
        assert 0 < stats['bytes'] < (folder / 'demo.bin').stat().st_size, stats
        assert stats['hits'] > stats['reads'], stats
        if not sdl:
            page.click('#graphics')
            page.click('#retina')
            page.keyboard.press('Escape')
            page.wait_for_function("Module.presenter.status().backend === 'webgl2' && Module.sourceSize[2] === 2")
            assert page.evaluate('Module.presenter.status().width >= 1280')
            assert page.evaluate('Module.presenter.status().simd'), 'Worker did not use SIMD scanout comparison'
            png = page.screenshot(timeout=15000)
            r, g, b = Image.open(BytesIO(png)).convert('RGB').getpixel((600,425))
            assert g > 220 and max(r,b) < 25, (r,g,b)
            page.click('#graphics')
            page.click('#performance')
            page.keyboard.press('Escape')
            page.wait_for_function("Module.presenter.status().backend === 'sdl' && Module.sourceSize[2] === 1")
        page.wait_for_function("Module.runtimeProfile?.ways === 2 && Module.runtimeProfile.rasterMs >= 0 && Number.isFinite(Module.runtimeProfile.sourceQueueMs)")
        page.evaluate("() => { Blob.prototype.arrayBuffer = window.originalRead; }")
        page.click('#states')
        row = page.locator('#slots .row').first
        row.get_by_text('Save', exact=True).click()
        row.locator('img').wait_for()
        page.locator('#saveTools details > summary').click()
        with page.expect_download() as pending:
            page.click('#exportSlot')
        page.locator('#importSlot').set_input_files(pending.value.path())
        page.wait_for_function("document.getElementById('result').textContent.startsWith('Imported')")
        page.locator('#saveTools details > summary').click()
        row = page.locator('#slots .row').nth(1)
        load = row.get_by_text('Load', exact=True)
        if load.is_enabled():
            load.click()
            page.wait_for_function("document.getElementById('result').textContent.startsWith('Loaded')")
        assert not errors, errors
        print('Worker boot and save-state test passed.', stats)
        browser.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--sdl', action='store_true', help='Exercise the SDL audio fallback')
    args = parser.parse_args()
    with TemporaryDirectory() as tmp:
        run_path(str(Path(__file__).with_name('test-disc-only.py')))['write_test_disc'](Path(tmp))
        check(args.root.resolve(), Path(tmp), args.sdl)
