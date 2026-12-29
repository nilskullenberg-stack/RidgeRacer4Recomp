// One batch per foreground report, on either the page or CPU worker.
// Intervals are VBlank-to-VBlank wall times, even when a present is skipped.
function frameTail(windows, quality) {
  const times = windows.flatMap(s => s.intervals);
  if (!times.length) return null;
  times.sort((a, b) => b - a);
  if (quality) {
    // Avoid quoting a single worst interval as a 0.1% low on a short run.
    if (times.length >= 1000) {
      const count = Math.ceil(times.length / 1000);
      quality.lowPointOne = +(1000 * count / times.slice(0,count).reduce((a,b) => a+b,0)).toFixed(1);
    }
    quality.onTime = Math.round(100 * times.filter(ms => Math.abs(ms * 59.94 - 1000) <= 100).length / times.length);
  }
  const n = Math.ceil(times.length / 100);
  let total = 0;
  for (let i = 0; i < n; ++i) total += times[i];
  return {
    lowFps: +(1000 * n / total).toFixed(1),
    spikes: times.filter(ms => ms > 1000 * 2 / 59.94).length,
    worstMs: +times[0].toFixed(1), frames: times.length
  };
}

// The work timer includes software rasterization. Only charge the estimated
// pixel cost again at higher scales. In uninstrumented builds, allow a
// guarded recovery trial with a margin instead of scaling the entire CPU.
function rasterCost(work, profile) {
  const estimate = profile?.rasterMs;
  return Number.isFinite(estimate) && estimate >= 0 ? Math.min(estimate, Math.max(0, work)) : null;
}
function projectedCost(size, next, work, draw, profile) {
  const raster = rasterCost(work, profile) ?? Math.min(1, Math.max(0, work));
  return work - raster + (raster + draw) * (next / size) ** 2;
}

function scoreScale(samples, extended) {
  const count = samples.length;
  const sum = key => samples.reduce((n,r) => n + r[key], 0);
  const speed = sum('speed') / count;
  const quality = {}, tail = frameTail(samples, quality);
  const queues = samples.map(s => s.queueMs).filter(ms => ms >= 0);
  const queue = queues.length ? Math.round(queues.reduce((a,b)=>a+b,0) / queues.length) : null;
  const missing = sum('underrunMs'), dropped = sum('droppedMs');
  const reasons = [];
  if (speed < .985 || samples.some(r => r.speed < .97)) reasons.push('slow simulation');
  if (missing > 0) reasons.push('audio gaps');
  if (dropped > 0) reasons.push('audio dropped');
  if (samples.some(r => r.skipped)) reasons.push('skipped presents');
  if (samples.some(r => r.audioRate && r.audioRate < .97)) reasons.push('audio slowed');
  if (extended && tail && (tail.lowFps < 30 || tail.spikes > tail.frames * .01)) reasons.push('uneven pacing');
  const elapsedMs = samples.reduce((n,r) => n + r.intervals.reduce((a,b) => a+b,0), 0);
  const reused = sum('reused');
  const submittedFps = elapsedMs ? +Math.max(0, sum('fps')/count - reused*1000/elapsedMs).toFixed(1) : null;
  return {fps:+(sum('fps')/count).toFixed(1), speed:Math.round(speed * 100), reused, submittedFps,
          missing:+missing.toFixed(2), dropped:+dropped.toFixed(2), queue, stable:!reasons.length,
          reasons, tail, quality, samples};
}

// Prefer the highest stable scale within one 2,048-frame packet of the
// smallest measured reserve. The queue is one part of total audio latency.
function chooseScale(rows) {
  const stable = rows.filter(r => r.stable);
  const queued = stable.filter(r => r.queue !== null);
  if (!queued.length) return stable.at(-1);
  const threshold = Math.min(...queued.map(r => r.queue)) + 47;
  return queued.filter(r => r.queue <= threshold).at(-1);
}

