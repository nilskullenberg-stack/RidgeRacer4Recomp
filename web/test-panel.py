"""Run with Python Playwright and Chromium. Simulates the Wasm side of the menu."""
from pathlib import Path
from shutil import which

from playwright.sync_api import sync_playwright


def start_runtime(page):
    page.evaluate("""() => {
        window.FS = {
            unlink: path => window.released = path,
            readFile: () => new Uint8Array([1, 2, 3]),
            writeFile: (path, data) => window.loaded = [path, ...data]
        };
        for (let i = 0; i < 12; i++) Module.states.register(i, '/openbios/slot' + i);
        Module.states.ready(1);
    }""")
    page.keyboard.press("F2")
    page.wait_for_selector("#slots .row")
    assert page.locator("#slots .row").count() == 12


def check_picker(page):
    page.set_viewport_size({"width": 375, "height": 720})
    page.evaluate("""() => {
        window.written = [];
        window.FS = {mkdirTree() {}, readdir: () => ['.', '..'],
                     writeFile: path => written.push(path)};
        window.selected = pickDisc(false);
    }""")
    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
    page.locator('#pickArea input').set_input_files([
        {"name": "missing.cue", "mimeType": "text/plain", "buffer": b'FILE "other.bin" BINARY'},
        {"name": "track.bin", "mimeType": "application/octet-stream", "buffer": b'123'},
    ])
    page.wait_for_function("document.querySelector('#pickArea input').disabled === false")
    assert "every BIN" in page.inner_text("#pickArea")
    page.locator('#pickArea input').set_input_files([
        {"name": "game.cue", "mimeType": "text/plain",
         "buffer": b'FILE "track.bin" BINARY\n TRACK 01 MODE2/2352\n INDEX 01 00:00:00'},
        {"name": "track.bin", "mimeType": "application/octet-stream", "buffer": b'123'},
    ])
    page.wait_for_function("document.querySelector('#pickArea input').disabled === false")
    assert "copy finished" in page.inner_text("#pickArea")
    assert page.evaluate("window.written") == []
    page.evaluate("""() => {
        const dataTransfer = new DataTransfer();
        dataTransfer.items.add(new File(['FILE "Track.BIN" BINARY'], 'game.CUE'));
        dataTransfer.items.add(new File(['123'], 'track.bin'));
        document.querySelector('.garage').dispatchEvent(new DragEvent('drop', {dataTransfer}));
    }""")
    page.wait_for_selector("#launch", state="hidden", timeout=3000)
    assert page.evaluate("window.selected") == "/disc/game.CUE"
    assert page.evaluate("window.written") == ["/disc/game.CUE", "/disc/Track.BIN"]
    page.click("#graphics")
    assert page.evaluate("document.querySelector('#panel').scrollWidth <= document.querySelector('#panel').clientWidth")
    assert page.locator("#scale").is_hidden()
    page.click("#advancedVideo > summary")
    page.click("#quality")
    assert page.is_checked("#adaptiveAudio")
    assert page.is_checked("#movieAssist")
    assert not page.is_checked("#preservePitch")
    page.check("#preservePitch")
    assert page.evaluate("Module.preservePitch")
    page.uncheck("#movieAssist")
    page.uncheck("#adaptiveAudio")
    assert page.is_disabled("#preservePitch")
    assert not page.evaluate("Module.preservePitch")
    page.uncheck("#showMeter")
    page.locator("#brightness").fill("110")
    page.reload()
    assert page.evaluate("Module.videoFlags === 3 && !Module.adaptiveAudio && !Module.movieAssist")
    assert "110%" in page.evaluate("Module.canvas.style.filter")
    page.evaluate("Module.reportFrame(59.94, 1, 150, 0, 0, 46)")
    assert page.locator("#meter").is_hidden()
    page.click("#graphics")
    page.click("#advancedVideo > summary")
    assert page.is_checked("#preservePitch")
    page.check("#adaptiveAudio")
    assert page.evaluate("Module.preservePitch")
    page.click("#classic")
    assert page.evaluate("Module.videoFlags === 0")
    page.click("#restoreVideo")
    assert page.evaluate("!Module.preservePitch && Module.adaptiveAudio && Module.movieAssist && Module.canvas.style.filter === 'none'")
    page.set_viewport_size({"width": 1280, "height": 720})
    page.click("#done")
    check_pads(page)
    page.reload()


