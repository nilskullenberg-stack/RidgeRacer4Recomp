"""Browser save tools with real IndexedDB and a simulated v5 runtime."""
from pathlib import Path
from shutil import which

from playwright.sync_api import sync_playwright


def check(page):
    web = Path(__file__).parent
    script = '\n'.join((web / n).read_text() for n in ('performance.js', 'disc-picker.js'))
    html = (web / 'shell.html').read_text().replace('{{{ SCRIPT }}}', f'<script>{script}</script>')
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    page.on('dialog', lambda dialog: dialog.accept('First race') if dialog.type == 'prompt' else dialog.accept())
    page.route('https://player.test/**', lambda route: route.fulfill(body=html, content_type='text/html'))
    page.set_default_timeout(12000)

    def boot():
        page.goto('https://player.test/')
        page.evaluate("""() => {
            window.state = new Uint32Array(9 + 16 * 5);
            state.set([0x50535842,5,5,6,7,8,9,16,0]);
            for (let i=0;i<16;i++) state.set([i+1,0,4,0,0],9+i*5);
            window.FS = {
                unlink() {},
                readFile: () => new Uint8Array(state.buffer).slice(),
                writeFile: (p,b) => window.loaded = [p, b.at(-4)]
            };
            for (let i=0;i<3;i++) Module.states.register(i,'slot'+i);
            Module.states.ready(true);
        }""")
        page.keyboard.press('F2')
        page.wait_for_selector('#slots .row')
        page.click('#saveTools summary')

    def complete(index):
        assert page.wait_for_function('Module.states.take()').json_value() == index
        page.evaluate('n => Module.states.complete(n<0, Math.abs(n)-1, true)', index)

    def message(part):
        page.wait_for_function("key => document.getElementById('result').textContent.includes(key)", arg=part)

    def upload(data):
        page.locator('#importSlot').set_input_files({
            'name':'race.r4save', 'mimeType':'application/octet-stream', 'buffer':data})

    boot()
    page.evaluate('state[state.length-1] = 17')
    page.locator('#slots .row').nth(1).get_by_text('Save', exact=True).click()
    complete(2)
    message('Saved')
    page.click('#pinSlot')
    message('updated')
    page.click('#renameSlot')
    page.wait_for_function("document.querySelector('#slots').textContent.includes('First race')")
    with page.expect_download() as download:
        page.click('#exportSlot')
    data = download.value.path().read_bytes()
    upload(data[:-1])
    message('Invalid')
    upload(data)
    page.evaluate('state[2] = 42')
    complete(1)
    message('incompatible')
    page.evaluate('state[2] = 5')
    upload(data)
    complete(1)
    message('Imported')
    page.check('#keepBeforeLoad')
    page.click('#done')
    for n in range(4):
        page.evaluate('n => state[state.length-1] = n', n)
        page.keyboard.press('Alt+s')
        complete(1)
        page.wait_for_function("!document.getElementById('saveTools').disabled")
    page.evaluate('state[state.length-1] = 99')
    page.keyboard.press('Alt+l')
    complete(1)
    complete(-1)
    assert page.evaluate('loaded') == ['slot0',3]
    boot()
    assert 'First race' in page.locator('#slots .row').first.inner_text()
    assert page.locator('#slots .row').count() == 7
    assert page.is_checked('#keepBeforeLoad')
    assert page.evaluate("document.querySelector('#panel').scrollWidth <= document.querySelector('#panel').clientWidth")
    rows = page.locator('#slots .row')
    rows.filter(has_text='Before load').get_by_text('Load', exact=True).click()
    complete(-1)
    assert page.evaluate('loaded') == ['slot0',99]
    rows.filter(has_text='Slot 1').get_by_text('Load', exact=True).click()
    complete(1)
    complete(-1)
    assert page.evaluate('loaded') == ['slot0',17]
    page.select_option('#manageSlot','0')
    page.click('#deleteSlot')
    message('deleted')
    assert 'Empty' in rows.filter(has_text='Slot 1').inner_text()
    assert not errors, errors


if __name__ == '__main__':
    with sync_playwright() as p:
        browser = p.chromium.launch(executable_path=which('chromium'))
        check(browser.new_page(viewport={'width':375, 'height':750}))
        browser.close()
        print('Save tools passed.')