function installPerformance(Module, {byId, panel, showPage, scale, lod, filters, autoScale,
                                     updateVideo, running, revision}) {
  const box = byId('benchmark'), bench = byId('calibrate'), stop = byId('stopTest');
  let trial, ceiling, dynamic, originalFlags, reduced = [], settle = 0, low = 0, high = 0;
  let history = [], previousFill, baseline = 0, decline = 0, streak = 0;
  let previousScene, pressure = false, limit;
  let recovery, effectProbe, blocked = 0, mode, recoveryCooldown = 0;
  const effectiveFlags = () => originalFlags & ~reduced.reduce((a,b)=>a|b, 0);
  function clearTests() {
    probe = recovery = effectProbe = null;
    blocked = cooldown = recoveryCooldown = 0;
    reset();
  }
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
      clearTests();
      settle = 0;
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
      const test = probe || recovery || effectProbe;
      if (test) {
        test.samples = test.wins = 0;
        settle = 1;
      }
      return;
    }
    const key = source[0]/size + '/' + source[1]/size;
    if (mode !== key) {
      mode = key;
      blocked = cooldown = recoveryCooldown = 0;
      reset();
    }
    if (settle) { --settle; return; }
    const cost = work + draw;
    if (recovery) {
      // Revert an expensive upscale or filter as soon as two of the next
      // three reports lose headroom. Exclude the resize transition.
      if (speed < .97 || pressure || skipped || cost > 16.7) ++recovery.wins;
      if (recovery.mode === mode && ++recovery.samples < 3 && recovery.wins < 2) return;
      if (recovery.mode !== mode || recovery.wins >= 2) {
        if (recovery.mask) {
          reduced.push(recovery.mask);
          Module.videoFlags = effectiveFlags();
        } else Module.requestedScale = size - 1;
        recoveryCooldown = 30;
      }
      recovery = null;
      settle = 2;
      return;
    }
    if (effectProbe) {
      if (cost <= effectProbe.cost * .95 || speed >= effectProbe.speed + .04) ++effectProbe.wins;
      if (effectProbe.mode === mode && ++effectProbe.samples < 3) return;
      if (effectProbe.mode !== mode || effectProbe.wins < 2) {
        blocked |= reduced.pop();
        Module.videoFlags = effectiveFlags();
      }
      effectProbe = null;
      settle = 2;
      return;
    }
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
    if (recoveryCooldown) --recoveryCooldown;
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
    const profile = Module.runtimeProfile;
    const raster = rasterCost(work, profile);
    high = !recoveryCooldown && !skipped && !pressure && speed >= .99 &&
      projectedCost(size, next, work, draw, profile) < 15 ? high + 1 : 0;
    if (low >= 3) {
      // Disable one effect at a time. Never touch audio, controller or game timing.
      // The profiler samples raster time. If even removing every draw
      // could not save 1 ms and CPU alone exceeds budget, retain quality.
      if (raster !== null && raster + draw < 1 && work - raster > 16.7) { reset(); return; }
      const effect = [192, 2, 4].find(mask => !(blocked & mask) && (Module.videoFlags & mask));
      if (effect) {
        if (raster !== null || draw < 2)
          effectProbe = {mode, cost:bestCost, speed:bestSpeed, samples:0, wins:0};
        reduced.push(effect);
        Module.videoFlags &= ~effect;
      } else if (size > 1) {
        if (draw < 2 || raster !== null) {
          if (cooldown) { reset(); return; }
          probe = {cost:bestCost, speed:bestSpeed, samples:0, wins:0,
                   w:source[0]/size, h:source[1]/size};
        }
        Module.requestedScale = size - 1;
      } else return;
    } else if (high >= 8) {
      if (size >= ceiling && !reduced.length) return;
      recovery = {mode, samples:0, wins:0};
      if (size < ceiling) {
        Module.requestedScale = next;
        blocked = 0;
      } else {
        recovery.mask = reduced.pop();
        Module.videoFlags = effectiveFlags();
      }
    } else return;
    reset();
    settle = probe || recovery || effectProbe ? 1 : 5;
  };

  if (!box || !bench || !stop || !byId('testScene')) return {configure, active() {}, stop() {}, slots() {}, loaded() {}};
  box.hidden = false;
  box.insertAdjacentHTML('beforeend', `
<details id="timingPanel">
  <summary>Frame timing</summary>
  <div id="health" hidden>
    <div><small>Speed</small><b id="healthSpeed"></b></div>
    <div><small>Work + draw</small><b id="healthCost"></b></div>
    <div><small>Audio gaps</small><b id="healthGaps"></b></div>
  </div>
  <p id="advice"></p>
  <p id="timingStats">Waiting for gameplay.</p>
  <canvas id="timingGraph" width="584" height="128" role="img"
    aria-label="Mean frame time in milliseconds per second, newest at right"
    style="position:static;display:block;width:100%!important;height:auto!important"></canvas>
  <p id="timingKey"></p>
  <p>60 one-second averages. CPU includes software rasterization. Draw measures presentation.
     The dashed line marks 16.7 ms. The 1% low uses the slowest simulation intervals over
     10 reports. Spikes exceed two frame periods. On-time intervals fall within 10% of 16.7 ms.
     Reports show the 0.1% low after 1,000 intervals. Queue length is only part of audio latency.</p>
  <button id="copyStats" disabled>Copy diagnostics</button>
  <span id="copyStatus" role="status"></span>
  <textarea id="diagnostics" rows="6" readonly hidden aria-label="Timing summary"></textarea>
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
    byId('health').hidden = false;
    function metric(id, text, warn) {
      const field = byId(id);
      field.textContent = text;
      field.classList.toggle('warn', warn);
    }
    const cost = latest.workMs + latest.drawMs;
    metric('healthSpeed', Math.round(latest.speed * 100)+'%', latest.speed < .97);
    metric('healthCost', cost.toFixed(1)+' ms', cost > 1000/59.94);
    metric('healthGaps', latest.queueMs < 0 ? 'N/A' : latest.underrunMs.toFixed(1)+' ms', latest.underrunMs > 0);
    const {sourceMissingMs,outputMissingMs} = latest.profile || {};
    const advice = sourceMissingMs > 0 && latest.speed < .97
      ? (Module.sourceSize?.[3] ? 'Movie playback is behind. Check Help slow movies keep pace in Advanced.'
        : 'Simulation is behind and audio ran short. Try Performance and compare Work at 1×.')
      : outputMissingMs > 0 && !sourceMissingMs
        ? 'Browser playback ran dry. Try Extra cushion in Advanced → Performance, audio and accessibility.'
      : latest.droppedMs > 0 ? 'Audio overflow. Check the queue after returning from a background tab and test again.'
      : latest.underrunMs > 0 && latest.speed >= .97 ? 'The queue ran dry even at full speed. Close busy tabs and check the output reserve.'
      : limit === 'CPU' ? 'Simulation is falling behind. Try low-memory mode or a personal build.'
      : limit === 'Rendering' ? 'Try a lower internal resolution or turn off bilinear filtering.'
      : pressure ? 'The audio reserve is low. Check for gaps during a longer run.'
      : limit === 'Waiting' ? 'Watch the Wait value and keep this tab in front during tests.'
      : 'Repeat a test from the same save for more consistent results.';
    byId('advice').textContent = advice;
    byId('copyStats').disabled = false;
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
  byId('copyStats').onclick = async () => {
    const s = history.at(-1);
    if (!s) return;
    // Only include player settings and timing. Never copy file names, slots or input identifiers.
    const text = [
      'R4 ' + byId('release').textContent + (Module.cpuWorker ? ' · Streaming' : ' · Standard'),
      byId('sourceInfo').textContent,
      s.fps.toFixed(1) + ' FPS · ' + Math.round(s.speed*100) + '% speed',
      byId('timingKey').textContent, Module.frameSummary,
      'Audio ' + (Module.audioBackend || 'unknown') + ' · Queue ' +
        (s.queueMs < 0 ? 'N/A' : Math.round(s.queueMs)+' ms') +
        ' · Gaps ' + s.underrunMs.toFixed(1) + ' ms · Drops ' + s.droppedMs.toFixed(1) + ' ms',
      s.profile && JSON.stringify(s.profile), byId('advice').textContent
    ].filter(Boolean).join('\n');
    const field = byId('diagnostics'), status = byId('copyStatus');
    try {
      await navigator.clipboard.writeText(text);
      field.hidden = true;
      status.textContent = 'Copied';
    } catch {
      field.value = text;
      field.hidden = false;
      field.select();
      status.textContent = 'Select and copy the summary below.';
    }
  };

  // Software rasterization is charged to work, not the presentation timer.
  // A repeated save adds a useful comparison with the same scene at 1×.
  function estimate(speed, work, draw, nativeCost, raster) {
    const cost = work + draw;
    if (speed >= .97) return 'On pace';
    if (cost < 15) return 'Waiting';
    if (draw + (raster ?? 0) >= cost * .4 || (nativeCost > 0 && cost > nativeCost * 1.35)) return 'Rendering';
    return draw + (raster ?? 0) <= cost * .2 ? 'CPU' : 'Mixed';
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
    limit = estimate(s.speed, s.workMs, s.drawMs, null, rasterCost(s.workMs, s.profile));
    // Establish a same-configuration baseline before flagging a sustained decline.
    // A different scene or foreground transition starts a new baseline.
    if (streak < 30) baseline += (s.speed - baseline) / ++streak;
    else decline = s.speed < .97 && s.speed < baseline * .9 ? decline + 1 : 0;
    history.push(s);
    if (history.length > 60) history.shift();
    const tail = frameTail(history.slice(-10));
    Module.frameSummary = 'Estimate · ' + limit + (decline >= 15 ? ' · Sustained slowdown' : '') +
      (pressure ? ' · Audio pressure' : '') + (reduced.length ? ' · Effects reduced' : '') +
      (probe ? ' · Testing lower resolution' : recovery ? ' · Testing higher quality'
        : effectProbe ? ' · Testing effect cost' : recoveryCooldown ? ' · Rolled back quality'
        : cooldown ? ' · Scale cut ineffective' : '') +
      (tail ? '\n1% low ' + tail.lowFps + ' FPS · ' + tail.spikes + ' spikes · Peak ' + tail.worstMs + ' ms' : '');
    plot();
  }

  function use(profile) {
    reduced = [];
    clearTests();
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
  // Remember the best measured scale per explicitly selected workload.
  // Neither the display resolution nor the number of polygons identifies a race.
  const scene = byId('testScene'), compare = byId('compareReport');
  const previousKey = 'r4.lastRun.v1';
  const profileKey = () => configKey + (Module.cpuWorker ? '.worker' : '') +
    (scene.value === 'menu' ? '.menu' : '');
  function describe(rows) {
    return rows.map(r => {
      const title = r.scale + '×  ' + r.speed + '% speed · ' + r.fps + ' FPS · ' + r.estimate;
      const timing = r.tail ? '\n    1% low ' + r.tail.lowFps +
        (r.quality.lowPointOne == null ? '' : ' · 0.1% low ' + r.quality.lowPointOne) +
        ' · ' + r.quality.onTime + '% on time' : '';
      const sound = r.queue == null ? 'Audio unavailable' : r.queue + ' ms queued · ' +
        r.missing + ' ms gaps · ' + r.dropped + ' ms dropped';
      const reuse = r.reused && r.submittedFps != null ?
        '\n    ' + r.submittedFps + ' submitted FPS · ' + r.reused + ' frames reused' : '';
      return title + reuse + '\n    ' + sound + timing +
        '\n    ' + (r.stable ? 'Stable' : r.reasons.join(', '));
    }).join('\n\n');
  }
  function restoreOffer() {
    saved.hidden = true;
    try { offer(JSON.parse(localStorage.getItem(profileKey()))); } catch {}
  }
  scene.onchange = restoreOffer;
  restoreOffer();

  let latest;
  function compareTo(other) {
    if (!latest || !Array.isArray(other?.rows) || other.rows.length > 4 ||
        !other.rows.every(r => r && Number.isInteger(r.scale) &&
          [r.fps, r.speed, r.costMs, r.missing].every(Number.isFinite)))
      throw Error('No valid results.');
    const lines = [];
    const delta = n => (n > 0 ? '+' : '') + n.toFixed(1);
    for (const row of latest.rows) {
      const prev = other.rows.find(r => row.scale === r.scale);
      if (prev) lines.push(row.scale + '×  ' + delta(row.speed - prev.speed) + ' pp speed · ' +
        delta(row.fps - prev.fps) + ' FPS · ' + delta(row.costMs - prev.costMs) + ' ms work + draw · ' +
        delta(row.missing - prev.missing) + ' ms gaps');
    }
    const mismatch = ['flags', 'lod', 'slot', 'secondsPerScale', 'worker', 'scene', 'backend', 'outputScale']
      .some(field => other[field] !== latest[field]);
    const label = typeof other.revision === 'string' ? other.revision.slice(0,32) : 'earlier run';
    byId('compareResult').textContent = !lines.length ? 'No matching scales.' :
      'Change vs ' + label + (mismatch ? ' · Different test settings' : '') + '\n' + lines.join('\n');
  }
  compare.onchange = async () => {
    const file = compare.files[0];
    if (!file) return;
    compare.value = '';
    try {
      if (file.size > 2 * 1024 * 1024) throw Error('File too large');
      compareTo(JSON.parse(await file.text()));
    } catch { byId('compareResult').textContent = 'Choose an R4 benchmark JSON report under 2 MiB.'; }
  };
  function record(run, rows, complete) {
    const report = {revision:revision(), flags:run.flags, lod:run.lod, slot:run.slot + 1 || null,
      secondsPerScale:run.count, scene:run.scene, worker:!!Module.cpuWorker,
      backend:byId('upscale')?.value || 'off', outputScale:byId('outputScale')?.value, complete, rows};
    latest = report;
    byId('comparison').hidden = false;
    byId('compareResult').textContent = 'Load another report to compare matching scales.';
    if (complete && !Module.safeMode) {
      try {
        const previous = localStorage.getItem(previousKey);
        if (previous) compareTo(JSON.parse(previous));
      } catch {}
      try {
        // Store only the last completed summary. Raw samples stay in the tab.
        localStorage.setItem(previousKey, JSON.stringify({...report,rows:rows.map(({samples,...row})=>row)}));
      } catch {}
    }
    download.onclick = () => {
      const a = document.createElement('a');
      a.download = 'r4-benchmark.json';
      a.href = URL.createObjectURL(new Blob([JSON.stringify(report)], {type:'application/json'}));
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 5000);
    };
  }
  function finish(message) {
    const run = trial;
    if (!run) return;
    trial = null;
    previousScene = undefined;
    Module.benchmarkReplay = false;
    stop.hidden = true;
    Module.requestedScale = run.original;
    Module.videoFlags = run.flags;
    clearTests();
    settle = 5;
    const rows = run.rows;
    const pass = chooseScale(rows);
    const pick = pass?.scale;
    const profile = {scale:pick, flags:run.flags & 15, lod:run.lod};
    apply.hidden = !!message || !pass || run.stress;
    apply.textContent = pass ? 'Use ' + pick + '×' : '';
    apply.onclick = () => { if (pass) use(profile); };
    result.textContent = message || (run.stress ? (pass ? 'Stress test passed.' : 'Stress test found slowdowns or audio problems.')
      : pass ? 'Recommended scale · ' + pick + '×' : 'No stable scale. Try Performance and test again.');
    byId('testRows').textContent = describe(rows);
    download.hidden = !rows.length;
    byId('comparison').hidden = true;
    if (rows.length) record(run, rows, !message);
    if (!message && run.extended && pass && !run.stress) {
      use(profile);
      result.textContent = 'Applied ' + pick + '×';
      try {
        if (!Module.safeMode) localStorage.setItem(profileKey(), JSON.stringify(profile));
        offer(profile);
      } catch { result.textContent += ' · Browser storage unavailable'; }
    } else updateVideo();
    if (!message && pass && rows.some(r => r.stable && r.scale > pick))
      result.textContent += ' · Shorter audio queue';
  }
  function reveal() {
    showPage('video');
    box.scrollIntoView({block:'nearest'});
  }
  function request(size) {
    Module.requestedScale = size;
    Module.videoFlags = trial.stress ? trial.flags : (trial.flags & ~192) | (size > 1 && !(trial.flags & 2) ? trial.lod << 6 : 0);
    trial.size = size;
    trial.samples = [];
    trial.warm = true;
    trial.loading = trial.slot >= 0;
    stop.textContent = (trial.loading ? 'Loading save at ' : 'Testing ') + size + '× · Stop';
    if (trial.loading) loadSlot(trial.slot);
  }
  const optimize = byId('optimizeMac'), stress = byId('stressTest');
  function syncButtons() { optimize.disabled = stress.disabled = bench.disabled; }
  syncButtons();
  new MutationObserver(syncButtons).observe(bench, {attributes:true, attributeFilter:['disabled']});
  bench.onclick = () => start(extended.checked, 0);
  optimize.onclick = () => start(true, 0);
  stress.onclick = () => start(true, +byId('stressDuration').value);
  function start(full, duration) {
    if (!running() || running() !== Module.requestedScale || trial) return;
    const chosen = duration || slot.value === '' ? -1 : Number(slot.value);
    if (chosen >= 0 && (slot.disabled || !confirm('Reload slot ' + (chosen + 1) +
        ' before every scale? This replaces unsaved progress. The save itself stays unchanged.'))) return;
    const original = probe ? running() + 1 : running();
    if (effectProbe) {
      reduced.pop();
      Module.videoFlags = effectiveFlags();
    }
    clearTests();
    trial = {original, flags:duration ? Module.videoFlags : originalFlags, rows:[], slot:chosen,
             lod:Number(lod.value), scene:scene.value, stress:duration, extended:full, count:duration || (full ? 12 : 5)};
    Module.benchmarkReplay = chosen >= 0;
    stop.hidden = false;
    panel.close();
    if (chosen >= 0 || !Module.sourceSize?.[3]) request(duration ? running() : 1);
    else stop.textContent = 'Waiting for gameplay · Stop';
  };
  stop.onclick = () => { finish(warning); reveal(); };
  document.addEventListener('visibilitychange', () => {
    previousScene = undefined;
    if (trial && document.hidden) trial.warm = true;
  });
  Module.benchmarkFrame = (fps,speed,fill,missing,dropped,gap,work,draw,wait,skipped,interpreted,decode) => {
    const source = Module.sourceSize;
    const valid = !document.hidden && Number.isFinite(speed + work + draw + wait + fps + missing + dropped);
    const sample = {fps,speed,queueMs:fill,underrunMs:missing,droppedMs:dropped,maxGapMs:gap,
      workMs:work,drawMs:draw,waitMs:wait,skipped,interpreted,decodeMs:decode,
      intervals:Array.from(Module.frameIntervals || []).filter(t => t > 0 && Number.isFinite(t)),
      outputPressure:Module.audioBackend === 'worklet' && !!Module.webAudio?.pressure,
      outputTargetMs:Module.audioBackend === 'worklet' ? Module.webAudio?.targetMs : undefined,
      reused:Module.reusedFrames || 0, profile:Module.runtimeProfile && {...Module.runtimeProfile},
      p95Ms:Module.frameP95,audioRate:Module.audioRate,stretch:!!Module.stretchActive};
    // The console counts presentations including skipped uploads when
    // scanout is identical. Count confirmed reuse separately. An upload
    // itself need not imply the game drew a unique image.
    if (!trial) {
      if (valid) observe(sample, source);
      return false;
    }
    if (trial.loading) return true;
    if (!trial.size && source && !source[3] && valid) request(trial.stress ? running() : 1);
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
    const meanSpeed = sum('speed') / count;
    const workMs = sum('workMs') / count, drawMs = sum('drawMs') / count;
    const nativeCost = trial.slot >= 0 ? trial.rows[0]?.costMs : null;
    const raster = samples.map(s => rasterCost(s.workMs, s.profile)).filter(r=>r !== null);
    const rasterMs = raster.length ? raster.reduce((a,b)=>a+b,0) / raster.length : null;
    trial.rows.push({scale:size, ...scoreScale(samples,trial.extended), costMs:workMs + drawMs,
                     estimate:estimate(meanSpeed, workMs, drawMs, nativeCost, rasterMs)});
    if (!trial.stress && size < 4 && meanSpeed >= .8) request(size + 1);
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
