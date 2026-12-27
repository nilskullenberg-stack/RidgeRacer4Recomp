// node web/test-sink.js [previous-audio.js]
// Exercise the actual processor without a browser audio device.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {performance} = require('node:perf_hooks');

function load(file) {
  const source = fs.readFileSync(file, 'utf8').split('const processor = `')[1].split('`;')[0];
  const Processor = new Function('AudioWorkletProcessor', 'registerProcessor',
    source + '\nreturn StereoSink;')(class { port = {postMessage() {}}; }, () => {});
  return new Processor();
}

function verify(sink) {
  // Independent FIFO with the original per-frame gain rule. Vary callback
  // sizes so neither producer nor consumer always ends on a ring boundary.
  let seed = 42, gain = 0, used = 0, missed = 0, dropped = 0;
  const random = n => ((seed = (Math.imul(seed,1664525)+1013904223) >>> 0) >>> 8) % n;
  const fifo = [], reports = [];
  let returned = 0;
  sink.port.postMessage = (report, transfer) => {
    if (transfer) {
      assert.equal(transfer, report[3]);
      for (const buffer of transfer) {
        assert.equal(buffer.byteLength, 8192);
        ++returned;
      }
    }
    reports.push(report.slice(0,3));
  };
  for (let step = 0; step < 4096; ++step) {
    if (step % 300 < 90 && step % 5 === 0) {
      const data = new Int16Array((step % 10 ? 2048 : 4095) * 2);
      for (let i=0; i<data.length; ++i) data[i] = random(65536) - 32768;
      sink.port.onmessage({data});
      fifo.push(...data);
      if (fifo.length > 65536) {
        dropped += (fifo.length - 65536) / 2;
        fifo.splice(0, fifo.length - 65536);
      }
    }
    const count = [128, 128, 64, 257, 512][random(5)];
    const left = new Float32Array(count), right = new Float32Array(count);
    assert(sink.process([], [[left, right]]));
    const n = Math.min(count, fifo.length / 2);
    for (let i = 0; i < count; ++i) {
      if (i < n) gain = Math.min(128, gain + 1, fifo.length / 2 - i - 1);
      const factor = gain / (128 * 32768);
      assert.equal(left[i], i < n ? fifo[i*2] * factor : 0);
      assert.equal(right[i], i < n ? fifo[i*2+1] * factor : 0);
    }
    fifo.splice(0, n * 2);
    used += n;
    missed += count - n;
    if (used + missed >= 512 || n < count && used) {
      assert.deepEqual(reports.shift(), [used, missed, dropped]);
      used = missed = dropped = 0;
    }
    assert.equal(reports.length, 0);
    assert.equal(sink.fill, fifo.length / 2);
    assert.equal(sink.gain, gain);
  }
  assert(returned > 0);
}

const current = __dirname + '/audio.js';
verify(load(current));
console.log('4,096 stereo callbacks, fades, overflow and queue reports passed.');

if (process.argv[2]) {
  const sinks = [load(process.argv[2]), load(current)];
  const data = new Int16Array(4096).fill(12345);
  const output = [[new Float32Array(128), new Float32Array(128)]];
  const times = [[], []];
  for (const sink of sinks) sink.port.onmessage({data});
  for (let pass = 0; pass < 12; ++pass) {
    for (const i of [pass % 2, 1 - pass % 2]) {
      const sink = sinks[i], start = performance.now();
      for (let block = 0; block < 2048; ++block) {
        sink.port.onmessage({data});
        for (let j = 0; j < 16; ++j) sink.process([], output);
      }
      if (pass >= 3) times[i].push(performance.now() - start);
      assert.equal(output[0][0][127], 12345 / 32768);
    }
  }
  console.log('Median ms per 32,768 callbacks (previous, current)',
    ...times.map(t => t.sort((a,b) => a-b)[4].toFixed(2)));
}
