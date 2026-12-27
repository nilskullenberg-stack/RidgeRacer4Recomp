"""Replay deterministic browser reports through the public performance controls."""
import json
from pathlib import Path
from shutil import which

from playwright.sync_api import sync_playwright


def check(page):
    web = Path(__file__).parent
    script = '\n'.join((web / name).read_text() for name in ('performance.js', 'disc-picker.js'))
    html = (web / 'shell.html').read_text().replace('{{{ SCRIPT }}}', f'<script>{script}</script>')
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    page.route('https://player.test/**', lambda route: route.fulfill(body=html, content_type='text/html'))
    page.goto('https://player.test/')
    page.evaluate("""() => {
        window.size = n => {
            Module.activeVideo('build-a', n);
            Module.sourceSize = [320*n, 240*n, n, 0];
        };
        window.tick = (work=9,draw=1,speed=1,queue=120,dropped=0) =>
            Module.reportFrame(60*speed, speed, queue, 0, dropped, 41, work, draw, 3, 0);
        Module.frameIntervals = new Float64Array(60).fill(1000/60);
        Module.runtimeProfile = {rasterMs:1, lookups:32};
        Module.reusedFrames = 10;
        size(1);
        tick();
    }""")
    page.click('#graphics')
    page.select_option('#testScene', 'menu')
    page.click('#optimizeMac')
    page.evaluate("""() => {
        for (let n=1; n<=4; ++n) {
            if (Module.requestedScale !== n) throw Error('Wrong scale');
            size(n);
            for (let i=0; i<13; ++i) tick(9,1,1,n===3?235:120,n===4&&i===5?8:0);
        }
    }""")
    assert 'Applied 2×' in page.inner_text('#testResult')
    assert 'audio dropped' in page.inner_text('#testRows')
    assert '50 submitted FPS' in page.inner_text('#testRows')
    page.select_option('#testScene', 'race')
    assert page.is_hidden('#useOptimized')
    page.select_option('#testScene', 'menu')
    assert page.is_visible('#useOptimized')
    with page.expect_download() as export:
        page.click('#exportTest')
    report = json.loads(export.value.path().read_text())
    assert report['rows'][3]['dropped'] == 8
    assert [r['stable'] for r in report['rows']] == [True, True, True, False]
    assert report['rows'][1]['samples'][0]['profile']['lookups'] == 32
    page.evaluate("size(2)")
    page.get_by_text('Stress test', exact=True).click()
    for duration in [30, 120, 300]:
        page.select_option('#stressDuration', str(duration))
        page.click('#stressTest')
        page.evaluate("""n => {
            for(let i=0; i<=n; ++i) tick();
            if (Module.requestedScale !== 2) throw Error('Stress test changed scale');
        }""", duration)
        assert 'Stress test passed' in page.inner_text('#testResult')
        assert '0.1% low 60' in page.inner_text('#testRows')
        assert '100% on time' in page.inner_text('#testRows')
    page.click('#comparison > summary')
    page.set_input_files('#compareReport', {'name': 'wrong.json', 'mimeType': 'application/json', 'buffer': b'{}'})
    page.wait_for_function("document.querySelector('#compareResult').textContent.includes('Choose an R4')")
    report['revision'] = '<u>test build</u>'
    report['rows'][1]['fps'] = 58
    page.set_input_files('#compareReport', {'name': 'older.json', 'mimeType': 'application/json',
                                            'buffer': json.dumps(report).encode()})
    page.wait_for_function("document.querySelector('#compareResult').textContent.includes('+2.0 FPS')")
    assert not page.locator('#compareResult u').count()
    page.click('#maximum')
    page.evaluate('size(4)')
    page.check('#autoScale')
    page.click('#done')
    page.evaluate("""() => {
        // A CPU-only overload should preserve the current resolution.
        Module.runtimeProfile.rasterMs = .2;
        for (let i=0; i<10; ++i) tick(24,.4,.66);
        if (Module.requestedScale !== 4) throw Error('Incorrect CPU downshift');
        // With a real raster bottleneck, reduce 4x to 3x.
        Module.runtimeProfile.rasterMs = 12;
        for (let i=0; i<3; ++i) tick(20,1,.75);
        if (Module.requestedScale !== 3 || !Module.frameSummary.includes('Rendering'))
            throw Error('Missed render bottleneck');
        size(3);
        Module.runtimeProfile.rasterMs = 2;
        // At 12 ms the old all-pixel prediction of 21.33 ms blocked
        // recovery. Scaling 3 ms out of 12 predicts 14.33 ms instead.
        for(let i=0;i<14;++i) tick(11,1);
        if (Module.requestedScale !== 4) throw Error('Missed upscale');
        size(4);
        for(let i=0;i<3;++i) tick(20,1,.75);
        if (Module.requestedScale !== 3) throw Error('Failed upscale stuck');
        size(3);
        for(let i=0;i<14;++i) tick(11,1);
        if (Module.requestedScale !== 3) throw Error('No recovery cooldown');
    }""")
    assert not errors, errors


if __name__ == '__main__':
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=which('chromium'))
        page = browser.new_page()
        page.set_default_timeout(15000)
        check(page)
        browser.close()
