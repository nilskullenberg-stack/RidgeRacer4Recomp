"""Exercise bounded disc reads and MEMFS cleanup with synthetic browser files."""
from pathlib import Path
from shutil import which

from playwright.sync_api import sync_playwright


def check_picker(page):
    web = Path(__file__).parent
    script = (web / 'performance.js').read_text() + (web / 'disc-picker.js').read_text()
    html = (web / 'shell.html').read_text().replace('{{{ SCRIPT }}}', f'<script>{script}</script>')
    page.route('http://localhost/**', lambda route: route.fulfill(body=html, content_type='text/html'))
    page.goto('http://localhost/')
    page.evaluate("""() => {
        const chunk = 8 * 1024 * 1024;
        const bytes = new Uint8Array(chunk + 2);
        bytes.set([1,2,3], chunk - 1);
        const transfer = new DataTransfer();
        transfer.items.add(new File(['FILE "Track.BIN" BINARY'], 'disc.cue'));
        transfer.items.add(new File([bytes], 'track.bin'));
        window.drop = () => document.querySelector('.garage').dispatchEvent(
            new DragEvent('drop', {dataTransfer: transfer}));
        window.files = new Map();
        window.FS = {
            mkdirTree() {},
            readdir: () => ['.', '..', ...files.keys()],
            unlink: path => files.delete(path.slice(6)),
            writeFile(path, data, options) {
                if (!options.canOwn) throw Error('MEMFS ownership disabled');
                files.set(path.slice(6), data);
            }
        };
        const read = Blob.prototype.arrayBuffer;
        window.fail = true;
        Blob.prototype.arrayBuffer = function() {
            if (this.size > chunk) throw Error('Unbounded read');
            if (fail && this.size === 2) throw Error('Interrupted track');
            return read.call(this);
        };
        window.selection = pickDisc(false);
        drop();
    }""")
    page.wait_for_function("document.querySelector('#pickArea [role=status]').textContent === 'Interrupted track'")
    assert page.evaluate('files.size') == 0
    page.evaluate('fail = false; drop()')
    page.wait_for_selector('#launch', state='hidden')
    assert page.evaluate('selection') == '/disc/disc.cue'
    assert page.evaluate("Array.from(files.get('Track.BIN').slice(-3))") == [1, 2, 3]
    page.evaluate("void pickDisc(true)")
    assert page.evaluate('files.size') == 0


if __name__ == '__main__':
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=which('chromium'))
        check_picker(browser.new_page())
        browser.close()
