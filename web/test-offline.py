"""Verify cold and offline launches against the staged player on loopback."""
import sys
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from shutil import which
from threading import Thread

from playwright.sync_api import sync_playwright

with ThreadingHTTPServer(('127.0.0.1', 0), partial(SimpleHTTPRequestHandler, directory=sys.argv[1])) as server:
    Thread(target=server.serve_forever, daemon=True).start()
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=which('chromium'))
        page = browser.new_page()
        page.set_default_timeout(15000)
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
        browser.close()
    server.shutdown()
