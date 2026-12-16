"""Exercise the staged player with an original PS-X EXE and no game data.

Run with Python Playwright, pycdlib, Pillow and Chromium installed.
"""
import io
import mimetypes
import struct
import sys
from pathlib import Path
from shutil import which
from tempfile import TemporaryDirectory

import pycdlib
from PIL import Image
from playwright.sync_api import sync_playwright


def write_test_disc(folder):
    # Set up a 320x240 display, fill it green, then spin in guest RAM.
    code = [0x3c081f80]

    def gpu(value, reg=0x1814):
        code.extend([0x3c090000 | (value >> 16), 0x35290000 | (value & 65535), 0xad090000 | reg])

    for value in (0, 0x08000001, 0x05000000, 0x06c60260, 0x07042018, 0x03000000):
        gpu(value)
    for value in (0x0200ff00, 0, 0x00f00140):
        gpu(value, 0x1810)
    code.extend([0x1000ffff, 0])
    exe = bytearray(6144)
    exe[:8] = b'PS-X EXE'
    for offset, value in [(0x10, 0x80010000), (0x18, 0x80010000), (0x1c, 4096), (0x30, 0x801ffff0)]:
        struct.pack_into('<I', exe, offset, value)
    struct.pack_into(f'<{len(code)}I', exe, 2048, *code)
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


def check(root, folder):
    requests = []
    origin = 'https://player.test/'
    assets = {'index.html', 'index.js', 'index.wasm', 'index.data', 'sunset.webp'}

    def serve(route):
        request = route.request
        name = request.url.removeprefix(origin) or 'index.html'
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
        page.goto(origin)
        picker = page.locator('#pickArea.picker input')
        picker.wait_for(state='attached')
        picker.set_input_files([folder / 'demo.cue', folder / 'demo.bin'])
        page.wait_for_selector('#launch', state='hidden')
        for _ in range(60):
            page.wait_for_timeout(1000)
            png = page.screenshot(timeout=15000)
            r, g, b = Image.open(io.BytesIO(png)).convert('RGB').getpixel((600, 425))
            if g > 220 and r < 25 and b < 25:
                break
        else:
            raise AssertionError('Test program did not fill the screen green')
        assert set(requests) == {('GET', name) for name in assets}, requests
        browser.close()


if __name__ == '__main__':
    with TemporaryDirectory() as tmp:
        write_test_disc(Path(tmp))
        check(Path(sys.argv[1]).resolve(), Path(tmp))
        print('Disc-only player booted the test program locally.')