def check_launch(page, web, script):
    # Hold Wasm startup until after a valid selection. The picker must
    # attach from the external pre-js and never touch the FS before main.
    origin = "http://boot.test/"
    html = (web / "shell.html").read_text().replace(
        "{{{ SCRIPT }}}", '<script src="index.js"></script>')
    requests = []
    def serve(route):
        name = route.request.url.removeprefix(origin)
        requests.append(name)
        if not name:
            route.fulfill(body=html, content_type="text/html")
        elif name == "index.js":
            route.fulfill(body=script, content_type="text/javascript")
        elif name in ("apex.webp", "paddock.webp"):
            route.fulfill(path=web / name, content_type="image/webp")
        else:
            route.abort()
    page.route(origin + "**", serve)
    page.goto(origin)
    assert "apex.webp" in requests and "paddock.webp" not in requests
    page.click("#changeCover")
    page.wait_for_function("document.querySelector('.poster').currentSrc.endsWith('paddock.webp')")
    requests.clear()
    page.reload()
    assert "paddock.webp" in requests and "apex.webp" not in requests
    for w, h in [(320, 568), (390, 844), (768, 1024), (1280, 720), (1512, 982)]:
        page.set_viewport_size({"width": w, "height": h})
        assert page.evaluate("launch.scrollWidth <= launch.clientWidth && document.body.scrollWidth <= innerWidth")
        assert page.locator("#pickArea input").is_visible()
    page.locator("#pickArea input").set_input_files([
        {"name": "game.cue", "mimeType": "text/plain", "buffer": b'FILE "game.bin" BINARY'},
        {"name": "game.bin", "mimeType": "application/octet-stream", "buffer": b'123'},
    ])
    page.wait_for_function("document.querySelector('#pickArea [role=status]').textContent.includes('Preparing')")
    assert page.evaluate("""async () => {
        window.FS = {mkdirTree() {}, readdir: () => [], writeFile() {}};
        return await pickDisc(false);
    }""") == "/disc/game.cue"
    assert page.locator(".poster").get_attribute("src") is None
    page.evaluate("void pickDisc(true)")
    assert page.locator(".poster").get_attribute("src") == "paddock.webp"
    assert "Unable to open" in page.inner_text("#pickArea")
    page.unroute(origin + "**", serve)


def check_pads(page):
    page.evaluate("""() => {
        const pad = index => ({index, connected:true, mapping:'standard',
            buttons:Array.from({length:16}, () => ({pressed:false})), axes:[0,0]});
        window.pads = [pad(0), pad(1)];
        navigator.getGamepads = () => pads;
        pads[0].buttons[14].pressed = true;
        pads[0].buttons[0].pressed = true;
        pads[0].axes[0] = 1;
        pads[1].buttons[15].pressed = true;
        pads[1].buttons[2].pressed = true;
    }""")
    def read():
        return page.evaluate("[Module.readPads(), Module.secondPad]")

    def select(mode):
        page.click('#controls')
        page.select_option('#players', mode)
        assert read() == [65535, -1 if mode == 'solo' else 65535]
        page.click('#done')
        page.wait_for_function('document.activeElement === Module.canvas')

    select('pads')
    assert read() == [0xffff ^ 0x4080, 0xffff ^ 0x8020]
    page.evaluate("pads[0] = null")
    assert read() == [0xffff, 0xffff ^ 0x8020]
    select('mixed')
    page.keyboard.down('ArrowLeft')
    assert read() == [0xff7f, 0xffff ^ 0x8020], read()
    page.keyboard.up('ArrowLeft')
    select('keys')
    page.keyboard.down('z')
    page.keyboard.down('l')
    assert read() == [0xbfff, 0xffdf]
    page.keyboard.down('Control')
    page.keyboard.up('l')
    page.keyboard.up('Control')
    assert read() == [0xbfff, 0xffff]
    page.keyboard.down('l')
    page.evaluate("window.dispatchEvent(new Event('blur'))")
    assert read() == [65535, 65535]
    page.keyboard.up('z')
    page.keyboard.up('l')
    select('solo')
    page.evaluate('pads.length = 0')
    assert read() == [65535, -1]


