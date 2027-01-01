// The external loader executes before Wasm and the data package finish.
// Let the user select and validate files immediately, then wait for the
// runtime's first pickDisc call before allocating any MEMFS storage.
let startDisc, earlyDisc;
if (document.currentScript?.src) {
  const ready = new Promise(resolve => { startDisc = resolve; });
  earlyDisc = showDiscPicker(false, ready);
}

function clearDisc() {
  for (const name of FS.readdir('/disc')) {
    if (name !== '.' && name !== '..') FS.unlink('/disc/' + name);
  }
}

// Give MEMFS one exact-size backing store. Bound temporary browser reads
// without repeatedly growing (and copying) a disc-sized MEMFS file.
async function readTrack(file, status) {
  const chunkSize = 8 * 1024 * 1024;
  if (file.size <= chunkSize) return new Uint8Array(await file.arrayBuffer());
  const bytes = new Uint8Array(file.size);
  const progress = status.parentNode.querySelector('progress');
  const start = performance.now();
  progress.hidden = false;
  progress.max = file.size;
  for (let offset = 0; offset < bytes.length; offset += chunkSize) {
    const elapsed = (performance.now()-start)/1000;
    const eta = elapsed > .4 && offset > 0 ? ' · About ' + Math.ceil(elapsed*(file.size-offset)/offset) + ' s left' : '';
    status.textContent = 'Loading ' + file.name + ' · ' + Math.floor(offset * 100 / file.size) + '%' + eta;
    const part = file.slice(offset, offset + chunkSize);
    bytes.set(new Uint8Array(await part.arrayBuffer()), offset);
    progress.value = offset + part.size;
  }
  progress.hidden = true;
  return bytes;
}

function pickDisc(retry) {
  // Runtime validation rejected the previous disc. Drop it before waiting
  // for another selection, even if the user leaves the picker open.
  if (retry && !Module.streamDisc) clearDisc();
  if (!earlyDisc) return showDiscPicker(retry);
  const selection = earlyDisc;
  earlyDisc = null;
  startDisc();
  return selection;
}

function showDiscPicker(retry, ready) {
  return new Promise(resolve => {
    const launch = document.getElementById('launch');
    const area = document.getElementById('pickArea');
    const garage = launch.querySelector('.garage');
    launch.hidden = false;
    area.className = 'picker';
    area.innerHTML = `
      <p>Select both US disc files or drag them here.</p>
      <label class="choose">
        <svg aria-hidden="true" viewBox="0 0 24 24"><circle cx="12" cy="12" r="10"/><circle cx="12" cy="12" r="2.5"/><path d="M5.5 12A6.5 6.5 0 0 1 12 5.5M18.5 12a6.5 6.5 0 0 1-6.5 6.5"/></svg>
        Choose disc files
        <input type="file" accept=".bin,.cue" multiple>
      </label>
      <small>One <b>.CUE</b> file and all matching <b>.BIN</b> tracks</small>
      <progress aria-label="Disc loading progress" hidden></progress><div role="status"></div>`;
    const input = area.querySelector('input');
    const status = area.querySelector('[role=status]');
    if (retry) status.textContent = 'Unable to open that disc. Check the files and try again.';
    garage.ondragover = event => {
      event.preventDefault();
      if (!input.disabled) garage.classList.add('drag');
    };
    garage.ondragleave = event => {
      if (!garage.contains(event.relatedTarget)) garage.classList.remove('drag');
    };
    garage.ondrop = event => {
      event.preventDefault();
      garage.classList.remove('drag');
      readDisc(Array.from(event.dataTransfer.files));
    };
    input.onchange = () => readDisc(Array.from(input.files));
    async function readDisc(files) {
      if (input.disabled || !files.length) return;
      const cues = files.filter(f => /\.cue$/i.test(f.name));
      const bins = files.filter(f => /\.bin$/i.test(f.name));
      input.value = '';
      if (cues.length !== 1 || !bins.length || bins.length + 1 !== files.length ||
          files.some(f => /[\\/]/.test(f.name) || !f.size) ||
          new Set(files.map(f => f.name.toLowerCase())).size !== files.length) {
        status.textContent = 'Choose one nonempty CUE and its BIN files with unique names.';
        return;
      }
      input.disabled = true;
      let writing = false;
      try {
        if (cues[0].size > 1024 * 1024) throw new Error('The CUE is too large. Select the small text file.');
        const cue = await cues[0].text();
        const tracks = Array.from(cue.matchAll(/^\s*FILE\s+(?:"([^"]+)"|(\S+))/gim),
                                  m => m[1] || m[2]);
        if (!tracks.length || tracks.some(name =>
            !bins.some(f => f.name.toLowerCase() === name.toLowerCase()))) {
          const missing = tracks.find(name => !bins.some(f => f.name.toLowerCase() === name.toLowerCase()));
          throw new Error('Select every BIN named in the CUE.' +
            (missing ? ' Missing ' + missing.slice(0,160) : ' This CUE has no track names.'));
        }
        // MEMFS is case-sensitive even when the source computer is not.
        // Use the spelling in the CUE, and reject path components.
        const names = new Map();
        for (const name of tracks) {
          const key = name.toLowerCase();
          if (/[\/]/.test(name) || (names.has(key) && names.get(key) !== name))
            throw new Error('Use consistent BIN names without directories in the CUE.');
          names.set(key, name);
        }
        if (names.size !== bins.length) throw new Error('Choose only the tracks listed in this CUE.');
        // Check the standard US layout before allocating a disc-sized buffer.
        if (bins.length === 1 && /^\s*TRACK\s+0?1\s+MODE2\/2352\s*$/im.test(cue) &&
            /^\s*INDEX\s+01\s+00:00:00\s*$/im.test(cue)) {
          const track = bins[0];
          if (track.size !== 621421920)
            throw new Error('Expected a 621,421,920-byte US BIN. This file has ' +
              track.size.toLocaleString('en-US') + ' bytes. Check that the copy finished.');
          const offset = 16 * 2352 + 25;
          if (await track.slice(offset, offset + 5).text() !== 'CD001')
            throw new Error('Cannot read the disc header. Check your US BIN and CUE.');
        }
        if (ready) {
          status.textContent = 'Preparing the player…';
          await ready;
        }
        if (Module.streamDisc) Module.streamDisc(files, names);
        else {
          FS.mkdirTree('/disc');
          clearDisc();
          writing = true;
          for (const file of files) {
            status.textContent = 'Loading ' + file.name;
            const bytes = await readTrack(file, status);
            FS.writeFile('/disc/' + (names.get(file.name.toLowerCase()) || file.name), bytes, {canOwn: true});
          }
        }
        garage.ondragover = garage.ondragleave = garage.ondrop = null;
        area.className = '';
        area.replaceChildren();
        launch.hidden = true;
        if (!document.getElementById('panel').open) Module.canvas.focus();
        resolve('/disc/' + cues[0].name);
      } catch (error) {
        area.querySelector('progress').hidden = true;
        if (writing) clearDisc();
        status.textContent = error.message || 'Unable to read the files. Please try again.';
        input.disabled = false;
      }
    }
  });
}

