  var FS = startCpuWorker(Module, pickDisc) || startPlayer(Module, pickDisc);
} else {
  self.addEventListener('message', ({data}) => {
    if (data.type === 'r4.start') runCpuWorker(self.Module ||= {}, data);
  }, {once:true});
}

function runCpuWorker(Module, {canvas, screen, output}) {
  // SDL's Emscripten video backend asks for #canvas, CSS dimensions and event
  // targets even with a fixed window. Browser input stays on the page.
  canvas.style = {removeProperty(){}, setProperty(){}};
  canvas.getBoundingClientRect = () => ({left:0, top:0, width:canvas.width, height:canvas.height});
  canvas.id = 'canvas';
  navigator.getGamepads = () => [];  // Inputs arrive as active-low pad samples.
  Object.assign(self, {window:self, screen,
    document:Object.assign(new EventTarget(), {
      getElementById: id => id === 'canvas' ? canvas : null,
      querySelector: selector => selector === '#canvas' ? canvas : null,
      createElement: () => new OffscreenCanvas(1, 1)
    })
  });
  let audioNode;
  self.AudioContext = class {
    sampleRate = 44100;
    state = 'running';
    createScriptProcessor(frames, inputs, channels) {
      audioNode = {
        frames, channels,
        connect() { postMessage({type:'r4.audio', frames, channels}); },
        disconnect() { postMessage({type:'r4.closeAudio'}); audioNode = null; }
      };
      return audioNode;
    }
    close() {}
  };
  let disc, visible, command = 0, cache, pack = new Map();
  // Match the page's FIFO of recently exported pages. Repeated texture
  // invalidations should not retransmit a known 128 KiB preview.
  const sentPages = new Set();
  const paths = [];
  const channel = new MessageChannel();
  const queue = [];
  channel.port1.onmessage = () => queue.shift()();
  Object.assign(Module, {
    canvas,
    workerOutput:output,
    onAbort: () => postMessage({type:'r4.abort'}),
    nextTask: () => new Promise(resolve => { queue.push(resolve); channel.port2.postMessage(0); }),
    whenVisible: () => !document.hidden ? Promise.resolve() : new Promise(resolve => { visible = resolve; }),
    readPads: () => Module.pad ?? 65535,
    videoScale: () => Module.requestedScale,
    activeVideo: (...args) => postMessage({type:'r4.video', args}),
    reportFrame(...args) {
      const {sourceSize, movieStall, frameP95, audioRate, stretchActive, frameIntervals} = Module;
      const {pressure, targetMs} = Module.webAudio || {};
      postMessage({type:'r4.report', args, pressure, targetMs, stats:{surfaceStats:Module.presenter.status(),runtimeProfile:Module.runtimeProfile,
        reusedFrames:Module.reusedFrames, sourceSize, movieStall, frameP95,
                   audioRate, stretchActive, frameIntervals, discCache:cache}});
      return Module.reduce || 0;
    },
    texturePage(hash, source, target) {
      if (!sentPages.has(hash)) {
        if (sentPages.size === 32) sentPages.delete(sentPages.values().next().value);
        sentPages.add(hash);
        const copy = source.slice();
        postMessage({type:'r4.page', hash, source:copy}, [copy.buffer]);
      }
      const art = pack.get(hash.toString(16).padStart(8, '0'));
      if (!art) return 0;
      for (let i = 0; i < target.length; ++i) {
        const c = source[((i >> 10) << 8) | ((i >> 1) & 255)];
        const color = (art[i] & 32767) | (c & 32768);
        target[i] = c && art[i] ? (color || 0x421) : c;
      }
      return 1;
    },
    states: {
      register(i, path) { paths[i] = path; postMessage({type:'r4.slot', i, path}); },
      ready(hle) { postMessage({type:'r4.ready', hle}); },
      take() { const next = command; command = 0; return next; },
      thumbnail(src, base, w, h) {
        if (!w || !h || base + w * h > src.length) return;
        const pixels = new Uint32Array(128 * 96);
        for (let y = 0; y < 96; ++y) {
          const row = base + Math.floor(y * h / 96) * w;
          for (let x = 0; x < 128; ++x) pixels[y * 128 + x] = src[row + Math.floor(x * w / 128)];
        }
        postMessage({type:'r4.thumbnail', pixels}, [pixels.buffer]);
      },
      complete(load, i, ok) {
        let bytes;
        try { if (ok && !load) bytes = fs.readFile(paths[i]); } catch { ok = false; }
        try { fs.unlink(paths[i]); } catch {}
        postMessage({type:'r4.complete', i, load, ok, bytes}, bytes ? [bytes.buffer] : []);
      }
    }
  });
  self.onmessage = ({data}) => {
    switch (data.type) {
      case 'r4.output':
        if (output) Module.presenter.configure({...data.options,
          backend:data.options.backend === 'webgl2' ? 'webgl2' : 'off'});
        break;
      case 'r4.redraw': Module.presenter.captureCanvas(); break;
      case 'r4.disc':
        cache = installDisc(fs, data.files, data.names);
        disc(data.path);
        break;
      case 'r4.controls':
        Object.assign(Module, data.settings);
        document.hidden = data.settings.hidden;
        if (!document.hidden && visible) { visible(); visible = null; }
        break;
      case 'r4.pack': pack = data.pack; Module.reloadPack = true; break;
      case 'r4.state':
        if (data.command < 0) {
          const i = -data.command - 1;
          try { fs.writeFile(paths[i], data.bytes, {canOwn:true}); }
          catch { Module.states.complete(true, i, false); return; }
        }
        command = data.command;
        break;
      case 'r4.pull':
        if (audioNode) {
          const {pcm} = data, {channels, frames} = audioNode;
          const outputBuffer = {numberOfChannels:channels,
            getChannelData:i => pcm.subarray(i * frames, (i + 1) * frames)};
          audioNode.onaudioprocess({outputBuffer});
          postMessage({type:'r4.pcm', pcm}, [pcm.buffer]);
        }
        break;
    }
  };
  const fs = startPlayer(Module, retry => new Promise(resolve => {
    if (retry) {
      for (const name of fs.readdir('/disc'))
        if (name !== '.' && name !== '..') fs.unlink('/disc/' + name);
      cache = null;
    }
    disc = resolve;
    postMessage({type:'r4.pick', retry});
  }));
}

// The generated Emscripten code follows. Its 'var Module' picks up this
// parameter, and its async disc import resolves against the selected picker.
function startPlayer(Module, pickDisc) {
