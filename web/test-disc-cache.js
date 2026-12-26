// node web/test-disc-cache.js [previous-worker-bridge.js]
// Measure cached sector reads only. No FileReader or storage timing is implied.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const {performance} = require('node:perf_hooks');

const sector = 2352, sectors = 1024, reads = 100 * sectors;
const disc = new Uint8Array(sectors * sector);
for (let i = 0; i < disc.length; ++i) disc[i] = i % 251;

function harness(file) {
  const reader = class { readAsArrayBuffer(input) { return input; } };
  // The bridge ends with an open block for the remaining pre-JS fragments.
  const code = fs.readFileSync(file, 'utf8').split('function connectSdlAudio')[0];
  const install = new Function('FileReaderSync', code + '\nreturn installDisc;')(reader);
  const node = {stream_ops:{}};
  const FS = {mkdirTree(){}, create() { return node; }};
  const track = {name:'test', size:disc.length, slice:(a,b) => disc.slice(a,b).buffer};
  const stats = install(FS, [track], new Map());
  const read = node.stream_ops.read;
  const tmp = new Uint8Array(sector);
  return () => {
    let sum = 0;
    const start = performance.now();
    for (let i = 0; i < reads; ++i) {
      const size = read(null, tmp, 0, sector, (i % sectors) * sector);
      sum += tmp[i % sector] + size;
    }
    return {ms:performance.now()-start, sum, stats};
  };
}

let expected = 0;
for (let i = 0; i < reads; ++i)
  expected += disc[(i % sectors) * sector + i % sector] + sector;
const files = [...process.argv.slice(2), __dirname + '/worker-bridge.js'];
const runs = files.map(harness);
const times = runs.map(() => []);
for (let pass = 0; pass < 9; ++pass) {
  for (let j = 0; j < runs.length; ++j) {
    const i = (pass + j) % runs.length;
    const {ms, sum, stats} = runs[i]();
    assert.equal(sum, expected);
    assert.equal(stats.bytes, disc.length);
    assert.equal(stats.cached, disc.length);
    assert.equal(stats.hits + stats.reads, (pass + 1) * reads);
    if (pass >= 2) times[i].push(ms);
  }
}
times.forEach((t,i) => console.log(files[i], t.sort((a,b) => a-b)[3].toFixed(2), 'ms per', reads, 'reads'));
