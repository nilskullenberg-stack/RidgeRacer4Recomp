// index.js is both the page entry point and the classic dedicated worker.
// Its external JS fragments keep the generated Emscripten runtime intact.
// The worker owns Wasm, FS and SDL. Only the page touches the picker, pads,
// IndexedDB, the settings UI and browser audio devices.

// Use a single LRU across tracks. Seek misses fetch 16 raw sectors, sequential
// misses 64. Limit the cache by actual bytes including the read-ahead window.
function installDisc(FS, files, names) {
  const reader = new FileReaderSync();
  const cache = new Map();
  const pageSize = 16 * 2352;
  const limit = 4 * 1024 * 1024;
  const stats = {bytes:0, reads:0, hits:0, cached:0};
  FS.mkdirTree('/disc');
  // Give each track a disjoint range of integer keys. A sector read can
  // touch the same page many times without allocating strings or moving
  // the most recent entry to the back of the Map again.
  let nextKey = 0, newest = -1, hot;
  for (const file of files) {
    const base = nextKey;
    nextKey += Math.ceil(file.size / pageSize);
    const name = names.get(file.name.toLowerCase()) || file.name;
    const node = FS.create('/disc/' + name, 0o444);
    node.usedBytes = file.size;
    let previous = -1;
    function read(stream, target, offset, length, position) {
      let copied = 0;
      while (copied < length && position < file.size) {
        const page = Math.floor(position / pageSize);
        const start = page * pageSize;
        const key = base + page;
        let data = newest === key ? hot : cache.get(key);
        if (data) {
          if (newest !== key) cache.delete(key);
          ++stats.hits;
        } else {
          const sequential = previous >= 0 && previous + 1 === page;
          let count = 1;
          while (sequential && count < 4 && !cache.has(key + count)) ++count;
          const end = Math.min(file.size, start + count * pageSize);
          let batch;
          try {
            batch = new Uint8Array(reader.readAsArrayBuffer(file.slice(start, end)));
            if (batch.length !== end - start) throw Error('Short disc read');
          } catch {
            // Emscripten's WASI errno for EIO. Do not turn a removed or
            // externally modified disc into a successful zero-filled read.
            throw new FS.ErrnoError(29);
          }
          stats.bytes += batch.length;
          ++stats.reads;
          stats.cached += batch.length;
          while (stats.cached > limit) {
            const first = cache.keys().next().value;
            stats.cached -= cache.get(first).length;
            cache.delete(first);
          }
          // Each page has its own backing store so eviction actually frees
          // the bytes, even if one hot page of a batch stays in the LRU.
          data = batch.length <= pageSize ? batch : batch.slice(0, pageSize);
          for (let i = 1; i * pageSize < batch.length; ++i)
            cache.set(key + i, batch.slice(i * pageSize, (i + 1) * pageSize));
        }
        if (newest !== key) {
          cache.set(key, data);
          newest = key;
          hot = data;
        }
        const from = position - start;
        const n = Math.min(length - copied, data.length - from);
        // Reuse views for aligned raw sectors. They stay attached only to
        // this LRU page and expire with it. Other read shapes stay exact.
        if (n === 2352 && from % 2352 === 0) {
          const sectors = data.sectors ??= [];
          target.set(sectors[from / 2352] ??= data.subarray(from, from+n), offset + copied);
        } else if (!from && n === data.length) target.set(data, offset + copied);
        else target.set(data.subarray(from, from+n), offset + copied);
        position += n;
        copied += n;
        previous = page;
      }
      return copied;
    }
    // Keep stat/seek metadata in MEMFS, with a private read-only stream.
    node.stream_ops = {llseek: node.stream_ops.llseek, read};
  }
  return stats;
}

// SDL's ScriptProcessor fallback runs only if the worklet cannot start.
// Pull one block ahead, returning the previous block's buffer for reuse.
function connectSdlAudio(worker, frames, channels) {
  const context = new AudioContext({sampleRate: 44100});
  const node = context.createScriptProcessor(frames, 0, channels);
  let pending = false, ready;
  function receive({data}) {
    if (data.type === 'r4.pcm') ready = data.pcm;
    if (data.type === 'r4.closeAudio') {
      node.disconnect();
      context.close();
      worker.removeEventListener('message', receive);
      document.removeEventListener('pointerdown', resume);
      document.removeEventListener('keydown', resume);
    }
  }
  function resume() { context.resume().catch(() => {}); }
  worker.addEventListener('message', receive);
  document.addEventListener('pointerdown', resume);
  document.addEventListener('keydown', resume);
  node.onaudioprocess = ({outputBuffer}) => {
    if (pending && !ready) return;
    if (ready) {
      for (let i = 0; i < channels; ++i)
        outputBuffer.copyToChannel(ready.subarray(i * frames, (i + 1) * frames), i);
    }
    const pcm = ready || new Float32Array(frames * channels);
    ready = null;
    pending = true;
    worker.postMessage({type:'r4.pull', pcm}, [pcm.buffer]);
  };
  node.connect(context.destination);
  resume();
}

