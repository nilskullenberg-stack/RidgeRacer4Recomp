"""Verify cold and offline launches against the staged player on loopback."""
import sys
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from shutil import copytree, which
from tempfile import TemporaryDirectory
from threading import Thread

from playwright.sync_api import sync_playwright

with TemporaryDirectory() as folder, ThreadingHTTPServer(
        ('127.0.0.1', 0), partial(SimpleHTTPRequestHandler, directory=folder)) as server:
    root = Path(copytree(sys.argv[1], folder, dirs_exist_ok=True))
    Thread(target=server.serve_forever, daemon=True).start()
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=which('chromium'))
        ctx = browser.new_context()
        ctx.set_default_timeout(15000)
        page = ctx.new_page()
        page.on('pageerror', lambda ex: print(ex))
        origin = f'http://127.0.0.1:{server.server_port}/'
        page.goto(origin)
        page.wait_for_selector('#pickArea.picker input', state='attached')
        page.click('#offline')
        page.wait_for_function("document.querySelector('#offline').textContent.includes('Player saved')")
        page.evaluate('navigator.serviceWorker.ready.then(() => true)')
        page.wait_for_function('!!navigator.serviceWorker.controller')
        entries = page.evaluate('''async () => {
            const cache = await caches.open((await caches.keys())[0]);
            return (await cache.keys()).map(request => new URL(request.url).pathname);
        }''')
        assert set(entries) == {'/index.html', '/index.js', '/index.wasm', '/index.data',
                                '/licenses.txt', '/apex.webp', '/paddock.webp'}, entries
        page.context.set_offline(True)
        for path in ('', '?worker=1'):
            page.goto(origin + path)
            page.wait_for_selector('#pickArea.picker input', state='attached')
            assert bool(page.evaluate('Module.cpuWorker')) == bool(path)
        # Simulate a new version without touching the supplied build. Both
        # open clients must keep the old build until the last tab closes.
        ctx.set_offline(False)
        page.evaluate("localStorage.setItem('upgrade-marker','kept')")
        other = ctx.new_page()
        other.goto(origin)
        worker = root / 'offline.js'
        script = worker.read_text()
        worker.write_text(script.replace('const version = prefix +', "const version = prefix + 'new-' +"))
        with (root / 'index.html').open('a') as out:
            out.write('<span id="new-build" hidden></span>')
        # A browser-initiated update can finish after the save button's
        # click handler has returned, with no click in the other tab.
        other.evaluate("navigator.serviceWorker.ready.then(reg => reg.update()).then(() => true)")
        for tab in (page, other):
            tab.wait_for_function("document.querySelector('#offline').textContent.includes('close all player tabs')",
                                  polling=100)
            assert tab.locator('#offline').is_disabled()
            assert tab.locator('#new-build').count() == 0
        page.close()
        assert other.evaluate('navigator.serviceWorker.ready.then(reg => !!reg.waiting)')
        other.close()
        fresh = ctx.new_page()
        ctx.set_offline(True)
        fresh.goto(origin + '?worker=1')
        fresh.wait_for_selector('#new-build', state='attached')
        fresh.wait_for_selector('#pickArea.picker input', state='attached')
        assert fresh.evaluate("Module.cpuWorker && localStorage.getItem('upgrade-marker') === 'kept'")
        fresh.wait_for_function("caches.keys().then(keys => keys.length === 1 && keys[0].includes('@new-'))")
        browser.close()
    server.shutdown()