(() => {
  const byId = id => document.getElementById(id);
  const canvas = byId('canvas');
  const panel = byId('panel');
  const notice = byId('notice');
  const hint = notice.textContent;
  const storage = 'r4.bindings.v1';
  // Label, SDL keyboard target (psx_keybinds.c), legacy keyCode, physical keys.
  const actions = [
    ['Up', 'ArrowUp', 38, 'ArrowUp', 'KeyW'],
    ['Down', 'ArrowDown', 40, 'ArrowDown', 'KeyS'],
    ['Left', 'ArrowLeft', 37, 'ArrowLeft', 'KeyA'],
    ['Right', 'ArrowRight', 39, 'ArrowRight', 'KeyD'],
    ['Cross · Accelerate', 'KeyX', 88, 'KeyZ', 'Space'],
    ['Square · Brake', 'KeyZ', 90, 'KeyX', 'ShiftLeft'],
    ['L1 · Shift down', 'KeyQ', 81, 'KeyQ'],
    ['R1 · Shift up', 'KeyW', 87, 'KeyE'],
    ['Start', 'Enter', 13, 'Enter'],
    ['Select', 'ShiftRight', 16, 'Backspace'],
    ['Circle', 'KeyS', 83, 'KeyC'],
    ['Triangle', 'KeyA', 65, 'KeyV'],
    ['L2', 'KeyE', 69, 'KeyF'],
    ['R2', 'KeyR', 82, 'KeyR'],
    ['L3', 'KeyT', 84, 'KeyT'],
    ['R3', 'KeyY', 89, 'KeyY']
  ];
  const slots = actions.flatMap(action => action.slice(3).map(() => action));
  const defaults = actions.flatMap(action => action.slice(3));
  const allowed = code => typeof code === 'string' && /^[A-Za-z0-9]+$/.test(code)
    && !/^(Escape|F2$|F11|Tab|Meta|Alt|Control|Unidentified)/.test(code);
  let keys = defaults.slice();
  try {
    const saved = JSON.parse(localStorage.getItem(storage));
    if (Array.isArray(saved) && saved.length === slots.length &&
        saved.every(allowed) && new Set(saved).size === slots.length) keys = saved;
  } catch { /* Storage may be disabled. */ }

  let pending = -1;
  const buttons = [];
  function render() {
    buttons.forEach((button, i) => {
      button.textContent = pending === i ? 'Press key…' : keys[i].replace(/^(Key|Digit)/, '');
      button.classList.toggle('waiting', pending === i);
      button.setAttribute('aria-label', slots[i][0] + ' · ' + button.textContent);
    });
    notice.textContent = pending < 0 ? hint : 'Press a key to bind. Assigned keys swap places.';
  }
  function save() {
    pending = -1;
    render();
    try { localStorage.setItem(storage, JSON.stringify(keys)); }
    catch { notice.textContent = 'Storage unavailable. Changes apply to this tab only.'; }
  }
  for (const action of actions) {
    const row = document.createElement('div');
    row.className = 'row';
    const label = document.createElement('span');
    label.textContent = action[0];
    row.append(label);
    for (const key of action.slice(3)) {
      const button = document.createElement('button');
      const index = buttons.length;
      button.onclick = () => { pending = index; render(); };
      buttons.push(button);
      row.append(button);
    }
    byId('bindings').append(row);
  }
  byId('reset').onclick = () => { keys = defaults.slice(); save(); };
  byId('done').onclick = () => panel.close();
  // Keep the v1 key so personal display, audio and overlay choices migrate.
  Module.web36 = true;
  const streaming = new URLSearchParams(location.search).get('worker') === '1' &&
    !!Module.canvas.transferControlToOffscreen && typeof Worker !== 'undefined' &&
    !!document.currentScript?.src && !document.currentScript.src.startsWith('blob:');
  const videoKey = streaming ? 'r4.graphics.stream.v1' : 'r4.graphics.v1';
  const scale = byId('scale');
  const edge = byId('edge');
  const filters = ['linear', 'textures', 'blend', 'allFrames'].map(byId);
  const levels = ['brightness', 'contrast', 'saturation'].map(byId);
  const color = byId('color');
  const showMeter = byId('showMeter');
  const volume = byId('masterVolume');
  if (volume) {
    byId('volumeBox').hidden = false;
    volume.oninput = () => updateVideo();
  }
  const adaptiveAudio = byId('adaptiveAudio');
  const pitch = byId('preservePitch');
  if (pitch) {
    byId('pitchBox').hidden = false;
    pitch.onchange = () => updateVideo();
  }
  const movieAssist = byId('movieAssist');
  const scanlines = byId('scanlines');
  // Scale, SDL filter flags, browser-only smoothing. Picture and audio are
  // independent, so switching a rendering preset preserves calibration.
  const backend = byId('upscale'), outputScale = byId('outputScale'), sharp = byId('sharpen');
  const aa = byId('gpuAA'), dither = byId('gpuDither');
  let profile = '';
  if (byId('memoryMode') && streaming) {
    // Use a second OffscreenCanvas for WebGL, leaving SDL's context intact.
    if (backend) backend.querySelector('[value="webgpu"]').disabled = true;
    byId('memoryMode').textContent = 'Standard mode ↗';
    byId('memoryMode').href = './';
    byId('gpuStatus').textContent = 'Streaming supports WebGL 2 with automatic standard fallback.';
  }
  const presets = {
    automatic: [3, 0, true], battery: [1, 1, false], retina: [2, 0, true], retinaPlus: [3, 0, true],
    performance: [1, 1, false], classic: [1, 0, false], crisp: [1, 0, true],
    hd: [2, 0, true], quality: [2, 3, false], ultra: [3, 0, true],
    cinema: [3, 3, false], maximum: [4, 0, true]
  };
  // Keep pack data local to this tab. Never retain views into a growing Wasm heap.
  // Ship the controls in index.js so existing Web 2.0 launchers also get them.
  filters[1].closest('label').insertAdjacentHTML('afterend', `
<section id="detailPanel">
<h3>HD texture pack</h3>
<label>Texture LOD<select id="textureLod">
<option value="0">Original</option><option value="1">2× · Nearby</option>
<option value="2">2× · Extended</option><option value="3">2× · All distances</option>
</select></label>
<p id="detailNote"></p>
<details><summary>Custom PNG replacements</summary>
<p>Play with HD textures on to collect pages. Save a template, edit it at 512×512 and keep its filename. Choose up to 64 PNGs together for this tab.</p>
<label>Recent page<select id="texturePage"></select></label>
<div class="files"><button id="savePage" disabled>Save template</button>
<label class="import">Load pack<input id="packFiles" style="width:100%;height:100%" type="file" accept="image/png" multiple></label>
<button id="clearPack">Clear pack</button></div>
<p role="status" id="packStatus"></p>
</details></section>
  `);
  const lod = byId('textureLod');
  const sources = new Map();
  let replacements = new Map();
  const pageList = byId('texturePage');
  const packStatus = byId('packStatus');
  Module['texturePage'] = (hash, source, target) => {
    const key = hash.toString(16).padStart(8, '0');
    if (!sources.has(key)) {
      if (sources.size === 32) {
        sources.delete(sources.keys().next().value);
        pageList.remove(0);
      }
      // Worker previews already own their transferred buffers.
      sources.set(key, streaming && !target.length ? source : source.slice());
      pageList.add(new Option(key, key));
      byId('savePage').disabled = false;
    }
    const art = replacements.get(key);
    if (!art) return 0;
    for (let i = 0; i < target.length; ++i) {
      const c = source[((i >> 10) << 8) | ((i >> 1) & 255)];
      // Zero means cutout. Use the closest visible black for non-STP texels.
      const color = (art[i] & 32767) | (c & 32768);
      target[i] = c && art[i] ? (color || 0x421) : c;
    }
    packStatus.textContent = 'Applied HD page ' + key;
    return 1;
  };
  function packCanvas() {
    const canvas = document.createElement('canvas');
    canvas.width = canvas.height = 512;
    return canvas.getContext('2d');
  }
  byId('savePage').onclick = () => {
    const key = pageList.value;
    const src = sources.get(key);
    if (!src) return;
    const ctx = packCanvas();
    const image = ctx.createImageData(512, 512);
    for (let i = 0; i < 512*512; ++i) {
      const c = src[((i >> 10) << 8) | ((i >> 1) & 255)];
      for (let n = 0; n < 3; n++) {
        const channel = (c >> (5*n)) & 31;
        image.data[i*4+n] = (channel << 3) | (channel >> 2);
      }
      image.data[i*4+3] = c ? 255 : 0;
    }
    ctx.putImageData(image, 0, 0);
    const a = document.createElement('a');
    a.href = ctx.canvas.toDataURL();
    a.download = 'r4-' + key + '.png';
    a.click();
  };
  const packFiles = byId('packFiles');
  packFiles.onchange = async () => {
    const files = Array.from(packFiles.files);
    if (!files.length) return;
    packFiles.disabled = byId('clearPack').disabled = true;
    try {
      if (files.length > 64) throw Error();
      const pack = new Map();
      for (const file of files) {
        const match = /^r4-([a-f0-9]{8})\.png$/i.exec(file.name);
        if (!match || file.size > 2*1024*1024) throw Error();
        const header = new DataView(await file.slice(0,24).arrayBuffer());
        if (header.getUint32(0) !== 0x89504e47 || header.getUint32(16) !== 512 ||
            header.getUint32(20) !== 512) throw Error();
        const bitmap = await createImageBitmap(file);
        const ctx = packCanvas();
        try {
          if (bitmap.width !== 512 || bitmap.height !== 512) throw Error();
          ctx.drawImage(bitmap, 0, 0);
        } finally { bitmap.close(); }
        const bytes = ctx.getImageData(0,0,512,512).data;
        const art = new Uint16Array(512*512);
        for (let i = 0; i < art.length; ++i) {
          const j = i*4;
          if (bytes[j+3] >= 128)
            art[i] = 32768 | (bytes[j] >> 3) | ((bytes[j+1] >> 3) << 5) | ((bytes[j+2] >> 3) << 10);
        }
        pack.set(match[1].toLowerCase(), art);
      }
      replacements = pack;
      Module['reloadPack'] = true; Module.sendPack?.(replacements);
      if (!Number(lod.value)) lod.value = '2';
      filters[1].checked = false;
      updateVideo();
      packStatus.textContent = pack.size + ' HD pages loaded for this tab. Waiting for a match.';
    } catch {
      packStatus.textContent = 'Choose up to 64 exported 512×512 PNGs with their original names. Pack unchanged.';
    } finally {
      packFiles.value = '';
      packFiles.disabled = byId('clearPack').disabled = false;
    }
  };
  byId('clearPack').onclick = () => {
    replacements.clear();
    Module['reloadPack'] = true; Module.sendPack?.(replacements);
    packStatus.textContent = 'Custom pack removed.';
  };
  let runningScale, revision, previewTimer;
  // Keep the saved ceiling separate from the transient renderer scale.
  const autoScale = byId('autoScale');
  // Compare live, foreground gameplay. Keep trial scales out of persistent settings.
  const bench = byId('calibrate');
  const perf = installPerformance(Module, {byId, panel, showPage, scale, lod, filters, autoScale, updateVideo, running:()=>runningScale, revision:()=>revision});
  Module['liveVideo'] = true;
  function setVideo(value) {
    profile = Object.hasOwn(presets, value.profile) ? value.profile : '';
    if (backend) {
      backend.value = ['webgl2','webgpu'].includes(value.backend) && !(streaming && value.backend === 'webgpu') ? value.backend : 'off';
      outputScale.value = [1.5,2,2.5,3,4].includes(value.outputScale) ? value.outputScale : 4;
      sharp.value = value.sharp ?? 35;
      aa.checked = !!value.aa;
      dither.checked = !!value.dither;
    }
    if (volume) volume.value = Number.isFinite(value.volume) ? value.volume : 100;
    lod.value = [1,2,3].includes(value.lod) ? String(value.lod) : "0";
    if (autoScale) autoScale.checked = value.autoScale === true;
    scale.value = [2, 3, 4].includes(value.scale) ? String(value.scale) : '1';
    for (const el of levels) el.value = Number.isFinite(value[el.id]) ? value[el.id] : 100;
    color.value = ['soft', 'vivid'].includes(value.color) ? value.color : 'standard';
    showMeter.checked = value.showMeter !== false;
    adaptiveAudio.checked = value.adaptiveAudio !== false;
    if (pitch) pitch.checked = value.preservePitch === true;
    movieAssist.checked = value.movieAssist !== false;
    scanlines.checked = value.scanlines === true;
    edge.checked = value.edge === true;
    const bits = Number.isInteger(value.flags) ? value.flags : 1;
    filters.forEach((el, i) => { el.checked = !!(bits & (1 << i)); });
  }
  function updateVideo(failed = false) {
    Module['masterVolume'] = volume ? Number(volume.value) : 100;
    if (volume) volume.nextElementSibling.value = volume.value + '%';
    const size = Number(scale.value);
    const flags = filters.reduce((bits, el, i) => bits | (Number(el.checked) << i), 0);
    const detail = Number(lod.value);
    Module['videoFlags'] = flags | (size > 1 && !filters[1].checked ? detail << 6 : 0);
    byId('detailNote').textContent = detail && (size === 1 || filters[1].checked)
      ? 'HD paused. Choose 2× or higher and turn off bilinear filtering.'
      : 'Generate sharper edges locally on visible indexed textures. Longer range can cost speed. Object draw distance stays the same.';
    const enabled = size > 1 && !!autoScale?.checked;
    const dynamic = perf.configure(size,enabled,failed);
    if (autoScale) {
      if (size === 1) autoScale.checked = false;
      if (!enabled && profile === 'automatic') profile = '';
      autoScale.disabled = size < 2;
      byId('autoStatus').textContent = dynamic ? '1× – ' + size + '×' : 'Fixed';
    }
    Module['movieAssist'] = movieAssist.checked;
    Module['adaptiveAudio'] = adaptiveAudio.checked;
    if (pitch) pitch.disabled = !adaptiveAudio.checked;
    Module['preservePitch'] = adaptiveAudio.checked && !!pitch?.checked;
    edge.disabled = filters[0].checked;
    if (edge.disabled) edge.checked = false;
    canvas.classList.toggle('edge', edge.checked);
    canvas.style.imageRendering = filters[0].checked ? 'auto' : 'pixelated';
    const tone = {standard: '', vivid: 'contrast(1.08) saturate(1.2)', soft: 'contrast(.94) saturate(.85)'};
    const values = {scale: size, volume: Module['masterVolume'], autoScale: !!autoScale?.checked, lod: detail, flags, edge: edge.checked, color: color.value,
      showMeter: showMeter.checked, adaptiveAudio: adaptiveAudio.checked, preservePitch: !!pitch?.checked, movieAssist: movieAssist.checked, scanlines: scanlines.checked};
    const picture = [tone[color.value]];
    for (const el of levels) {
      values[el.id] = Number(el.value);
      el.nextElementSibling.value = el.value + '%';
      if (el.value !== '100') {
        const name = el.id === 'saturation' ? 'saturate' : el.id;
        picture.push(name + '(' + el.value + '%)');
      }
    }
    canvas.style.filter = picture.join(' ').trim() || 'none';
    Module.battery = profile === 'battery' && size === 1;
    if (backend) {
      Object.assign(values, {profile, backend:backend.value, outputScale:+outputScale.value,
        sharp:+sharp.value, aa:aa.checked, dither:dither.checked});
      for (const el of [outputScale, sharp, aa, dither]) el.disabled = backend.value === 'off';
      if (!streaming && backend.value === 'off')
        byId('gpuStatus').textContent = 'Choose WebGL 2 or WebGPU to upscale the picture. Internal scale controls 3D detail.';
      byId('sharpValue').value = sharp.value + '%';
      const options = {backend:values.backend, scale:values.outputScale, sharp:values.sharp / 100,
        aa:values.aa, dither:values.dither};
      if (streaming) {
        Module.outputOptions = options;
        Module.sendOutput?.(options);
      } else Module.presenter?.configure(options);
    }
    byId('raster').hidden = !scanlines.checked;
    byId('meter').hidden = !showMeter.checked || !byId('meter').textContent;
    for (const [id, [factor, bits, smooth]] of Object.entries(presets)) {
      if (!byId(id)) continue;
      const special = ['automatic','battery','retina','retinaPlus'];
      const match = special.includes(profile) || special.includes(id) ? profile === id :
        !dynamic && (!backend || backend.value === 'off');
      byId(id).setAttribute('aria-pressed', match && size === factor && flags === bits && smooth === edge.checked);
    }
    if (bench) bench.disabled = !runningScale || runningScale !== Module['requestedScale'];
    const pending = runningScale && runningScale !== Module['requestedScale'];
    byId('compare').disabled = !runningScale || !!pending || size === 1;
    byId('cost').textContent = size === 1 ? 'Original 3D resolution' : size * size + '× as many 3D pixels';
    let note = failed ? 'Could not allocate the selected resolution. Using ' + size + '×.'
      : pending ? 'Switching to ' + Module.requestedScale + '×…'
      : runningScale ? 'Active resolution · ' + runningScale + '×' : 'Starts at ' + size + '×. You can change it during play.';
    if (revision) note += ' · Build ' + revision;
    if (Module.safeMode) note += ' · Temporary settings';
    try { if (!Module.safeMode) localStorage.setItem(videoKey, JSON.stringify(values)); }
    catch { note += ' Browser storage unavailable.'; }
    byId('videoNote').textContent = note;
  }
  try {
    const saved = JSON.parse(localStorage.getItem(videoKey)) || {};
    if (saved.edge === undefined) saved.edge = localStorage.getItem('r4.edge') === '1';
    setVideo(Module.safeMode ? {scale:1, flags:1, volume:saved.volume} : saved);
  } catch { setVideo({}); }
  for (const control of [backend, outputScale, sharp, aa, dither, scale, lod, ...filters])
    control?.addEventListener('change', () => { profile = ''; updateVideo(); });
  for (const control of [ color, showMeter, adaptiveAudio, movieAssist, scanlines, edge])
    control.onchange = () => updateVideo();
  for (const el of levels) el.oninput = () => updateVideo();
  for (const [id, [factor, bits, smooth]] of Object.entries(presets)) {
    if (!byId(id)) continue;
    byId(id).onclick = () => {
      profile = id;
      if (autoScale) autoScale.checked = id === 'automatic';
      if (backend) {
        backend.value = id.startsWith('retina') ? 'webgl2' : 'off';
        outputScale.value = '4';
        sharp.value = '35';
        aa.checked = id === 'retinaPlus';
        dither.checked = false;
      }
      scale.value = String(factor);
      edge.checked = smooth;
      filters.forEach((el, i) => { el.checked = !!(bits & (1 << i)); });
      updateVideo();
    };
  }
  // The disc player can detect movie scanout but cannot reliably distinguish
  // a race from its menus. Use explicit recall to avoid surprise reallocations.
  if (byId('sceneProfiles')) {
    byId('sceneProfiles').hidden = false;
    const scene = byId('scene'), status = byId('sceneStatus'), recall = byId('recallScene');
    const key = () => videoKey + '.' + scene.value;
    const name = () => scene.selectedOptions[0].textContent;
    function readLook() {
      try { return JSON.parse(localStorage.getItem(key())); }
      catch { return null; }
    }
    scene.onchange = () => {
      recall.disabled = !readLook();
      status.textContent = recall.disabled ? 'No saved look for ' + name() + '.' : 'Ready to apply · ' + name();
    };
    recall.disabled = !readLook();
    byId('rememberScene').onclick = () => {
      try {
        const current = JSON.parse(localStorage.getItem(videoKey));
        if (!current) throw Error();
        for (const k of ['volume','showMeter','adaptiveAudio','preservePitch','movieAssist']) delete current[k];
        localStorage.setItem(key(), JSON.stringify(current));
        recall.disabled = false;
        status.textContent = 'Saved · ' + name();
      } catch { status.textContent = 'Browser storage unavailable.'; }
    };
    recall.onclick = () => {
      const look = readLook();
      if (!look) return scene.onchange();
      setVideo({...look,volume:Module.masterVolume,showMeter:showMeter.checked,
        adaptiveAudio:adaptiveAudio.checked,preservePitch:pitch?.checked,movieAssist:movieAssist.checked});
      updateVideo();
      status.textContent = 'Applied · ' + name();
    };
  }
  byId('restoreVideo').onclick = () => {
    for (const id of ['profileWork','twoWay','audioReserve']) {
      const control = byId(id);
      if (id === 'audioReserve') control.value = '28';
      else control.checked = false;
      control.dispatchEvent(new Event('change'));
    }
    setVideo({});
    updateVideo();
  };
  Module['videoScale'] = () => Module['requestedScale'];
  Module['activeVideo'] = (build, actualScale) => {
    revision = build;
    runningScale = actualScale;
    const failed = actualScale !== Module['requestedScale'];
    if (perf.active(failed)) return;
    if (failed && autoScale) autoScale.checked = false;
    if (failed) scale.value = String(actualScale);
    updateVideo(failed);
  };
  // Compare the authoritative framebuffer with its hi-res mirror. Keep both
  // rendering, then return to the panel without reallocating or saving 1×.
  function finishComparison() {
    clearTimeout(previewTimer);
    Module['compareNative'] = false;
    panel.classList.remove('comparing');
    byId('preview').hidden = true;
  }
  byId('compare').onclick = () => {
    if (panel.classList.contains('comparing')) return;
    panel.classList.add('comparing');
    const label = byId('preview');
    label.hidden = false;
    label.textContent = 'Original · 1×';
    Module['compareNative'] = true;
    previewTimer = setTimeout(() => {
      Module['compareNative'] = false;
      label.textContent = 'Selected · ' + runningScale + '×';
      previewTimer = setTimeout(finishComparison, 2000);
    }, 2000);
  };
  panel.addEventListener('close', finishComparison);
  window.addEventListener('blur', finishComparison);
  document.addEventListener('visibilitychange', finishComparison);
  updateVideo();

  function showPage(page) {
    perf.stop();
    pending = -1;
    for (const name of ['state', 'key', 'video']) {
      byId(name + 'Page').hidden = page !== name;
      byId(name + 'Tab').setAttribute('aria-pressed', page === name);
    }
    byId('title').textContent = byId(page + 'Tab').textContent;
    if (page === 'key') { render(); if (players) describePads(); }
    panel.scrollTop = 0;
    if (!panel.open) {
      release();
      panel.showModal();
    }
  }
  byId('quick').onclick = () => showPage('video');
  byId('states').onclick = byId('stateTab').onclick = () => showPage('state');
  byId('controls').onclick = byId('keyTab').onclick = () => showPage('key');
  byId('graphics').onclick = byId('videoTab').onclick = () => showPage('video');

  // Keep the original IndexedDB stores and numeric timestamps so older
  // players can still open manual slots. Quick/recovery saves have private
  // database keys and use slot zero only as temporary runtime transport.
  const result = byId('result'), manage = byId('manageSlot');
  const paths = [], dates = [], previews = [], details = [];
  const quick = [], before = byId('keepBeforeLoad'), auto = byId('autoSave');
  let database, busy, command = 0, canLoad = false, manual, recovery, timer;
  const runtimeSlot = i => i < manual ? i : 0;
  const slotTitle = i => i === recovery ? 'Before load' :
    i >= manual ? 'Quick ' + (i - manual + 1) : 'Slot ' + (i + 1);
  const slotLabel = i => (details[i]?.pin ? '★ ' : '') + slotTitle(i) +
    (details[i]?.name ? ' · ' + details[i].name : '');
  const newest = () => quick.filter(i => dates[i]).sort((a,b) => dates[b] - dates[a])[0];
  function updateTools() {
    const i = manage.selectedIndex < 0 ? -1 : Number(manage.value);
    manage.disabled = byId('deleteSlot').disabled = byId('exportSlot').disabled = i < 0;
    byId('renameSlot').disabled = byId('pinSlot').disabled = i < 0 || i >= manual;
    byId('pinSlot').textContent = details[i]?.pin ? 'Unpin' : 'Pin';
    byId('quickLoad').disabled = !canLoad || newest() == null;
    before.disabled = !canLoad;
  }
  manage.onchange = updateTools;
  function drawSlots() {
    perf.slots(paths.slice(0,manual), dates, canLoad && !busy, i => requestState(i,true,true));
    byId('saveTools').disabled = !!busy;
    const list = byId('slots'), selection = manage.value;
    list.replaceChildren();
    manage.replaceChildren();
    const order = paths.map((_,i) => i).filter(i => i < manual || dates[i]);
    order.sort((a,b) => Number(!!details[b]?.pin) - Number(!!details[a]?.pin));
    let total = 0, unknown = 0;
    for (const i of order) {
      const row = document.createElement('div');
      row.className = 'row';
      const label = document.createElement('span');
      label.style.overflowWrap = 'anywhere';
      if (dates[i]) {
        manage.add(new Option(slotLabel(i), String(i)));
        if (details[i]?.size) total += details[i].size;
        else ++unknown;
      }
      if (previews[i]) {
        const img = new Image();
        img.loading = 'lazy';
        img.decoding = 'async';
        img.alt = '';
        img.src = previews[i];
        row.append(img);
      }
      label.textContent = slotLabel(i);
      const date = document.createElement('small');
      date.textContent = dates[i] ? new Date(dates[i]).toLocaleString() : 'Empty';
      label.append(date);
      row.append(label);
      for (const load of i < manual ? [false,true] : [true]) {
        const button = document.createElement('button');
        button.textContent = load ? 'Load' : 'Save';
        button.disabled = !!busy || (load && (!dates[i] || !canLoad));
        button.onclick = () => requestState(i, load);
        row.append(button);
      }
      list.append(row);
    }
    if (dates[selection]) manage.value = selection;
    byId('slotStorage').textContent = manage.length + ' saved · ' + (total/1048576).toFixed(2) +
      ' MiB of snapshots' + (unknown ? ' plus ' + unknown + ' older saves of unknown size' : '');
    updateTools();
  }
  let noticeTimer;
  function reportState(message) {
    result.textContent = message;
    if (panel.open || !busy) return;
    const status = byId('photoStatus');
    if (!status) return;
    clearTimeout(noticeTimer);
    status.textContent = message;
    noticeTimer = setTimeout(() => { if (status.textContent === message) status.textContent = ''; }, 3500);
  }
  function finishState(message, ok=false) {
    if (busy?.load) perf.loaded(busy.i, ok);
    reportState(message);
    busy = null;
    drawSlots();
  }
  function requestState(i, load, replay=false) {
    if (busy || !database || (load && (!canLoad || !dates[i]))) return;
    if (!load && i < manual && dates[i] && !confirm('Replace ' + slotLabel(i) + '?')) return;
    // Do not take a recovery snapshot on a benchmark replay or when
    // loading recovery itself. Only proceed after a successful commit.
    const protect = load && !replay && before.checked && i !== recovery;
    busy = {i:protect ? recovery : i, load:load && !protect, after:protect ? i : undefined};
    result.textContent = protect ? 'Backing up progress…' : load ? 'Loading…' : 'Saving…';
    drawSlots();
    if (!busy.load) {
      command = runtimeSlot(busy.i) + 1;
      return;
    }
    readSnapshot(i).then(snapshot => {
      const target = runtimeSlot(i);
      FS.writeFile(paths[target], snapshot, {canOwn:true});
      command = -(target + 1);
    }).catch(() => finishState('Could not read this save. Check site storage and reload.'));
  }
  async function readSnapshot(i) {
    const tx = database.transaction(['data','dates']);
    const stamp = tx.objectStore('dates').get(paths[i]);
    const read = tx.objectStore('data').get(paths[i]);
    let bytes = await new Promise((resolve,reject) => {
      tx.oncomplete = () => stamp.result === dates[i] ? resolve(read.result) : reject();
      tx.onabort = reject;
    });
    if (bytes?.gzip) {
      const stream = bytes.gzip.stream().pipeThrough(new DecompressionStream('gzip'));
      bytes = new Uint8Array(await new Response(stream).arrayBuffer());
    }
    if (!bytes?.length) throw Error('Missing save');
    return bytes;
  }
  // Verify the timestamp inside the same transaction as every write.
  // A second tab must not silently replace newer progress or its preview.
  function commitSlot(i, meta, bytes, message) {
    const path = paths[i], remove = meta === null;
    const stamp = remove ? undefined : bytes ? Math.max(Date.now(), (dates[i] || 0)+1) : dates[i];
    const preview = remove ? null : bytes ? busy.preview : previews[i];
    let reason = 'Could not store the save. Check available browser storage.';
    try {
      const tx = database.transaction(['data','dates'],'readwrite');
      tx.onabort = () => finishState(reason);
      tx.oncomplete = () => {
        dates[i] = stamp;
        previews[i] = preview;
        details[i] = meta;
        if (busy.after != null) {
          const next = busy.after;
          busy = null;
          return requestState(next,true,true);
        }
        finishState(message);
        if (stamp) { manage.value = String(i); updateTools(); }
      };
      const records = tx.objectStore('dates'), data = tx.objectStore('data');
      const read = records.get(path);
      read.onsuccess = () => {
        if (read.result !== dates[i]) {
          reason = 'Save changed in another tab. Reload to refresh the list.';
          return tx.abort();
        }
        try {
          if (remove) {
            data.delete(path);
            records.delete(path);
            records.delete('preview:' + path);
            records.delete('details:' + path);
          } else {
            if (bytes) {
              data.put(bytes,path);
              records.put(stamp,path);
              if (preview) records.put({date:stamp,src:preview},'preview:' + path);
              else records.delete('preview:' + path);
            }
            records.put({...meta, date:stamp},'details:' + path);
          }
        } catch { tx.abort(); }
      };
    } catch { finishState(reason); }
  }
  function editSlot(action) {
    if (busy || manage.selectedIndex < 0) return;
    const i = Number(manage.value);
    const meta = {...details[i]};
    if (action === 'delete') {
      if (!confirm('Permanently delete ' + slotLabel(i) + ' from this browser?')) return;
    } else if (action === 'pin') meta.pin = !meta.pin;
    else {
      const name = prompt('Save name (up to 28 characters)', meta.name || '');
      if (name === null) return;
      meta.name = name.trim().slice(0,28);
    }
    busy = {i};
    drawSlots();
    commitSlot(i, action === 'delete' ? null : meta, null, action === 'delete' ? 'Save deleted.' : 'Save updated.');
  }
  for (const action of ['delete','pin','rename']) byId(action + 'Slot').onclick = () => editSlot(action);

  function quickSave() {
    if (busy || perf.active(false)) return;
    const i = quick.reduce((a,b) => (dates[a] || 0) <= (dates[b] || 0) ? a : b);
    requestState(i,false);
  }
  function quickLoad() {
    const i = newest();
    if (busy || perf.active(false)) return;
    if (i == null || !canLoad) return reportState('Quick load unavailable.');
    if (confirm('Load ' + slotTitle(i) + '? This replaces current progress.')) requestState(i,true);
  }
  byId('quickSave').onclick = quickSave;
  byId('quickLoad').onclick = quickLoad;
  function scheduleSave() {
    clearTimeout(timer);
    if (!database || !Number(auto.value)) return;
    timer = setTimeout(() => {
      if (!document.hidden && !panel.open && document.hasFocus() && !Module.sourceSize?.[3]) quickSave();
      scheduleSave();
    }, Number(auto.value) * 60000);
  }
  auto.onchange = before.onchange = () => {
    scheduleSave();
    try { localStorage.setItem('r4.saveOptions', JSON.stringify([auto.value,before.checked])); } catch {}
  };
  window.addEventListener('keydown', event => {
    if (!database || panel.open || !event.altKey || event.ctrlKey || event.metaKey || event.shiftKey ||
        !['KeyS','KeyL'].includes(event.code) || event.target.closest?.('input,select,textarea')) return;
    event.preventDefault();
    event.stopImmediatePropagation();
    if (!event.repeat) event.code === 'KeyS' ? quickSave() : quickLoad();
  }, true);

  // .r4save is the unmodified v5 snapshot followed by a SHA-256 checksum.
  // Only import backups the player emitted. Never accept compressed outer
  // files, unbounded sections or a partial state. The checksum detects
  // damaged files and is not an authenticity check.
  function validSnapshot(bytes) {
    const view = new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength);
    const word = pos => view.getUint32(pos,true);
    if (bytes.length < 36 || word(0) !== 0x50535842 || word(4) !== 5 || word(28) !== 16) return false;
    let offset = 36, mask = 0;
    for (let n=0; n<16; ++n) {
      if (offset+16 > bytes.length) return false;
      const tag = word(offset), flag = word(offset+4), length = word(offset+8);
      if (!tag || tag > 16 || flag > 1 || !length || word(offset+12) || (mask & (1<<tag))) return false;
      mask |= 1<<tag;
      offset += 16;
      if (offset+length > bytes.length || (flag && (length < 5 || word(offset)>8388608))) return false;
      offset += length;
    }
    return offset === bytes.length;
  }
  byId('exportSlot').onclick = async () => {
    if (busy || manage.selectedIndex < 0) return;
    const i = Number(manage.value);
    busy = {i};
    drawSlots();
    try {
      const bytes = await readSnapshot(i);
      const digest = await crypto.subtle.digest('SHA-256',bytes);
      const link = document.createElement('a');
      link.href = URL.createObjectURL(new Blob([bytes,digest],{type:'application/octet-stream'}));
      link.download = 'R4-' + slotTitle(i).replaceAll(' ','-') + '-' + dates[i] + '.r4save';
      link.click();
      setTimeout(() => URL.revokeObjectURL(link.href),5000);
      finishState('Backup download requested.');
    } catch { finishState('Download failed. Try again from a secure browser tab.'); }
  };
  byId('importSlot').onchange = async event => {
    const file = event.target.files[0];
    event.target.value = '';
    if (!file || busy) return;
    const i = paths.findIndex((_,n) => n < manual && !dates[n]);
    if (i < 0) return reportState('Import requires an empty manual slot.');
    busy = {i,load:false};
    drawSlots();
    try {
      if (!file.size || file.size > 16777216) throw Error();
      const data = new Uint8Array(await file.arrayBuffer());
      const snapshot = data.subarray(0,-32);
      if (!validSnapshot(snapshot)) throw Error();
      const digest = new Uint8Array(await crypto.subtle.digest('SHA-256',snapshot));
      if (!digest.every((v,k) => v === data[snapshot.length+k])) throw Error();
      // Generate a fresh header via the ordinary frame-boundary queue.
      // Compare the ABI, codegen, entry point and BIOS before committing.
      busy.imported = snapshot;
      result.textContent = 'Checking compatibility…';
      command = i+1;
    } catch { finishState('Invalid or damaged backup. Choose a trusted .r4save file.'); }
  };
  // IndexedDB owns the durable copy. Keep a MEMFS snapshot only while
  // the runtime needs it, even if all twelve slots are used in one session.
  function releaseSnapshot(i) {
    try { FS.unlink(paths[i]); } catch { /* Already released by the runtime. */ }
  }
  Module['states'] = {
    register(i, path) { paths[i] = path; },
    ready(hle) {
      canLoad = !!hle;
      manual = paths.length;
      for (let n=1; n<=3; ++n) {
        quick.push(paths.length);
        paths.push('quick' + n + ':' + paths[0]);
      }
      recovery = paths.length;
      paths.push('recovery:' + paths[0]);
      const unavailable = () => { result.textContent = 'Browser storage unavailable. Enable site storage and reload.'; };
      try {
        const open = indexedDB.open('r4.states', 1);
        open.onupgradeneeded = () => {
          open.result.createObjectStore('dates');
          open.result.createObjectStore('data');
        };
        open.onerror = unavailable;
        open.onsuccess = () => {
          database = open.result;
          const tx = database.transaction('dates');
          paths.forEach((path, i) => {
            const read = tx.objectStore('dates').get(path);
            read.onsuccess = () => { dates[i] = read.result; };
            const meta = tx.objectStore('dates').get('details:' + path);
            meta.onsuccess = () => { if (meta.result?.date === dates[i]) details[i] = meta.result; };
            const preview = tx.objectStore('dates').get('preview:' + path);
            preview.onsuccess = () => {
              const saved = preview.result;
              if (saved && saved.date === dates[i] && saved.src?.startsWith('data:image/jpeg;base64,'))
                previews[i] = saved.src;
            };
          });
          tx.onabort = unavailable;
          tx.oncomplete = () => {
            try {
              const [interval, protect] = JSON.parse(localStorage.getItem('r4.saveOptions'));
              if (['0','2','5','10'].includes(interval)) auto.value = interval;
              before.checked = protect === true;
            } catch {}
            scheduleSave();
            finishState(canLoad ? 'Choose a slot. The game continues while this menu is open.' :
              'Loading requires the HLE scheduler.');
          };
        };
      } catch { unavailable(); }
    },
    // Sample the last complete software frame only on save. A thumbnail
    // failure must never prevent the runtime from storing the snapshot.
    thumbnail(pixels, base, width, height) {
      if (!busy || busy.imported || busy.load || !width || !height || base + width * height > pixels.length) return;
      try {
        const frame = document.createElement('canvas');
        frame.width = 128;
        frame.height = 96;
        const ctx = frame.getContext('2d');
        const image = ctx.createImageData(128, 96);
        let k = 0;
        for (let y = 0; y < 96; y++) {
          const row = base + Math.floor(y * height / 96) * width;
          for (let x = 0; x < 128; x++) {
            const argb = pixels[row + Math.floor(x * width / 128)];
            image.data[k++] = (argb >> 16) & 255;
            image.data[k++] = (argb >> 8) & 255;
            image.data[k++] = argb & 255;
            image.data[k++] = 255;
          }
        }
        ctx.putImageData(image, 0, 0);
        busy.preview = frame.toDataURL('image/jpeg', .75);
      } catch {}
    },
    take() {
      const next = command;
      command = 0;
      return next;
    },
    async complete(load, i, ok) {
      if (!busy || runtimeSlot(busy.i) !== i || busy.load !== !!load) return;
      if (!ok || load) releaseSnapshot(i);
      if (!ok) return finishState(load ? 'Load failed. Check game and build compatibility.' : 'Save failed.');
      if (load) {
        return finishState('Loaded ' + slotLabel(busy.i) + '.', true);
      }
      const failed = () => finishState('Could not store the save. Check available browser storage.');
      let bytes;
      try {
        // readFile owns the returned bytes. Drop the temporary runtime
        // file before compression and avoid a second full-size Blob copy.
        try { bytes = FS.readFile(paths[i]); }
        finally { releaseSnapshot(i); }
        if (!bytes?.length) return failed();
        if (busy.imported) {
          if (bytes.length < 28 || !busy.imported.subarray(0,28).every((v,k) => v === bytes[k]))
            return finishState('This backup is incompatible with the current game or build.');
          bytes = busy.imported;
        }
        if (bytes.length > 65536 && typeof CompressionStream !== 'undefined' && typeof DecompressionStream !== 'undefined') {
          try {
            const stream = new ReadableStream({
              start(controller) { controller.enqueue(bytes); controller.close(); }
            }).pipeThrough(new CompressionStream('gzip'));
            const gzip = await new Response(stream).blob();
            if (gzip.size < bytes.length) bytes = {gzip};
          } catch { /* Keep the original snapshot on compression failure. */ }
        }
        const dest = busy.i;
        const meta = {...details[dest], size:bytes.gzip?.size || bytes.length};
        const prefix = busy.imported ? 'Imported into ' : 'Saved ';
        commitSlot(dest,meta,bytes,prefix + slotLabel(dest) + ' on this device.');
      } catch { failed(); }
    }
  };
  panel.onclose = () => {
    pending = -1;
    (document.querySelector('.picker input') || canvas).focus();
  };

  async function fullscreen() {
    try {
      if (document.fullscreenElement) await document.exitFullscreen();
      else await byId('stage').requestFullscreen();
    } catch (error) { console.warn('Fullscreen unavailable', error); }
  }
  byId('full').onclick = fullscreen;
  document.addEventListener('fullscreenchange', () => {
    release();
    canvas.focus();
  });

  const held = new Map();
  const counts = new Map();
  const targets = new Set(actions.map(action => action[1]));
  const translated = new WeakSet();
  function send(type, [, code, keyCode]) {
    const key = code === 'ShiftRight' ? 'Shift' : code.replace(/^Key(.)$/, (_, c) => c.toLowerCase());
    const event = new KeyboardEvent(type, {
      code, key, keyCode, which: keyCode, location: code === 'ShiftRight' ? 2 : 0,
      bubbles: true, cancelable: true
    });
    translated.add(event);
    canvas.dispatchEvent(event);
  }
  const players = byId('players');
  const padStatus = byId('padStatus');
  const portIds = [null, null];
  const secondKeys = {KeyI:4, KeyK:6, KeyJ:7, KeyL:5, KeyU:14, KeyO:15,
    KeyP:13, KeyY:12, Digit7:10, Digit8:11, Digit9:8, Digit0:9,
    BracketLeft:0, BracketRight:3};
  const keyBits = [4,6,7,5,14,15,10,11,3,0,13,12,8,9,1,2];
  const standardBits = [14,13,15,12,10,11,8,9,0,3,1,2,4,6,7,5];
  const actionMasks = new Map(actions.map((action, i) => [action, 1 << keyBits[i]]));
  let firstHeld = 0, secondHeld = 0;
  const padSetup = byId('padSetup');
  const padSide = byId('padSide'), padDevice = byId('padDevice');
  const padNav = byId('padNav'), padMessage = byId('padMessage');
  const padStorage = 'r4.gamepads.v1';
  const buttonNames = {
    generic: ['Bottom','Right','Left','Top','L1','R1','L2','R2','Select','Start','L3','R3'],
    ps: ['Cross','Circle','Square','Triangle','L1','R1','L2','R2','Share','Options','L3','R3'],
    xbox: ['A','B','X','Y','LB','RB','LT','RT','View','Menu','LS','RS']
  };
  const directions = ['D-pad up','D-pad down','D-pad left','D-pad right'];
  function defaultDriver() {
    return {style:'generic', dead:20, gain:100, buzz:false, map:standardBits.slice()};
  }
  const drivers = Array.from({length:4}, defaultDriver);
  const selected = [0, 1], preferred = ['', ''];
  const previousMask = [0, 0];
  function driver(side) { return drivers[selected[side]]; }
  function restoreDrivers() {
    try {
      const saved = JSON.parse(localStorage.getItem(padStorage));
      if (!saved) return;
      padNav.checked = saved.nav === true;
      saved.drivers?.slice(0, 4).forEach((v, i) => {
        if (!v || !Object.hasOwn(buttonNames, v.style) ||
            !Number.isInteger(v.dead) || v.dead < 0 || v.dead > 50 ||
            !Number.isInteger(v.gain) || v.gain < 50 || v.gain > 200 ||
            !Array.isArray(v.map) || v.map.length !== 16 || !standardBits.every(b => v.map.includes(b))) return;
        drivers[i] = {style:v.style, dead:v.dead, gain:v.gain, map:v.map, buzz:v.buzz === true};
      });
      for (let i = 0; i < 2; i++) {
        if ([0,1,2,3].includes(saved.selected?.[i])) selected[i] = saved.selected[i];
        if (typeof saved.preferred?.[i] === 'string') preferred[i] = saved.preferred[i];
      }
    } catch { /* Keep the defaults on restricted storage. */ }
  }
  function rememberDrivers() {
    try {
      localStorage.setItem(padStorage, JSON.stringify({drivers, selected, preferred, nav:padNav.checked}));
    } catch { padMessage.textContent = 'Changes apply only to this tab. Browser storage unavailable.'; }
  }
  async function vibrate(pad, test) {
    const motor = pad?.vibrationActuator;
    if (!motor?.playEffect) return;
    let played = false;
    try {
      played = await motor.playEffect('dual-rumble', {
        startDelay:0, duration:test ? 180 : 60, weakMagnitude:.5, strongMagnitude:.25
      }) === 'complete';
    } catch { /* Some browsers expose an actuator without dual-rumble. */ }
    if (test) padMessage.textContent = played ? 'Vibration test complete.' : 'Vibration unavailable for this controller or browser.';
  }
  function digital(pad, side, preview = false) {
    if (!pad) {
      if (!preview) previousMask[side] = 0;
      return 0;
    }
    const d = driver(side);
    let mask = 0;
    for (let i = 0; i < d.map.length; i++) {
      if (pad.buttons[i]?.pressed) mask |= 1 << d.map[i];
    }
    const x = pad.axes[0], y = pad.axes[1];
    // The PSX port consumes direction bits. Adjust the crossover after
    // removing the central deadzone. Default threshold stays at 0.5.
    const dead = d.dead / 100, h = dead + (1 - dead) * 37.5 / d.gain;
    const v = dead + (1 - dead) * .375;
    if (!(mask & 0xa0)) mask |= x < -h ? 128 : x > h ? 32 : 0;
    if (!(mask & 0x50)) mask |= y < -v ? 16 : y > v ? 64 : 0;
    if (!preview) {
      if (d.buzz && (mask & ~previousMask[side] & 0xc00)) vibrate(pad, false);
      previousMask[side] = mask;
    }
    return mask;
  }
  const noPads = [];
  const menuChordPressed = pad => pad?.buttons[10]?.pressed && pad.buttons[11]?.pressed;
  function scanPads() {
    let pads;
    try { pads = navigator.getGamepads?.(); } catch {}
    if (!pads) return noPads;
    // First keep connected ports, then recover a manually selected model.
    // Identical controllers have no stable unique ID in the browser.
    for (let i = 0; i < 2; ++i) {
      const pad = pads[portIds[i]];
      if (!pad?.connected || pad.mapping !== 'standard') portIds[i] = null;
    }
    for (let pass = 0; pass < 2 && portIds.includes(null); pass++) {
      for (const pad of pads) {
        if (!pad?.connected || pad.mapping !== 'standard' || portIds.includes(pad.index)) continue;
        const free = pass ? portIds.indexOf(null) : preferred.findIndex((id,i) =>
          id && pad.id === id && portIds[i] === null);
        if (free >= 0) portIds[free] = pad.index;
      }
    }
    return pads;
  }
  // In mixed mode the first connected device drives the second virtual port.
  const devicePort = () => players.value === 'pads' ? Number(padSide.value) : portIds[0] === null ? 1 : 0;
  const editDriver = () => driver(Number(padSide.value));
  const assignmentMenus = [];
  function showDriver() {
    const d = editDriver();
    byId('padProfile').value = String(selected[Number(padSide.value)]);
    byId('padStyle').value = d.style;
    byId('padDead').value = d.dead;
    byId('padGain').value = d.gain;
    byId('padBuzz').checked = d.buzz;
    byId('padDeadValue').textContent = d.dead + '%';
    byId('padGainValue').textContent = d.gain + '%';
    const names = buttonNames[d.style].concat(directions);
    assignmentMenus.forEach((el,i) => {
      if (el.dataset.style !== d.style) {
        el.replaceChildren(...names.map((name, n) => new Option(name, String(n))));
        el.dataset.style = d.style;
      }
      el.value = String(d.map.indexOf(keyBits[i]));
    });
  }
  function describePads() {
    const pads = scanPads();
    const label = i => pads[portIds[i]] ? 'Pad ' + (portIds[i] + 1) : 'Waiting for pad';
    const mode = players.value;
    const active = portIds[0] === null ? 1 : 0;
    padStatus.textContent = mode === 'keys' ? 'P1 + P2 · Keyboard'
      : mode === 'pads' ? 'P1 · ' + label(0) + '   /   P2 · ' + label(1)
      : mode === 'mixed' ? 'P1 · Keyboard   /   P2 · ' + label(active)
      : 'P1 · Keyboard + ' + label(active);
    byId('padGuide').textContent = mode === 'solo' ? 'Choose a two-player setup for split-screen.'
      : 'Choose Two Player Battle in the game menu.' + (mode === 'keys'
        ? ' P2 uses I J K L to move, U / O to accelerate and brake, P to confirm, Y for Triangle, 7 / 8 to shift, 9 / 0 for L2 / R2 and [ / ] for Select / Start. P2 takes priority on these keys.' : '');
    byId('padMap').hidden = mode === 'keys';
    if (!padSetup) return;
    byId('splitPreset').hidden = mode === 'solo';
    padSetup.hidden = mode === 'keys';
    padSide.disabled = mode !== 'pads';
    if (padSide.disabled) padSide.value = mode === 'mixed' ? '1' : '0';
    const pad = pads[portIds[devicePort()]];
    padDevice.replaceChildren();
    if (!pad) padDevice.add(new Option('Waiting for pad', ''));
    for (const p of pads) {
      if (p?.connected && p.mapping === 'standard') {
        padDevice.add(new Option('Pad ' + (p.index + 1) + (p.id ? ' · ' + p.id : ''), String(p.index)));
      }
    }
    padDevice.value = pad ? String(pad.index) : '';
    padDevice.disabled = padDevice.length < 2;
    byId('padTest').disabled = byId('padBuzz').disabled = !pad?.vibrationActuator?.playEffect;
    padMessage.textContent = pad && byId('padTest').disabled ? 'Vibration unavailable for this controller or browser.' : '';
    showDriver();
  }
  let panelChord = false;
  if (padSetup) {
    restoreDrivers();
    for (const [i, action] of actions.entries()) {
      const label = document.createElement('label'), pick = document.createElement('select');
      pick.onchange = () => {
        const map = editDriver().map, a = map.indexOf(keyBits[i]), b = Number(pick.value);
        [map[a], map[b]] = [map[b], map[a]];
        showDriver();
        rememberDrivers();
      };
      assignmentMenus.push(pick);
      label.append(action[0], pick);
      byId('padBindings').append(label);
    }
    padSide.onchange = describePads;
    padDevice.onchange = () => {
      if (!padDevice.value) return;
      const pads = scanPads(), pos = devicePort(), index = Number(padDevice.value);
      if (pads[index]?.connected && pads[index].mapping === 'standard') {
        if (portIds[1-pos] === index) portIds[1-pos] = portIds[pos];
        portIds[pos] = index;
        portIds.forEach((id,i) => { preferred[i] = pads[id]?.id || ''; });
        rememberDrivers();
      }
      describePads();
    };
    byId('padProfile').onchange = e => {
      selected[Number(padSide.value)] = Number(e.target.value);
      showDriver();
      rememberDrivers();
    };
    byId('padStyle').onchange = e => {
      editDriver().style = e.target.value;
      showDriver();
      rememberDrivers();
    };
    for (const [key, id] of [['dead','padDead'], ['gain','padGain']]) {
      byId(id).oninput = e => {
        editDriver()[key] = Number(e.target.value);
        byId(id + 'Value').textContent = e.target.value + '%';
      };
      byId(id).onchange = rememberDrivers;
    }
    byId('padBuzz').onchange = e => { editDriver().buzz = e.target.checked; rememberDrivers(); };
    byId('padTest').onclick = () => vibrate(scanPads()[portIds[devicePort()]], true);
    byId('padDefaults').onclick = () => {
      drivers[selected[Number(padSide.value)]] = defaultDriver();
      showDriver();
      rememberDrivers();
    };
    byId('splitPreset').onclick = () => {
      byId('performance').click();
      byId('padGuide').textContent = 'Applied 1× Performance for split-screen. Choose Two Player Battle in the game menu.';
    };

    // Fixed physical menu buttons remain usable even with a custom racing map.
    // Never activate save, upload or keyboard-binding controls from a gamepad.
    let highlighted, lastButtons, nextPreview = 0;
    function highlight(el) {
      highlighted?.removeAttribute('data-pad-focus');
      highlighted = el;
      if (!el) return;
      el.dataset.padFocus = '';
      el.focus({preventScroll:true});
      el.scrollIntoView({block:'center'});
    }
    padNav.onchange = () => { highlight(); rememberDrivers(); };
    panel.addEventListener('pointerdown', () => highlight());
    function navigate(pressed) {
      if (pressed & 2) {
        if (pending >= 0) { pending = -1; render(); }
        else panel.close();
        return;
      }
      if (!pressed || pending >= 0 || panel.classList.contains('comparing')) return;
      const items = Array.from(panel.querySelectorAll('button,select,summary,input[type=range],input[type=checkbox]'))
        .filter(el => !el.disabled && el.getClientRects().length &&
          !el.closest('#statePage,#bindings,#benchmark') && el.id !== 'calibrate');
      const current = document.activeElement, i = items.indexOf(current);
      if (!items.length) return;
      if (i < 0 || (pressed & 0x3000)) {
        const next = i < 0 ? 0 : (i + ((pressed & 0x1000) ? -1 : 1) + items.length) % items.length;
        highlight(items[next]);
      } else if (pressed & 0xc000) {
        const delta = (pressed & 0x4000) ? -1 : 1;
        if (current.tagName === 'SELECT') {
          let pos = current.selectedIndex + delta;
          while (current.options[pos]?.disabled) pos += delta;
          if (!current.options[pos]) return;
          current.selectedIndex = pos;
        } else if (current.type === 'range') {
          if (delta > 0) current.stepUp(); else current.stepDown();
        } else {
          highlight(items[(i + delta + items.length) % items.length]);
          return;
        }
        current.dispatchEvent(new Event('input', {bubbles:true}));
        current.dispatchEvent(new Event('change', {bubbles:true}));
      } else if (pressed & 1) current.click();
    }
    // Only run a separate controller poll while the modal is open.
    function pollPanel(now) {
      if (!panel.open) return;
      poll = requestAnimationFrame(pollPanel);
      if (document.hidden || !document.hasFocus()) { lastButtons = undefined; return; }
      const preview = padSetup.open && !padSetup.hidden && !byId('keyPage').hidden;
      if (!padNav.checked && (!preview || now < nextPreview)) return;
      const pads = scanPads();
      if (preview && now >= nextPreview) {
        nextPreview = now + 65;
        const pad = pads[portIds[devicePort()]];
        if ((pad ? String(pad.index) : '') !== padDevice.value) describePads();
        const out = byId('padLive');
        let text = 'Waiting for controller';
        if (pad) {
          const mask = digital(pad, Number(padSide.value), true);
          const labels = actions.filter((_,i) => mask & (1 << keyBits[i])).map(a => a[0]);
          text = 'X ' + Math.round((pad.axes[0] || 0)*100) + '% · Y ' +
            Math.round((pad.axes[1] || 0)*100) + '% · ' + (labels.join(' + ') || 'Neutral');
        }
        if (out.textContent !== text) out.textContent = text;
      }
      if (padNav.checked) {
        let raw = 0;
        for (const id of portIds) {
          const pad = pads[id];
          if (!pad) continue;
          for (let i = 0; i < 16; i++) if (pad.buttons[i]?.pressed) raw |= 1 << i;
        }
        if (!(raw & 0xc00)) panelChord = false;
        if (lastButtons !== undefined) navigate(raw & ~lastButtons);
        lastButtons = raw;
      } else lastButtons = undefined;
    }
    let poll;
    new MutationObserver(() => {
      cancelAnimationFrame(poll);
      lastButtons = undefined;
      if (panel.open) poll = requestAnimationFrame(pollPanel);
      else highlight();
    }).observe(panel, {attributes:true, attributeFilter:['open']});
  }
  if (players) {
    try {
      const mode = localStorage.getItem('r4.players');
      if (['solo','mixed','pads','keys'].includes(mode)) players.value = mode;
    } catch {}
    players.onchange = () => {
      release();
      describePads();
      try { localStorage.setItem('r4.players', players.value); } catch {}
    };
    for (const name of ['gamepadconnected','gamepaddisconnected'])
      window.addEventListener(name, describePads);
    Module['readPads'] = () => {
      if (Module.benchmarkReplay) { Module.secondPad = -1; return 65535; }
      const mode = players.value;
      let one = 0, two = 0;
      if (!panel.open && !document.hidden && document.hasFocus()) {
        one = firstHeld;
        if (mode === 'keys') two = secondHeld;
        else {
          const pads = scanPads();
          const first = pads[portIds[0]];
          const other = pads[portIds[1]];
          if (padNav?.checked) {
            if (menuChordPressed(first) || menuChordPressed(other)) {
              if (!panelChord) queueMicrotask(() => {
                if (!panel.open && document.hasFocus()) {
                  showPage('key');
                  byId('keyTab').focus();
                }
              });
              panelChord = true;
              Module.secondPad = mode === 'solo' ? -1 : 65535;
              return 65535;
            }
            panelChord = false;
          }
          if (mode === 'mixed') two = digital(first || other, 1);
          else if (mode === 'pads') {
            one = digital(first, 0);
            two = digital(other, 1);
          } else one |= digital(first || other, 0);
        }
      }
      Module['secondPad'] = mode === 'solo' ? -1 : 65535 ^ two;
      return 65535 ^ one;
    };
  }
  function release() {
    firstHeld = secondHeld = 0;
    for (const action of new Set(held.values())) send('keyup', action);
    held.clear();
    counts.clear();
  }
  window.addEventListener('blur', release);
  document.addEventListener('visibilitychange', release);
  let nativeHeld = false;
  function endNative() {
    if (nativeHeld) Module.compareNative = nativeHeld = false;
  }
  window.addEventListener('blur',endNative);
  document.addEventListener('visibilitychange',endNative);
  function handle(event) {
    if (translated.has(event)) return;
    const {code, type, repeat} = event;
    const down = type === 'keydown';
    if (!down && (code === 'KeyB' || code.startsWith('Alt'))) endNative();
    if (byId('guide')?.open) return;
    if (down && !repeat && event.altKey && !event.ctrlKey && !event.metaKey &&
        !panel.open && byId('launch').hidden && !Module.benchmarkReplay &&
        !held.has(code) && !event.target.closest?.('input,textarea,select')) {
      const id = {Digit1:'performance',Digit2:'hd',Digit3:'retina'}[code];
      if (id || code === 'KeyB') {
        event.preventDefault();
        event.stopImmediatePropagation();
        if (id) byId(id)?.click();
        else Module.compareNative = nativeHeld = true;
        return;
      }
    }
    if (code === 'F2' && (!panel.open || pending < 0)) {
      event.preventDefault();
      event.stopImmediatePropagation();
      if (down && !repeat) panel.open ? panel.close() : showPage('state');
      return;
    }
    if (panel.open) {
      event.stopImmediatePropagation();
      if (pending < 0) return;
      event.preventDefault();
      if (!down || repeat) return;
      if (code === 'Escape') { pending = -1; render(); return; }
      if (!allowed(code)) { notice.textContent = 'Reserved key. Choose another.'; return; }
      const previous = keys.indexOf(code);
      if (previous >= 0) keys[previous] = keys[pending];
      keys[pending] = code;
      save();
      return;
    }
    if (code === 'F11' || (code === 'Escape' && document.fullscreenElement)) {
      event.preventDefault();
      event.stopImmediatePropagation();
      if (down && !repeat) fullscreen();
      return;
    }
    // A modifier pressed after a P2 key must not swallow its release.
    const secondBit = players?.value === 'keys' && Object.hasOwn(secondKeys, code)
      ? 1 << secondKeys[code] : 0;
    if (!held.has(code) && !(secondHeld & secondBit) && (byId('pickArea').classList.contains('picker') ||
        event.target.closest?.('button,input') || event.ctrlKey || event.metaKey || event.altKey)) return;
    if (secondBit) {
      event.preventDefault();
      event.stopImmediatePropagation();
      if (!repeat) secondHeld = down ? secondHeld | secondBit : secondHeld & ~secondBit;
      return;
    }
    const action = slots[keys.indexOf(code)];
    if (!action && !targets.has(code)) return;
    // Suppress original SDL bindings even after a key has been reassigned.
    event.preventDefault();
    event.stopImmediatePropagation();
    if (!action || repeat || down === held.has(code)) return;
    if (down) held.set(code, action);
    else held.delete(code);
    // Multiple physical keys can hold the same virtual button.
    const count = (counts.get(action) || 0) + (down ? 1 : -1);
    counts.set(action, count);
    if (count === (down ? 1 : 0)) {
      const bit = actionMasks.get(action);
      firstHeld = down ? firstHeld | bit : firstHeld & ~bit;
      send(type, action);
    }
  }
  window.addEventListener('keydown', handle, true);
  window.addEventListener('keyup', handle, true);
})();