function startCpuWorker(Module, pickDisc) {
  const src = document.currentScript?.src;
  if (new URLSearchParams(location.search).get('worker') !== '1' ||
      !src || src.startsWith('blob:') || !Module.canvas.transferControlToOffscreen ||
      typeof Worker === 'undefined') return;
  let worker, canvas;
  try {
    const url = new URL(src);
    // Preserve runtime query flags (e.g. idle-loop diagnostics).
    const idle = new URLSearchParams(location.search).get('idle');
    if (idle === '0' || idle === '1') url.searchParams.set('idle', idle);
    worker = new Worker(url, {name:'PSX CPU'});
    canvas = Module.canvas.transferControlToOffscreen();
  } catch {
    worker?.terminate();
    return;
  }
  // Transfer the second surface just once. The worker owns scanout
  // and GPU uploads, so no full-frame messages cross the thread boundary.
  let overlay, output, showing = false;
  try {
    overlay = document.createElement('canvas');
    overlay.hidden = true;
    overlay.setAttribute('aria-hidden', 'true');
    overlay.style.pointerEvents = 'none';
    output = overlay.transferControlToOffscreen();
    Module.canvas.after(overlay);
  } catch { overlay = output = null; }
  Module.sendOutput = options => {
    if (!output) return;
    overlay.style.filter = Module.canvas.style.filter;
    worker.postMessage({type:'r4.output', options});
  };
  Module.presenter = {
    status: () => showing && Module.surfaceStats ? Module.surfaceStats :
      {backend:'sdl',width:Module.canvas.width,height:Module.canvas.height},
    captureCanvas() {
      if (!showing) return Module.canvas;
      worker.postMessage({type:'r4.redraw'});
      return overlay;
    }
  };
  Module.cpuWorker = true;
  Module.webAudio?.attachWorker?.(worker);
  const snapshots = new Map(), paths = [];
  let stopped = false, reduce = 0, files, names;
  Module.streamDisc = (selection, aliases) => { files = selection; names = aliases; };
  Module.sendPack = pack => worker.postMessage({type:'r4.pack', pack});
  const settings = ['profileWork','twoWay','audioReserve','masterVolume', 'requestedScale', 'videoFlags', 'movieAssist',
                    'adaptiveAudio', 'preservePitch', 'compareNative'];
  const previous = {};
  function sync() {
    if (stopped) return;
    let dirty = false;
    for (const key of settings) {
      if (previous[key] === Module[key]) continue;
      previous[key] = Module[key];
      dirty = true;
    }
    const pad = Module.readPads?.() ?? 65535;
    if (dirty || previous.pad !== pad || previous.secondPad !== Module.secondPad ||
        previous.reduce !== reduce || previous.hidden !== document.hidden) {
      Object.assign(previous, {pad, secondPad:Module.secondPad, reduce, hidden:document.hidden});
      worker.postMessage({type:'r4.controls', settings:previous});
    }
    const command = Module.states.take();
    if (command) {
      const bytes = command < 0 ? snapshots.get(paths[-command - 1]) : null;
      worker.postMessage({type:'r4.state', command, bytes}, bytes ? [bytes.buffer] : []);
    }
  }
  let polling = false;
  function poll() {
    if (stopped) return;
    sync();
    requestAnimationFrame(poll);
  }
  function failed() {
    if (stopped) return;
    stopped = true;
    worker.terminate();
    Module.onAbort();
    document.getElementById('pickArea').textContent =
      'Worker stopped. Remove ?worker=1 and reload to use the standard player.';
  }
  worker.onerror = failed;
  worker.onmessage = async ({data}) => {
    switch (data.type) {
      case 'r4.abort': failed(); break;
      case 'r4.pick': {
        const path = await pickDisc(data.retry);
        if (stopped) return;
        sync();
        if (!polling) {
          polling = true;
          requestAnimationFrame(poll);
        }
        worker.postMessage({type:'r4.disc', path, files, names});
        files = names = null;
        break;
      }
      case 'r4.surface':
        showing = data.visible;
        if (overlay) overlay.hidden = !showing;
        break;
      case 'r4.video': Module.activeVideo(...data.args); break;
      case 'r4.report':
        Object.assign(Module, data.stats);
        if (Module.webAudio) {
          Module.webAudio.pressure = data.pressure;
          Module.webAudio.targetMs = data.targetMs;
        }
        reduce = Module.reportFrame(...data.args);
        sync();
        break;
      case 'r4.slot':
        paths[data.i] = data.path;
        Module.states.register(data.i, data.path);
        break;
      case 'r4.ready': Module.states.ready(data.hle); break;
      case 'r4.complete':
        if (data.bytes) snapshots.set(paths[data.i], data.bytes);
        Module.states.complete(data.load, data.i, data.ok);
        break;
      case 'r4.thumbnail': Module.states.thumbnail(data.pixels, 0, 128, 96); break;
      case 'r4.page': Module.texturePage(data.hash, data.source, new Uint16Array(0)); break;
      case 'r4.audio': connectSdlAudio(worker, data.frames, data.channels); break;
    }
  };
  worker.postMessage({type:'r4.start', canvas, output,
                      screen:{width:screen.width, height:screen.height}}, output ? [canvas, output] : [canvas]);
  if (Module.outputOptions) Module.sendOutput(Module.outputOptions);
  document.addEventListener('visibilitychange', sync);
  sync();
  // The picker owns IndexedDB. Transfer only the requested snapshot.
  return {
    readFile: path => snapshots.get(path),
    writeFile: (path, bytes) => snapshots.set(path, bytes),
    unlink: path => snapshots.delete(path)
  };
}

// The following external fragment is disc-picker.js, only used on the page.
if (typeof importScripts !== 'function') {
