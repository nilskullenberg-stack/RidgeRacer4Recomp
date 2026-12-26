"""Exercise both presenters with generated BGRA scanouts, no game or build needed."""
from pathlib import Path
from shutil import which

from playwright.sync_api import sync_playwright


def check(page, name):
    page.evaluate("""name => {
      const api = Module.presenter;
      window.configure = (scale, extra) => api.configure({backend:name, scale, ...extra});
      window.statusOf = () => api.status();
      window.draw = (pin=false) => api.present(heap, 16, 8, 6, 40, 1, pin);
      window.heap = new Uint8Array(16 + 40*5 + 32);
      window.argb = new Uint32Array(heap.buffer, 16);
      for (let y = 0; y < 6; ++y) {
        argb.fill(y < 3 ? 0xffff0000 : 0xff0000ff, y*10, y*10+8);
      }
      window.pixel = (x,y) => {
        const canvas = api.captureCanvas();
        draw();
        const ctx = document.createElement('canvas').getContext('2d');
        ctx.drawImage(canvas, x,y,1,1, 0,0,1,1);
        return [...ctx.getImageData(0,0,1,1).data];
      };
      window.before = statusOf();
      configure(1.5);
    }""", name)
    page.wait_for_function("draw()", timeout=10000)
    assert page.evaluate("""name => {
      const s = statusOf();
      return s.backend === name && s.width === 480 && s.height === 360 &&
             s.bytes - before.bytes === 192 && draw() &&
             statusOf().skipped === s.skipped+1;
    }""", name), page.evaluate("statusOf()")
    assert page.evaluate("pixel(0,0)") == [255, 0, 0, 255]
    assert page.evaluate("pixel(479,359)") == [0, 0, 255, 255]
    # Offset upload, per-row padding, and a grown Wasm memory buffer.
    assert page.evaluate("""() => {
      const s = statusOf();
      heap = heap.slice();
      argb = new Uint32Array(heap.buffer, 16);
      argb[57] = 0xff00ff00;
      return draw() && statusOf().bytes === s.bytes + 4;
    }""")
    assert page.evaluate("pixel(479,359)") == [0, 255, 0, 255]
    assert page.evaluate("""() => {
      const s = statusOf();
      configure(2.5, {aa:true, dither:true, sharp:0.75});
      return draw() && statusOf().bytes === s.bytes &&
             statusOf().frames === s.frames+1 && statusOf().width === 800;
    }""")
    # requestFrame on a static image must trigger a draw despite a clean cache.
    assert page.evaluate("""async () => {
      const canvas = Module.presenter.captureCanvas();
      const stream = canvas.captureStream(0);
      const video = document.createElement('video');
      video.srcObject = stream;
      video.muted = true;
      try {
        return await new Promise(resolve => {
          const timer = setTimeout(() => resolve(false), 5000);
          video.onloadeddata = () => {
            clearTimeout(timer);
            resolve(video.videoWidth === 800 && video.videoHeight === 600);
          };
          video.play();
          stream.getVideoTracks()[0].requestFrame();
          requestAnimationFrame(() => draw());
        });
      } finally {
        stream.getTracks()[0].stop();
        video.srcObject = null;
      }
    }""")
    assert page.evaluate("""() => {
      const api = Module.presenter;
      const overlay = api.captureCanvas();
      const hidden = api.fallback() === false && overlay.hidden &&
                     api.captureCanvas() === Module.canvas;
      return hidden && draw(true) && !overlay.hidden &&
             draw() && overlay.style.pointerEvents === 'none' &&
             overlay.style.filter === Module.canvas.style.filter;
    }""")
    if name == 'webgl2':
        page.evaluate("""() => {
          const canvas = Module.presenter.captureCanvas();
          window.ext = canvas.getContext('webgl2').getExtension('WEBGL_lose_context');
          ext.loseContext();
        }""")
        page.wait_for_function("statusOf().backend === 'sdl' && !draw()", timeout=5000)
        page.evaluate("ext.restoreContext()")
        page.wait_for_function("draw() && statusOf().backend === 'webgl2'", timeout=5000)
        assert page.evaluate("pixel(0,0)") == [255, 0, 0, 255]
    assert page.evaluate("""() => {
      Module.presenter.configure({backend:'off'});
      return !draw() && statusOf().backend === 'sdl';
    }""")
    print(name, "passed")


with sync_playwright() as playwright:
    browser = playwright.chromium.launch(executable_path=which("chromium"), args=[
        "--enable-unsafe-webgpu", "--enable-unsafe-swiftshader", "--use-angle=swiftshader",
        "--enable-features=Vulkan", "--use-vulkan=swiftshader"
    ])
    page = browser.new_page()
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    page.on('console', lambda message: print(message.text) if message.type in ('warning', 'error') else None)
    page.route("https://player.test/", lambda route: route.fulfill(content_type="text/html", body="""
      <canvas style="filter:brightness(105%)"></canvas>
      <script>var Module = {canvas:document.querySelector('canvas')};</script>"""))
    page.goto("https://player.test/")
    page.add_script_tag(path=Path(__file__).with_name('presenter.js'))
    assert page.locator('canvas').count() == 1
    check(page, 'webgl2')
    if page.evaluate("async () => !!(await navigator.gpu?.requestAdapter())"):
        check(page, 'webgpu')
    else:
        print("WebGPU adapter unavailable, skipped")
    assert not errors, errors
    browser.close()
