// One batch per foreground report, on either the page or CPU worker.
// Intervals are VBlank-to-VBlank wall times, even when a present is skipped.
function frameTail(windows) {
  const times = windows.flatMap(s => s.intervals);
  if (!times.length) return null;
  times.sort((a, b) => b - a);
  const n = Math.ceil(times.length / 100);
  let total = 0;
  for (let i = 0; i < n; ++i) total += times[i];
  return {
    lowFps: +(1000 * n / total).toFixed(1),
    spikes: times.filter(ms => ms > 1000 * 2 / 59.94).length,
    worstMs: +times[0].toFixed(1), frames: times.length
  };
}

function installPerformance(Module, {byId, panel, showPage, scale, lod, filters, autoScale,
                                     updateVideo, running, revision}) {
  const box = byId('benchmark'), bench = byId('calibrate'), stop = byId('stopTest');
  let trial, ceiling, dynamic, originalFlags, reduced = [], settle = 0, low = 0, high = 0;
  let history = [], previousFill, baseline = 0, decline = 0, streak = 0;
  let previousScene, pressure = false, limit;
  let probe, cooldown = 0, bestCost = Infinity, bestSpeed = 0;
  function reset() {
    low = high = bestSpeed = 0;
    bestCost = Infinity;
  }
  const warning = 'Stopped. Original settings restored.';
  const configKey = 'r4.optimized.v1'; // localStorage belongs to this browser profile and origin.
  if (autoScale) {
    byId('adaptiveBox').hidden = false;
    autoScale.onchange = () => updateVideo();
  }
  function configure(size, enabled, failed) {
    if (ceiling !== size || enabled !== dynamic || failed || originalFlags !== Module.videoFlags) {
      if (ceiling !== size || enabled !== dynamic || failed) Module.requestedScale = size;
      originalFlags = Module.videoFlags;
      ceiling = size;
      dynamic = enabled;
      reduced = [];
      reset();
      if (probe) Module.requestedScale = size;
      probe = null;
      settle = cooldown = 0;
    }
    // An unrelated edit or a resolution acknowledgement refreshes videoFlags.
    // Keep reductions transient and the controls at their full-quality values.
    for (const mask of reduced) Module.videoFlags &= ~mask;
    return dynamic;
  }

  Module.tuneResolution = (speed, work, draw, skipped, source) => {
    const size = running();
    if (!dynamic || !size || size !== Module.requestedScale || document.hidden || panel.open ||
        !source || source[3] || source[2] !== size || !Number.isFinite(speed + work + draw)) {
      reset();
      if (probe) {
        probe.samples = probe.wins = 0;
        settle = 1;
      }
      return;
    }
    if (settle) { --settle; return; }
    const cost = work + draw;
    // Software raster time is counted as CPU work. With a cheap present,
    // check whether lowering the scale actually helps before keeping it.
    if (probe) {
      const sameMode = source[0] === probe.w * size && source[1] === probe.h * size;
      if (cost <= probe.cost * .92 || speed >= probe.speed + .05) ++probe.wins;
      if (sameMode && ++probe.samples < 3) return;
      if (!sameMode || probe.wins < 2) {
        Module.requestedScale = size + 1;
        cooldown = 30;
      }
      probe = null;
      settle = 2;
      return;
    }
    if (cooldown) --cooldown;
    const slow = (speed < .94 && cost > 15) || (pressure && cost > 14);
    if (slow) {
      low += speed < .7 || pressure ? 1.5 : 1;
      bestCost = Math.min(cost, bestCost);
      bestSpeed = Math.max(speed, bestSpeed);
    } else {
      low = bestSpeed = 0;
      bestCost = Infinity;
    }
    const next = Math.min(ceiling, size + 1);
    high = !skipped && !pressure && speed >= .99 && cost * (next / size) ** 2 < 15 ? high + 1 : 0;
    if (low >= 3) {
      // Disable one effect at a time. Never touch audio, controller or game timing.
      const effect = [192, 2, 4].find(mask => Module.videoFlags & mask);
      if (effect) {
        reduced.push(effect);
        Module.videoFlags &= ~effect;
      } else if (size > 1) {
        if (draw < 2) {
          if (cooldown) { reset(); return; }
          probe = {cost:bestCost, speed:bestSpeed, samples:0, wins:0,
                   w:source[0]/size, h:source[1]/size};
        }
        Module.requestedScale = size - 1;
      } else return;
    } else if (high >= 8) {
      if (size < ceiling) Module.requestedScale = next;
      else if (reduced.length) Module.videoFlags |= originalFlags & reduced.pop();
      else return;
    } else return;
    reset();
    settle = probe ? 1 : 5;
  };

  if (!box || !bench || !stop) return {configure, active() {}, stop() {}, slots() {}, loaded() {}};
  box.hidden = false;
  box.insertAdjacentHTML('beforeend', `
<details id="timingPanel">
  <summary>Frame timing</summary>
  <p id="timingStats">Waiting for gameplay.</p>
  <canvas id="timingGraph" width="584" height="128" role="img"
    aria-label="Mean frame time in milliseconds per second, newest at right"
    style="position:static;display:block;width:100%!important;height:auto!important"></canvas>
  <p id="timingKey"></p>
  <p>60 one-second averages. CPU includes software rasterization. Draw measures presentation.
     The dashed line marks 16.7 ms. The 1% low uses the slowest simulation intervals over
     10 reports. Spikes exceed two frame periods.</p>
</details>`);
  bench.insertAdjacentHTML('beforebegin', `
<label>Test from<select id="testSlot"><option value="">Live play</option></select></label>
<label><input type="checkbox" id="extendedTest"> Extended · test for 12 seconds per scale and apply the best stable result</label>
<button id="useOptimized" hidden></button>`);
  const timing = byId('timingPanel'), graph = byId('timingGraph');
  const slot = byId('testSlot'), extended = byId('extendedTest'), saved = byId('useOptimized');
  const apply = byId('applyTest'), download = byId('exportTest'), result = byId('testResult');
  let loadSlot;
  const colors = ['#ffce63', '#65d5db', '#b19af8'];
  function plot() {
    if (!timing.open || !panel.open || !history.length) return;
    const ctx = graph.getContext('2d');
    if (!ctx) return;
    ctx.fillStyle = '#1e1e20';
    ctx.fillRect(0, 0, graph.width, graph.height);
    const latest = history.at(-1);
    byId('timingStats').textContent = Module.frameSummary;
    const fields = ['workMs', 'drawMs', 'waitMs'];
    const names = ['CPU', 'Draw', 'Wait'];
    byId('timingKey').innerHTML = fields.map((field, i) =>
      '<span style="color:' + colors[i] + '">' + names[i] + ' ' +
      latest[field].toFixed(1) + ' ms</span>').join(' · ');
    const max = Math.max(34, ...history.map(s => s.workMs + s.drawMs + s.waitMs));
    const unit = 112 / max;
    for (let i = 0; i < history.length; ++i) {
      let y = 120;
      for (let j = 0; j < fields.length; ++j) {
        ctx.fillStyle = colors[j];
        const height = history[i][fields[j]] * unit;
        y -= height;
        ctx.fillRect(graph.width - (history.length - i) * 9, y, 8, height);
      }
    }
    ctx.fillStyle = '#fff';
    ctx.font = '13px monospace';
    ctx.textAlign = 'right';
    ctx.fillText(Math.ceil(max), 37, 13, 35);
    ctx.fillText('0', 37, 124);
    const budget = 120 - unit * 1000 / 59.94;
    if (budget < 103) ctx.fillText('16.7', 37, budget + 4);
    for (let x = 44; x < graph.width; x += 8) ctx.fillRect(x, budget, 4, 1);
  }
  timing.ontoggle = plot;

  // Software rasterization is charged to work, not the presentation timer.
  // A repeated save adds a useful comparison with the same scene at 1×.
  function estimate(speed, work, draw, nativeCost) {
    const cost = work + draw;
    if (speed >= .97) return 'On pace';
    if (cost < 15) return 'Waiting';
    if (draw >= cost * .4 || (nativeCost > 0 && cost > nativeCost * 1.35)) return 'Rendering';
    return draw <= cost * .2 ? 'CPU' : 'Mixed';
  }

  function observe(s, source) {
    const scene = [source?.[0], source?.[1], source?.[2], source?.[3], Module.videoFlags].join('/');
    if (scene !== previousScene) {
      history = [];
      previousScene = scene;
      previousFill = undefined;
      baseline = decline = streak = 0;
    }
    // Include one callback of reserve and warn on rapid depletion before a gap.
    const fill = s.queueMs, reserve = Math.max(35, s.maxGapMs + 10);
    pressure = fill >= 0 && (fill < reserve || s.outputPressure ||
      (previousFill > fill && 2 * fill - previousFill < reserve) || s.underrunMs > 0);
    previousFill = fill;
    limit = estimate(s.speed, s.workMs, s.drawMs);
    // Establish a same-configuration baseline before flagging a sustained decline.
    // A different scene or foreground transition starts a new baseline.
    if (streak < 30) baseline += (s.speed - baseline) / ++streak;
    else decline = s.speed < .97 && s.speed < baseline * .9 ? decline + 1 : 0;
    history.push(s);
    if (history.length > 60) history.shift();
    const tail = frameTail(history.slice(-10));
    Module.frameSummary = 'Estimate · ' + limit + (decline >= 15 ? ' · Sustained slowdown' : '') +
      (pressure ? ' · Audio pressure' : '') + (reduced.length ? ' · Effects reduced' : '') +
      (probe ? ' · Testing lower resolution' : cooldown ? ' · Scale cut ineffective' : '') +
      (tail ? '\n1% low ' + tail.lowFps + ' FPS · ' + tail.spikes + ' spikes · Peak ' + tail.worstMs + ' ms' : '');
    plot();
  }

  function use(profile) {
    scale.value = String(profile.scale);
    filters.forEach((el, i) => { el.checked = !!(profile.flags & (1 << i)); });
    lod.value = String(profile.lod);
    if (autoScale) autoScale.checked = false;
    scale.dispatchEvent(new Event('change'));
    apply.hidden = true;
  }
  function offer(profile) {
    if (!profile || ![1, 2, 3, 4].includes(profile.scale) || ![0, 1, 2, 3].includes(profile.lod) ||
        !Number.isInteger(profile.flags) || (profile.flags & 15) !== profile.flags) return;
    saved.hidden = false;
    saved.textContent = 'Restore optimized ' + profile.scale + '×';
    saved.onclick = () => use(profile);
  }
  try { offer(JSON.parse(localStorage.getItem(configKey))); } catch {}

  function finish(message) {
    const run = trial;
    if (!run) return;
    trial = null;
    previousScene = undefined;
    Module.benchmarkReplay = false;
    stop.hidden = true;
    Module.requestedScale = run.original;
    Module.videoFlags = run.flags;
    reset();
    settle = 5;
    const rows = run.rows;
    const pass = rows.filter(r => r.stable).pop();
    const pick = pass?.scale || 1;
    const profile = {scale:pick, flags:run.flags & 15, lod:run.lod};
    apply.hidden = !!message || !rows.length;
    apply.textContent = 'Use ' + pick + '×';
    apply.onclick = () => use(profile);
    result.textContent = message || (pass ? 'Recommended scale · ' + pick + '×'
      : 'No scale held full speed. Try 1× and check the expanded meter.');
    byId('testRows').textContent = rows.map(r => r.scale + '×   ' + r.speed + '% speed   ' +
      r.fps + ' FPS   ' + r.missing + ' ms gaps · ' + r.estimate +
      (r.tail ? '\n     1% low ' + r.tail.lowFps + ' FPS · ' + r.tail.spikes + ' spikes' : '')).join('\n');
    download.hidden = !rows.length;
    download.onclick = () => {
      const a = document.createElement('a');
      a.download = 'r4-benchmark.json';
      const report = {revision:revision(), flags:run.flags, lod:run.lod, slot:run.slot + 1 || null,
                      secondsPerScale:run.count, rows};
      a.href = URL.createObjectURL(new Blob([JSON.stringify(report, null, 2)], {type:'application/json'}));
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 5000);
    };
    if (!message && run.extended && pass) {
      use(profile);
      result.textContent = 'Applied ' + pick + '×';
      try {
        localStorage.setItem(configKey, JSON.stringify(profile));
        offer(profile);
      } catch { result.textContent += ' · Browser storage unavailable'; }
    } else updateVideo();
  }
  function reveal() {
    showPage('video');
    box.scrollIntoView({block:'nearest'});
  }
  function request(size) {
    Module.requestedScale = size;
    Module.videoFlags = (trial.flags & ~192) | (size > 1 && !(trial.flags & 2) ? trial.lod << 6 : 0);
    trial.size = size;
    trial.samples = [];
    trial.warm = true;
    trial.loading = trial.slot >= 0;
    stop.textContent = (trial.loading ? 'Loading save at ' : 'Testing ') + size + '× · Stop';
    if (trial.loading) loadSlot(trial.slot);
  }
  bench.onclick = () => {
    if (!running() || running() !== Module.requestedScale || trial) return;
    const chosen = slot.value === '' ? -1 : Number(slot.value);
    if (chosen >= 0 && (slot.disabled || !confirm('Reload slot ' + (chosen + 1) +
        ' before every scale? This replaces unsaved progress. The save itself stays unchanged.'))) return;
    const original = probe ? running() + 1 : running();
    probe = null;
    reset();
    trial = {original, flags:originalFlags, rows:[], slot:chosen, lod:Number(lod.value),
             extended:extended.checked, count:extended.checked ? 12 : 5};
    Module.benchmarkReplay = chosen >= 0;
    stop.hidden = false;
    panel.close();
    if (chosen >= 0 || !Module.sourceSize?.[3]) request(1);
    else stop.textContent = 'Waiting for gameplay · Stop';
  };
  stop.onclick = () => { finish(warning); reveal(); };
  document.addEventListener('visibilitychange', () => {
    previousScene = undefined;
    if (trial && document.hidden) trial.warm = true;
  });
  Module.benchmarkFrame = (fps,speed,fill,missing,dropped,gap,work,draw,wait,skipped,interpreted,decode) => {
    const source = Module.sourceSize;
    const valid = !document.hidden && Number.isFinite(speed + work + draw + wait + fps + missing);
    const sample = {fps,speed,queueMs:fill,underrunMs:missing,droppedMs:dropped,maxGapMs:gap,
      workMs:work,drawMs:draw,waitMs:wait,skipped,interpreted,decodeMs:decode,
      intervals:Array.from(Module.frameIntervals || []).filter(t => t > 0 && Number.isFinite(t)),
      outputPressure:Module.audioBackend === 'worklet' && !!Module.webAudio?.pressure,
      outputTargetMs:Module.audioBackend === 'worklet' ? Module.webAudio?.targetMs : undefined,
      p95Ms:Module.frameP95,audioRate:Module.audioRate,stretch:!!Module.stretchActive};
    if (!trial) {
      if (valid) observe(sample, source);
      return false;
    }
    if (trial.loading) return true;
    if (!trial.size && source && !source[3] && valid) request(1);
    if (!valid || !source || source[3] || source[2] !== trial.size || running() !== trial.size) {
      trial.warm = true;
      stop.textContent = source?.[3] ? 'Waiting for gameplay · Stop' : 'Preparing test · Stop';
      return true;
    }
    if (trial.warm) {
      trial.warm = false;
      stop.textContent = 'Testing ' + trial.size + '× · Stop';
      return true;
    }
    observe(sample, source);
    const {samples, size, count} = trial;
    samples.push(sample);
    stop.textContent = 'Testing ' + size + '× · ' + samples.length + '/' + count + ' · Stop';
    if (samples.length < count) return true;
    const sum = key => samples.reduce((n,r) => n + r[key], 0);
    const meanSpeed = sum('speed') / count, tail = frameTail(samples);
    const stable = samples.every(r => r.speed >= .97 && r.underrunMs === 0 && !r.skipped &&
      (!r.audioRate || r.audioRate >= .97)) && meanSpeed >= .985 &&
      (!trial.extended || !tail || (tail.lowFps >= 30 && tail.spikes <= tail.frames * .01));
    const workMs = sum('workMs') / count, drawMs = sum('drawMs') / count;
    const nativeCost = trial.slot >= 0 ? trial.rows[0]?.costMs : null;
    trial.rows.push({scale:size, fps:+(sum('fps')/count).toFixed(1), speed:Math.round(meanSpeed * 100),
                     costMs:workMs + drawMs, estimate:estimate(meanSpeed, workMs, drawMs, nativeCost),
                     missing:+sum('underrunMs').toFixed(1), stable, tail, samples});
    if (size < 4 && meanSpeed >= .8) request(size + 1);
    else { finish(); reveal(); }
    return true;
  };
  return {
    configure,
    active(failed) {
      if (!trial) return false;
      if (!failed) return true;
      finish('Test stopped. The requested resolution was unavailable.');
      return false;
    },
    stop() { finish(warning); plot(); },
    slots(paths, dates, available, load) {
      loadSlot = load;
      const selection = slot.value;
      slot.length = 1;
      paths.forEach((path, i) => {
        if (dates[i]) slot.add(new Option('Slot ' + (i + 1), String(i)));
      });
      slot.value = selection;
      if (slot.selectedIndex < 0) slot.selectedIndex = 0;
      slot.disabled = !available || slot.length === 1;
    },
    loaded(i, ok) {
      previousScene = undefined;
      if (trial?.loading && trial.slot === i) {
        trial.loading = false;
        if (!ok) { finish('Could not load the selected save. Original settings restored.'); reveal(); }
      }
    }
  };
}