def check_panel(page):
    web = Path(__file__).parent
    script = (web / "performance.js").read_text() + (web / "disc-picker.js").read_text(encoding="utf-8")
    check_launch(page, web, script)
    html = (web / "shell.html").read_text(encoding="utf-8")
    html = html.replace("{{{ SCRIPT }}}", f"<script>{script}</script>")
    page.route("http://localhost/**", lambda route: route.fulfill(
        body=html, content_type="text/html"))
    page.route("http://localhost/apex.webp", lambda route: route.fulfill(
        path=web / "apex.webp", content_type="image/webp"))
    page.goto("http://localhost/")
    check_picker(page)
    page.evaluate("""() => {
        Object.defineProperty(document, 'hidden', {value:true, configurable:true});
        window.resumed = false;
        Module.whenVisible().then(() => window.resumed = true);
        document.dispatchEvent(new Event('visibilitychange'));
    }""")
    assert not page.evaluate("window.resumed")
    page.evaluate("""() => {
        delete document.hidden;
        document.dispatchEvent(new Event('visibilitychange'));
    }""")
    page.wait_for_function("window.resumed")
    page.evaluate("Module.whenVisible()")
    page.click("#graphics")
    assert page.evaluate("Module.videoFlags") == 1
    assert page.locator("#standardPresets button:visible").count() == 8
    page.click('#battery')
    assert page.evaluate('Module.battery && Module.reportFrame(60,1,130,0,0,40,6,1,9,0) === 2')
    page.click('#automatic')
    assert page.evaluate('!Module.battery && Module.requestedScale === 3')
    assert page.is_checked('#autoScale')
    page.click('#retina')
    page.click('#advancedVideo > summary')
    page.click('#rememberScene')
    page.click('#performance')
    page.click('#recallScene')
    assert page.evaluate('Module.requestedScale === 2')
    assert page.input_value('#upscale') == 'webgl2'
    assert page.is_enabled('#sharpen')
    for name, factor, flags in [("ultraHD", 3, 128), ("maximumHD", 4, 192)]:
        page.click("#" + name)
        assert page.evaluate("[Module.requestedScale, Module.videoFlags]") == [factor, flags]
        assert page.locator("#"+name).get_attribute("aria-pressed") == "true"
        assert page.locator(".presets [aria-pressed=true]").count() == 1
        assert page.is_disabled('#sharpen')
    page.reload()
    page.click("#graphics")
    assert page.inner_text("#presetStatus") == "Maximum HD"
    page.click("#performance")
    assert page.evaluate("Module.videoFlags") == 1
    page.click("#advancedVideo > summary")
    page.select_option("#scale", "2")
    page.check("#textures")
    page.check("#blend")
    assert page.evaluate("Module.videoFlags") == 7
    page.reload()
    assert page.evaluate("Module.videoScale()") == 2
    assert page.evaluate("Module.videoFlags") == 7
    page.click("#graphics")
    page.click("#advancedVideo > summary")
    page.evaluate("Module.activeVideo('abc1234', 1)")
    note = page.locator("#videoNote")
    assert "Using 1×" in note.inner_text() and "Build abc1234" in note.inner_text()
    assert page.evaluate("Module.requestedScale === 1")
    page.select_option("#scale", "2")
    assert "Switching to 2×" in note.inner_text()
    page.evaluate("Module.activeVideo('abc1234', 2)")
    assert "Active resolution · 2×" in note.inner_text()
    page.check("#allFrames")
    assert page.evaluate("Module.videoFlags") == 15
    assert all(page.evaluate("Module.reportFrame(36, .60, 5, 400, 0, 45, 22, 5, .8, 0)") == 0
               for _ in range(3))
    page.click("#performance")
    assert "Switching to 1×" in note.inner_text() and "Build abc1234" in note.inner_text()
    for name, size, flags in [("ultra", 3, 0), ("cinema", 3, 3), ("maximum", 4, 0)]:
        page.click("#" + name)
        assert page.evaluate("[Module.requestedScale, Module.videoFlags]") == [size, flags]
        assert page.locator(".presets [aria-pressed=true]").count() == 1
        page.evaluate("size => Module.activeVideo('abc1234', size)", size)
    page.select_option("#textureLod", "2")
    assert page.evaluate("Module.videoFlags") == 128
    page.check("#textures")
    assert page.evaluate("Module.videoFlags") == 2
    page.uncheck("#textures")
    page.click("#detailPanel summary")
    capture = """() => {
        const source = new Uint16Array(65536).fill(0x801f);
        const target = new Uint16Array(262144);
        source[0] = 0;
        const used = Module.texturePage(42, source, target);
        return [used, target[0], target[2]];
    }"""
    assert page.evaluate(capture) == [0, 0, 0]
    with page.expect_download() as info:
        page.click("#savePage")
    file = info.value
    assert file.suggested_filename == "r4-0000002a.png"
    page.set_input_files("#packFiles", {"name": file.suggested_filename,
                         "mimeType": "image/png", "buffer": file.path().read_bytes()})
    page.wait_for_function("Module.reloadPack")
    assert page.evaluate(capture) == [1, 0, 0x801f]
    assert page.evaluate(capture.replace("0x801f", "0x03e0")) == [1, 0, 0x001f]
    page.set_input_files("#packFiles", {"name": "bad.png", "mimeType": "image/png", "buffer": b"bad"})
    assert "unchanged" in page.inner_text("#packStatus")
    assert page.evaluate(capture)[0] == 1
    page.click("#clearPack")
    assert page.evaluate(capture)[0] == 0
    page.select_option("#textureLod", "0")
    page.evaluate("Module.sourceSize = [1280, 960, 4, 0]")
    page.evaluate("Module.reportFrame(59.94, 1, 120, 0, 0, 50)")
    assert "1280×960" in page.inner_text("#sourceInfo")
    page.click("#compare")
    assert page.evaluate("Module.compareNative && Module.videoScale() === 4")
    page.wait_for_function("!Module.compareNative", timeout=4000)
    assert "Selected · 4×" in page.inner_text("#preview")
    page.keyboard.press("Escape")
    page.wait_for_selector("#preview", state="hidden")
    page.click("#graphics")
    page.evaluate("Module.sourceSize = [320, 192, 1, 1]")
    page.evaluate("Module.reportFrame(59.94, 1, 120, 0, 0, 50)")
    assert "Movie · native" in page.inner_text("#sourceInfo")
    assert page.locator("#scanlines").is_hidden()
    page.click("#advancedVideo > summary")
    page.check("#autoScale")
    page.keyboard.press("Escape")
    page.evaluate("""() => {
        const sample = () => Module.reportFrame(45,.75,80,0,0,42,18,3,1,0);
        for (let i=0; i<5; i++) sample();
        if (Module.requestedScale !== 4) throw Error('movie changed resolution');
        Module.sourceSize = [1280,960,4,0];
        sample(); sample();
        if (Module.requestedScale !== 4) throw Error('brief spike changed resolution');
        sample();
        if (Module.requestedScale !== 3) throw Error('no downshift');
        Module.activeVideo('test', 3);
        if (document.getElementById('scale').value !== '4') throw Error('lost ceiling');
        Module.sourceSize = [960,720,3,0];
        for (let i=0; i<13; i++) Module.reportFrame(60,1,120,0,0,43,6,1,9,0);
        if (Module.requestedScale !== 4) throw Error('no recovery');
        Module.activeVideo('test', 4);
    }""")
    # Run the live calibration protocol with simulated per-second Wasm reports.
    page.click("#graphics")
    page.click("#calibrate")
    page.evaluate("""() => {
        for(let scale=1;scale<=4;scale++) {
            if(Module.videoScale() !== scale) throw Error('wrong trial scale');
            Module.activeVideo('test',scale);
            Module.sourceSize = [320,192,1,1];
            for(let i=0;i<8;i++) Module.reportFrame(60,1,120,0,0,43,6,1,9,0);
            if(Module.videoScale() !== scale) throw Error('movie counted');
            Module.sourceSize = [320*scale,240*scale,scale,0];
            for(let i=0;i<6;i++) Module.reportFrame(60,1,120,scale===4?5:0,0,43,6,1,9,0);
            if(JSON.parse(localStorage['r4.graphics.v1']).scale!==4) throw Error('persisted trial');
        }
    }""")
    assert "3×" in page.inner_text("#testResult")
    assert page.evaluate("Module.videoScale()") == 4
    with page.expect_download() as saved:
        page.click("#exportTest")
    import json
    report = json.loads(saved.value.path().read_text())
    assert [r['stable'] for r in report['rows']] == [True,True,True,False]
    assert report['rows'][3]['missing'] == 25
    page.click("#applyTest")
    assert page.evaluate("Module.videoScale()") == 3
    page.evaluate("Module.activeVideo('test',3)")
    page.click("#calibrate")
    page.click("#stopTest")
    assert page.evaluate("Module.videoScale()") == 3
    page.click("#maximum")
    page.evaluate("Module.activeVideo('test',4)")
    page.click("#advancedVideo > summary")
    page.locator("#masterVolume").fill("35")
    page.reload()
    assert page.evaluate("Module.masterVolume") == 35
    page.click("#graphics")
    if not page.evaluate("document.getElementById('advancedVideo').open"):
        page.click("#advancedVideo > summary")
    page.check("#scanlines")
    page.locator("#contrast").fill("110")
    page.locator("#saturation").fill("80")
    page.reload()
    assert page.evaluate("Module.videoScale() === 4 && !document.getElementById('raster').hidden")
    assert "saturate(" in page.evaluate("Module.canvas.style.filter")
    page.click("#graphics")
    page.click("#advancedVideo > summary")
    page.click("#restoreVideo")
    assert page.locator("#raster").is_hidden()
    assert page.evaluate("Module.masterVolume") == 100
    page.reload()
    assert page.evaluate("Module.videoScale()") == 1
    assert page.evaluate("Module.videoFlags") == 1
    page.evaluate("() => Promise.all([Module.nextTask(), Module.nextTask()])")
    page.evaluate("Module.audioRate = .8; Module.frameP95 = 21.3")
    page.evaluate("Module.reportFrame(29.97, 1, 125, 2.5, 0, 46)")
    meter = page.locator("#meter")
    assert meter.inner_text() == "30.0 FPS · 100% speed"
    meter.click()
    assert "Underrun 2.5 ms" in meter.inner_text()
    assert "Audio rate 80%" in meter.inner_text()
    page.evaluate("Module.stretchActive = true; Module.reportFrame(50,.83,90,0,0,46)")
    assert "80% · Stretch" in meter.inner_text()
    page.evaluate("Module.stretchActive = false")
    assert "Frame time p95 21.3 ms" in meter.inner_text()
    # The observed slow menu spent almost all its time outside presentation.
    menu = "Module.reportFrame(24.3, .62, 0, 378.7, 0, 62, 25.1, 1, 1, 0, 246, 0, 1, 2345)"
    assert all(page.evaluate(menu) == 0 for _ in range(5))
    assert "Over budget by 9.4 ms" in meter.inner_text()
    assert "Idle skip 2345 cycles/frame" in meter.inner_text()
    slow = "Module.reportFrame(36, 0.60, 5, 400, 0, 45, 22, 5, 0.8, 0, 12345)"
    assert page.evaluate(slow) == 0
    assert page.evaluate(slow) == 1
    assert "Interpreted 12345 insns/frame" in meter.inner_text()
    assert "Work 22.0 · Draw 5.0 · Wait 0.8 ms" in meter.inner_text()
    assert page.evaluate("Module.reportFrame(26, 0.66, 5, 300, 0, 44, 22, 3, 0.3, 13)") == 1
    assert page.evaluate("Module.reportFrame(24, 0.60, 5, 400, 0, 45, 24, 3, 0.8, 12)") == 0
    page.click("#full")
    page.wait_for_function("!!document.fullscreenElement")
    assert meter.is_visible()
    page.evaluate("Module.reportFrame(59.94, 1, 150, 0, 0, 42, 11, 1, 4, 0, 11000, 2.4, 2)")
    assert "Over budget" not in meter.inner_text()
    assert "Video decode 2.4 ms · 2×" in meter.inner_text()
    page.evaluate("Module.reportFrame(40, 0.67, -1, 0, 0, 0)")
    assert "Audio stats unavailable" in meter.inner_text()
    start_runtime(page)
    row = page.locator("#slots .row").first
    save = row.get_by_text("Save", exact=True)
    load = row.get_by_text("Load", exact=True)
    assert load.is_disabled()
    save.click()
    assert page.evaluate("Module.states.take()") == 1
    assert page.evaluate("Module.states.take()") == 0
    page.evaluate("Module.states.thumbnail(new Uint32Array([0xff00ff00]), 0, 1, 1)")
    page.evaluate("Module.states.complete(0, 0, 1)")
    page.wait_for_function("document.querySelector('#result').textContent.startsWith('Saved')")

    assert page.evaluate("window.released") == "/openbios/slot0"
    page.on("dialog", lambda dialog: dialog.accept())
    save.click()
    assert page.evaluate("Module.states.take()") == 1
    page.evaluate("Module.states.complete(0, 0, 0)")
    assert "failed" in page.locator("#result").inner_text()
    # Reject the date after the replacement bytes were queued. The original
    # snapshot and preview must still match on reopening the database.
    save.click()
    assert page.evaluate("Module.states.take()") == 1
    page.evaluate("""() => {
        FS.readFile = () => new Uint8Array([9,8,7]);
        const put = IDBObjectStore.prototype.put;
        IDBObjectStore.prototype.put = function(...args) {
            if (this.name === 'dates') throw Error('simulated metadata failure');
            return put.apply(this, args);
        };
        return Module.states.complete(0, 0, 1);
    }""")
    page.wait_for_function("document.querySelector('#result').textContent.startsWith('Could not store')")
    page.reload()
    start_runtime(page)
    assert row.locator("img").get_attribute("src").startswith("data:image/jpeg;base64,")
    load.click()
    page.wait_for_function("!!window.loaded")
    assert page.evaluate("window.loaded") == ["/openbios/slot0", 1, 2, 3]
    assert page.evaluate("Module.states.take()") == -1
    page.evaluate("Module.states.complete(1, 0, 1)")
    assert page.evaluate("window.released") == "/openbios/slot0"
    assert "Loaded" in page.locator("#result").inner_text()

    # Check the large-state path and verify the temporary file is gone
    # by the time compression starts. A missing replacement cannot clobber it.
    save.click()
    assert page.evaluate("Module.states.take()") == 1
    page.evaluate("""() => {
        window.released = null;
        FS.readFile = () => new Uint8Array(1048576).fill(37);
        const Original = CompressionStream;
        window.CompressionStream = class extends Original {
            constructor(format) {
                super(format);
                window.releasedBeforeCompression = window.released;
            }
        };
        return Module.states.complete(0, 0, 1);
    }""")
    page.wait_for_function("document.querySelector('#result').textContent.startsWith('Saved')")
    assert page.evaluate("window.releasedBeforeCompression") == "/openbios/slot0"
    assert page.evaluate("""() => new Promise((resolve, reject) => {
        const db = indexedDB.open('r4.states', 1);
        db.onerror = reject;
        db.onsuccess = () => {
            const read = db.result.transaction('data').objectStore('data').get('/openbios/slot0');
            read.onerror = reject;
            read.onsuccess = () => resolve(read.result.gzip?.size < 1048576);
            db.result.close();
        };
    })""")
    save.click()
    assert page.evaluate("Module.states.take()") == 1
    page.evaluate("() => { FS.readFile = () => new Uint8Array(); return Module.states.complete(0, 0, 1); }")
    assert "Could not store" in page.locator("#result").inner_text()
    page.evaluate("""() => {
        window.loaded = null;
        FS.writeFile = (path, bytes) => window.loaded = [bytes.length, bytes.every(v => v === 37)];
    }""")
    load.click()
    page.wait_for_function("!!window.loaded")
    assert page.evaluate("window.loaded") == [1048576, True]
    assert page.evaluate("Module.states.take()") == -1
    page.evaluate("Module.states.complete(1, 0, 1)")

    page.click("#keyTab")
    page.locator("#bindings .row").filter(has_text="Cross").locator("button").first.click()
    page.keyboard.press("F2")
    assert page.locator("#panel").is_visible()
    page.keyboard.press("j")
    page.keyboard.press("F2")
    assert not page.locator("#panel").is_visible()
    page.reload()
    page.evaluate("() => { Module.canvas.onkeydown = e => window.translated = e.code; }")
    page.keyboard.press("j")
    assert page.evaluate("window.translated") == "KeyX"
    page.goto("http://localhost/?frameskip=0")
    assert all(page.evaluate(slow) == 0 for _ in range(3))


if __name__ == "__main__":
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=which("chromium"))
        check_panel(browser.new_page(device_scale_factor=1.5))
        browser.close()
