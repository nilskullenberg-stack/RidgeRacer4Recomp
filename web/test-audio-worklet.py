"""Exercise audio.js in Chromium without a game, build or disc image."""
import os
from pathlib import Path
from playwright.sync_api import sync_playwright

audio = Path(__file__).with_name("audio.js").read_text()
exercise = """
async function exercise() {
  const sink = Module.webAudio;
  const rate = await sink.open();
  if (!rate) return 'SDL';
  const block = new Int16Array(4096).fill(1024);
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  for (let i = 0; i < 50 && !sink.request(); ++i) await wait(10);
  if (!sink.request()) throw Error("No request for initial blocks");
  // Simulate a delayed callback, then 26 seconds of steady production.
  let time = 5000;
  performance.now = () => time;
  sink.request();
  time += 100;
  sink.request();
  if (sink.targetMs !== 120) throw Error("Target did not grow");
  for (let i = 0; i < 1600; ++i) {time += 16.7; sink.request();}
  if (sink.targetMs !== 28) throw Error("Target did not decay");
  delete performance.now;
  sink.push(block);
  const initial = sink.queueMs();
  for (let i = 0; i < 80 && sink.targetMs < 64; ++i) await wait(10);
  const after = sink.queueMs(), missing = sink.takeMissing();
  const refill = sink.request();
  sink.push(block);
  for (let i = 0; i < 80 && sink.queueMs() > 0; ++i) await wait(10);
  return [Module.audioBackend, initial > 0, after === 0, missing > 0,
          refill > 0, sink.queueMs() === 0, sink.takeDropped() === 0];
}
"""
with sync_playwright() as pw:
    browser = pw.chromium.launch(executable_path=os.getenv("CHROMIUM", "/usr/bin/chromium"),
                                 args=["--autoplay-policy=no-user-gesture-required"])
    for mode in ("worklet", "worker", "sdl", "blocked"):
        page = browser.new_page()
        page.route("http://localhost/**", lambda route: route.fulfill(body="<body></body>", content_type="text/html"))
        page.goto("http://localhost/?audio=" + mode)
        if mode == "blocked":
            page.evaluate("() => {window.AudioContext = class { constructor() { throw Error('blocked'); } }}")
        page.add_script_tag(content=audio + exercise)
        if mode == "worker":
            result = page.evaluate("""(code) => new Promise((resolve, reject) => {
                const worker = new Worker(URL.createObjectURL(new Blob([code], {type:'text/javascript'})));
                Module.webAudio.attachWorker(worker);
                worker.onmessage = ({data}) => {if (data.result) resolve(data.result)};
                worker.onerror = e => reject(e.message);
                setTimeout(() => reject(Error('No worker response')), 5000);
            })""", audio + exercise + """
              self.document = {hidden:false};
              exercise().then(result => postMessage({result})).catch(e => postMessage({result:String(e)}));
            """)
        else:
            result = page.evaluate("exercise()")
        print(mode, result)
        assert result == ("SDL" if mode in ("sdl", "blocked") else ["worklet"] + [True] * 6)
        page.close()
    browser.close()
