"""Verify performance controls with simulated Wasm reports and actual IndexedDB slots."""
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
        window.FS = {unlink() {}, readFile: () => new Uint8Array([2,7,9]),
            writeFile(path, bytes) {
                if (path !== 'slot0' || bytes.join() !== '2,7,9') throw Error('Wrong save');
                ++window.loads;
            }};
        window.loads = 0;
        Module.states.register(0, 'slot0');
        Module.states.ready(1);
        Module.activeVideo('test', 1);
        Module.sourceSize = [320,240,1,0];
        Module.frameIntervals = new Float64Array(100).fill(16.67);
        Module.frameIntervals[99] = 50;
        window.tick = (speed=1, work=9, draw=2, fill=140) =>
            Module.reportFrame(60*speed, speed, fill, 0, 0, 41, work, draw, 3, 0);
        tick();
        if (!Module.frameSummary.includes('1% low 20 FPS')) throw Error('Incorrect tail');
        tick(1, 9, 2, 80);
        if (!Module.frameSummary.includes('Audio pressure')) throw Error('No advance warning');
        for (let i=0; i<30; ++i) tick();
        for (let i=0; i<15; ++i) tick(.8, 19, 1);
        if (!Module.frameSummary.includes('Sustained slowdown') ||
            !Module.frameSummary.includes('CPU')) throw Error('Missed CPU slowdown');
    }""")
    page.click('#graphics')
    page.click('#timingPanel summary')
    page.wait_for_function("document.getElementById('timingStats').textContent.includes('10 spikes')")
    assert '19.0 ms' in page.inner_text('#timingKey')
    assert page.evaluate("""() => {
        const ctx = document.getElementById('timingGraph').getContext('2d');
        return ctx.getImageData(582, 115, 1, 1).data[0] === 255;
    }""")
    page.click('#maximum')
    page.evaluate("Module.activeVideo('test', 4)")
    page.check('#autoScale')
    page.click('#advancedVideo > summary')
    page.check('#textures')
    page.check('#blend')
    page.click('#done')
    page.evaluate("""() => {
        Module.sourceSize = [1280,960,4,0];
        const slow = () => tick(.75, 9, 12);
        slow(); slow(); slow();
        if (Module.videoFlags & 2 || !(Module.videoFlags & 4) || Module.requestedScale !== 4)
            throw Error('Did not reduce one effect');
        for (let i=0; i<8; ++i) slow();
        if (Module.videoFlags & 6 || Module.requestedScale !== 4) throw Error('Skipped blend');
        for (let i=0; i<8; ++i) slow();
        if (Module.requestedScale !== 3) throw Error('Did not lower resolution');
        Module.activeVideo('test',3);
        if (Module.videoFlags & 6) throw Error('Lost temporary flags on resize');
        // Rasterization is billed to CPU. Keep a beneficial 3→2 change,
        // then roll back a 2→1 change when it does not improve throughput.
        Module.sourceSize = [960,720,3,0];
        const cpu = () => tick(.75,21,.5);
        for (let i=0; i<8; ++i) cpu();
        if (Module.requestedScale !== 2) throw Error('Missed software raster test');
        Module.activeVideo('test',2);
        Module.sourceSize = [640,480,2,0];
        cpu(); tick(1,12,.5); cpu(); tick(1,12,.5);
        if (Module.requestedScale !== 2) throw Error('Discarded useful reduction');
        for (let i=0; i<5; ++i) cpu();
        if (Module.requestedScale !== 1) throw Error('Missing second test');
        Module.activeVideo('test',1);
        Module.sourceSize = [320,240,1,0];
        tick(1,7,.5); cpu(); cpu(); tick(1,7,.5);
        if (Module.requestedScale !== 2) throw Error('No CPU rollback');
        Module.activeVideo('test',2);
        Module.sourceSize = [640,480,2,0];
        for (let i=0; i<25; ++i) cpu();
        if (Module.requestedScale !== 2) throw Error('Repeated ineffective test');
        Module.audioBackend = 'worklet';
        Module.webAudio = {targetMs:54,pressure:true};
        tick();
        if (!Module.frameSummary.includes('Audio pressure')) throw Error('Missed output pressure');
        Module.webAudio.pressure = false;
    }""")

    # A slot must be reloaded before each measured row. Discard reports while
    # the load is pending and discard the transition interval on completion.
    page.click('#states')
    page.locator('#slots .row').first.get_by_text('Save', exact=True).click()
    assert page.evaluate('Module.states.take()') == 1
    page.evaluate('Module.states.complete(0,0,1)')
    page.wait_for_function("document.getElementById('result').textContent.startsWith('Saved')")
    page.click('#videoTab')
    page.select_option('#testSlot', '0')
    page.check('#extendedTest')
    page.on('dialog', lambda dialog: dialog.accept())
    page.click('#calibrate')
    for size in range(1, 5):
        page.wait_for_function('Module.states.take() === -1')
        page.evaluate("""size => {
            if (!Module.benchmarkReplay || Module.requestedScale !== size) throw Error('Trial setup');
            Module.activeVideo('test', size);
            Module.sourceSize = [320*size,240*size,size,0];
            for (let i=0; i<14; ++i) tick(.3);
            Module.states.complete(1,0,1);
            tick(.3);
            Module.frameIntervals.fill(16.7);
            if (size === 4) Module.frameIntervals[99] = 50;
            for (let i=0; i<12; ++i) tick();
        }""", size)
    assert page.evaluate('loads === 4 && !Module.benchmarkReplay && Module.requestedScale === 3')
    assert 'Applied 3×' in page.inner_text('#testResult')
    assert page.evaluate("JSON.parse(localStorage.getItem('r4.optimized.v1')).scale === 3")
    with page.expect_download() as saved:
        page.click('#exportTest')
    report = json.loads(saved.value.path().read_text())
    assert report['rows'][0]['samples'][0]['outputTargetMs'] == 54
    assert report['slot'] == 1 and report['secondsPerScale'] == 12
    assert [row['stable'] for row in report['rows']] == [True, True, True, False]
    assert report['rows'][-1]['tail'] == dict(lowFps=20, spikes=12, worstMs=50, frames=1200)

    # A failed snapshot must restore the previous selection and allow another run.
    page.evaluate("Module.activeVideo('test',3)")
    page.click('#calibrate')
    page.wait_for_function('Module.states.take() === -1')
    page.evaluate('Module.states.complete(1,0,0)')
    assert page.evaluate('Module.requestedScale === 3 && !Module.benchmarkReplay')
    assert 'Could not load' in page.inner_text('#testResult')
    page.reload()
    page.click('#graphics')
    page.click('#performance')
    page.click('#useOptimized')
    assert page.evaluate('Module.requestedScale === 3')
    assert not errors, errors


if __name__ == '__main__':
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=which('chromium'))
        page = browser.new_page()
        page.set_default_timeout(5000)
        check(page)
        browser.close()
