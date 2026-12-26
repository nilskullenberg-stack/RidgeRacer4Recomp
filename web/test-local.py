"""Exercise standalone loader logic with a synthetic HTTPS document and no server."""
from pathlib import Path
from shutil import which
from playwright.sync_api import sync_playwright

WEB = Path(__file__).resolve().parent
# Use the real picker with a small loader that exercises both Emscripten
# resource fetch paths, including Wasm streaming from a file-backed Blob.
loader = (WEB / 'performance.js').read_text() + (WEB / 'disc-picker.js').read_text() + """
(async () => {
  await WebAssembly.instantiateStreaming(fetch(Module.locateFile('index.wasm')));
  const req = new XMLHttpRequest();
  req.open('GET', Module.locateFile('index.data'));
  req.onload = () => {
    if (req.responseText === 'sample') pickDisc(false);
  };
  req.send();
})();
"""
def file(name, data):
    return {'name': name, 'mimeType': 'application/octet-stream', 'buffer': data}


with sync_playwright() as pw:
    browser = pw.chromium.launch(executable_path=which('chromium'))
    page = browser.new_page(viewport={'width': 1440, 'height': 900}, device_scale_factor=2)
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    page.route('https://example.test/', lambda route: route.fulfill(
        content_type='text/html', body=(WEB / 'shell.html').read_text()))
    page.route('https://example.test/apex.webp', lambda route: route.fulfill(
        path=WEB / 'apex.webp', content_type='image/webp'))
    page.goto('https://example.test/')
    assert page.evaluate("document.querySelector('.poster').naturalWidth > 0")
    page.on('request', lambda request: errors.append(request.url)
            if request.url.startswith(('http:', 'https:')) and request.url not in ('https://example.test/', 'https://example.test/apex.webp') else None)
    page.context.set_offline(True)

    picker = page.locator('#pickArea input')
    script = file('index.js', loader.encode())
    data = file('index.data', b'sample')
    picker.set_input_files([data, script])
    assert 'Command' in page.inner_text('#pickArea')
    picker.set_input_files([data, script, file('index.wasm', b'invalid')])
    page.get_by_text('Cannot read', exact=False).wait_for(timeout=3000)
    picker.set_input_files([data, script, file('index.wasm', b'\x00asm\x01\0\0\0')])
    page.locator('#pickArea.picker input').wait_for(timeout=5000)
    page.click('#graphics')
    assert page.evaluate('Module.videoScale()') == 1
    assert page.evaluate('Module.videoFlags') == 1
    page.click('#advancedVideo > summary')
    page.click('#crisp')
    assert page.evaluate('Module.videoFlags === 0 && Module.canvas.classList.contains("edge")')
    page.click('#hd')
    assert page.evaluate('Module.videoScale() === 2 && Module.videoFlags === 0')
    page.click('#performance')
    assert page.evaluate('Module.videoFlags === 1 && !Module.canvas.classList.contains("edge")')
    page.click('#done')
    page.evaluate("""() => {
        document.getElementById('launch').hidden = true;
        const ctx = Module.canvas.getContext('2d');
        ctx.fillStyle = '#ffaa00';
        window.paintTimer = setInterval(() => ctx.fillRect(0, 0, 640, 480), 40);
    }""")
    page.click('#capture')
    page.wait_for_selector("#capture:enabled", timeout=5000)
    # During play the launcher releases decoded images. The saved cover
    # and thumbnail should only be decoded again on the next launch.
    assert page.locator('#strip img').count() == 0
    assert page.locator('#cover').get_attribute('src') is None
    assert 'Cover saved' in page.inner_text('#photoStatus')
    page.evaluate("clearInterval(window.paintTimer)")
    page.reload()
    page.wait_for_selector('#cover', timeout=3000)
    assert page.locator('#strip img').count() == 1
    assert page.evaluate('document.getElementById("cover").naturalWidth > 0')
    page.click('#clearPhotos')
    assert page.locator('#cover').is_hidden()
    assert not errors, errors
    browser.close()
