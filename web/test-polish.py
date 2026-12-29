"""Check safe mode, diagnostics and Mac shortcuts without a disc."""
from pathlib import Path
from shutil import which
from playwright.sync_api import sync_playwright


def check(page):
    web = Path(__file__).parent
    source = '\n'.join((web / p).read_text() for p in ('performance.js', 'disc-picker.js'))
    html = (web / 'shell.html').read_text().replace('{{{ SCRIPT }}}', f'<script>{source}</script>')
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    page.route('https://player.test/**', lambda route: route.fulfill(body=html, content_type='text/html'))
    page.goto('https://player.test/')
    page.click('#openGuide')
    assert page.locator('#guide').is_visible()
    page.keyboard.press('Escape')
    page.evaluate("""() => {
        document.getElementById('launch').hidden = true;
        for(const id of ['tinyMeter','twoWay','contrastMode','profileWork']) {
            const el=document.getElementById(id);
            el.checked = true;
            el.dispatchEvent(new Event('change'));
        }
        Module.activeVideo('test', 1);
        Module.runtimeProfile = {rasterMs:2, primitives:44, misses:1, lookups:10, ways:2,
            sourceMissingMs:9, outputMissingMs:2};
        Module.sourceSize = [320,240,1,0];
        Module.reportFrame(60,1,90,11,0,40,8,2,6,0);
    }""")
    meter = page.locator('#meter')
    assert meter.inner_text() == '60.0 FPS'
    pos = meter.bounding_box()
    page.mouse.move(pos['x'] + 6, pos['y'] + 6)
    page.mouse.down()
    page.mouse.move(80, 600, steps=5)
    page.mouse.up()
    assert meter.get_attribute('data-edge') == 'bottom'
    assert meter.get_attribute('data-side') == 'left'
    assert meter.inner_text() == '60.0 FPS'
    meter.click()
    for info in ['Block hits 90.0%', 'Raster 2.00', 'source 9 · output 2 ms']:
        assert info in meter.inner_text(), meter.inner_text()
    page.keyboard.press('Alt+2')
    assert page.evaluate('Module.requestedScale === 2')
    page.keyboard.down('Alt')
    page.keyboard.down('b')
    assert page.evaluate('Module.compareNative')
    page.keyboard.up('Alt')
    page.keyboard.up('b')
    assert not page.evaluate('Module.compareNative')
    saved = page.evaluate("localStorage['r4.graphics.v1']")
    page.goto('https://player.test/?safe=1')
    assert page.evaluate('Module.safeMode && Module.requestedScale === 1 && !Module.twoWay')
    assert page.evaluate("localStorage['r4.graphics.v1']") == saved
    page.click('#safeMode')
    page.wait_for_url('https://player.test/')
    assert page.evaluate('!Module.safeMode && Module.requestedScale === 2 && Module.twoWay && !Module.profileWork')
    page.evaluate("""() => {
        document.getElementById('launch').hidden = true;
        Object.defineProperty(navigator, 'clipboard', {value:{
            writeText: async text => {window.summaryText = text;}
        }});
        Module.activeVideo('test', 2);
        Module.sourceSize = [640,480,2,0];
        Module.runtimeProfile = {sourceMissingMs:0,outputMissingMs:8};
        Module.reportFrame(60,1,20,8,0,48,9,2,5,0);
    }""")
    page.click('#graphics')
    page.click('#timingPanel summary')
    page.wait_for_selector('#healthSpeed:visible')
    assert page.inner_text('#healthSpeed') == '100%'
    assert 'Extra cushion' in page.inner_text('#advice')
    page.click('#copyStats')
    assert 'Gaps 8.0 ms' in page.evaluate('window.summaryText')
    page.evaluate("""() => {
        navigator.clipboard.writeText = () => Promise.reject();
        Module.runtimeProfile = {sourceMissingMs:12,outputMissingMs:0};
        Module.reportFrame(30,.5,0,12,0,48,28,2,1,0);
    }""")
    page.click('#copyStats')
    page.wait_for_selector('#diagnostics:visible')
    assert 'Simulation is behind' in page.input_value('#diagnostics')
    page.click('#advancedVideo > summary')
    page.click('#systems > summary')
    page.select_option('#audioReserve','72')
    page.check('#profileWork')
    page.click('#restoreVideo')
    assert page.evaluate('!Module.twoWay && !Module.profileWork && Module.audioReserve === 28')
    assert not errors, errors


if __name__ == '__main__':
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=which('chromium'))
        page = browser.new_page()
        page.set_default_timeout(5000)
        check(page)
        browser.close()
