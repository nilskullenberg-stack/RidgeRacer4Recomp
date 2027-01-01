// node web/test-dirty-rect.js [--bench [previous-presenter.js]] [--wasm path/to/diff.js]
// Exercise the actual presenter, substituting a recording GPU for the driver.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {performance} = require('node:perf_hooks');

function harness(file, native = null) {
  const code = fs.readFileSync(file, 'utf8').replace('  function present(heap,',
    '  engine = fake; fake.pixels = () => bytes;\n  function present(heap,');
  const Module = native || {};
  Module.canvas = {style:{}};
  const fake = {
    canvas:{style:{}}, resize() {}, draw() {},
    upload(x,y,w,h) { this.rect = [x,y,w,h]; }
  };
  new Function('Module', 'fake', code)(Module, fake);
  const draw = (data, w, h, pitch) => {
    fake.rect = null;
    const offset = native ? data.byteOffset : 0;
    assert(Module.presenter.present(native ? native.HEAPU8 : data, offset, w, h, pitch*4, 1));
    return fake.rect;
  };
  draw.pixels = fake.pixels;
  draw.simd = () => Module.presenter.status().simd;
  return draw;
}

function check(draw, alloc = size => new Uint32Array(size)) {
  let state = 42;
  const random = n => ((state = (Math.imul(state,1664525)+1013904223) >>> 0) >>> 8) % n;
  for (const pad of [3, 0]) for (const w of [1,2,3,4,5,7,8,13,16,17,640,1281]) {
    const h = 31, pitch = w+pad;
    const data = alloc(pitch*(h-1)+w);
    data.fill(0);
    const bytes = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    assert.deepEqual(draw(bytes,w,h,pitch),[0,0,w,h]);
    for (let i=0; i<100; ++i) {
      let l=w, r=-1, t=h, b=-1;
      if (pad) data[w] ^= 1; // padding is never displayed
      for (let k=random(15); k>0; --k) {
        const x=random(w), y=random(h);
        data[y*pitch+x] = 0x80000000 + i;
        l=Math.min(x,l); r=Math.max(x,r);
        t=Math.min(y,t); b=Math.max(y,b);
      }
      assert.deepEqual(draw(bytes,w,h,pitch), r<0 ? null : [l,t,r-l+1,b-t+1]);
      assert.equal(draw(bytes,w,h,pitch), null);
    }
  }
}

function measure(draws, alloc = size => new Uint32Array(size)) {
  const w=1280, h=960, data=alloc(w*h), last=data.length-1;
  const bytes = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
  const cases = {static:[], center:[last>>1], corners:[0,last],
    diagonal:[w-1,last-w+1], strip:[50,last-w+50], edges:[50,last-50],
    rows:Array.from({length:h},(_,i)=>i*w+(i*79)%w)};
  for (const [name,indices] of Object.entries(cases)) {
    const times = draws.map(()=>[]);
    for (let pass=0;pass<9;++pass) {
      for (let j=0;j<draws.length;++j) {
        const i=(j+pass)%draws.length, draw=draws[i];
        draw(bytes,w,h,w);
        const start=performance.now();
        for(let frame=0;frame<32;++frame) {
          for (const pixel of indices) data[pixel] ^= 1;
          draw(bytes,w,h,w);
        }
        if(pass>=2) times[i].push((performance.now()-start)/32);
      }
    }
    console.log(name, ...times.map(t=>t.sort((a,b)=>a-b)[3].toFixed(3)), 'ms');
  }
}

const current = harness(__dirname+'/presenter.js');
check(current);
console.log('Changed rectangles and duplicate frames passed.');
const args = process.argv.slice(2);
const nativeIndex = args.indexOf('--wasm');
const draws = [current];
let alloc;
if (nativeIndex !== -1) {
  const file = args.splice(nativeIndex, 2)[1];
  const mod = require(require('node:path').resolve(file))();
  const offset = mod._malloc(6 * 1024 * 1024);
  assert(offset > 0);
  alloc = size => new Uint32Array(mod.HEAPU8.buffer, offset, size);
  const diff = mod._web_scanout_changes;
  let calls = 0;
  mod._web_scanout_changes = (...values) => { if (values[0]) ++calls; return diff(...values); };
  const native = harness(__dirname+'/presenter.js', mod);
  check(native, alloc);
  assert.equal(calls, 12*201);
  // Force memory growth without changing the address or the visible pixels.
  const before = mod.HEAPU8.buffer;
  const extra = mod._malloc(before.byteLength);
  assert(extra && before !== mod.HEAPU8.buffer);
  const frame = alloc(1281 * 31);
  frame[17] ^= 1;
  assert.deepEqual(native(frame,1281,31,1281), [17,0,1,1]);
  assert.equal(native(frame,1281,31,1281), null);
  // A page flip can change only the pointer. The upload must see the
  // current page even after an identical frame was suppressed.
  const alternate = new Uint32Array(mod.HEAPU8.buffer, extra, frame.length);
  alternate.set(frame);
  assert.equal(native(alternate,1281,31,1281), null);
  alternate[1284] ^= 1;
  assert.deepEqual(native(alternate,1281,31,1281), [3,1,1,1]);
  assert.equal(native.pixels().byteOffset, extra);
  assert.equal(native.pixels().byteLength, alternate.byteLength);
  assert.equal(native.pixels().buffer, mod.HEAPU8.buffer);
  assert.deepEqual(native(frame,1281,31,1281), [3,1,1,1]);
  assert.equal(native.pixels().byteOffset, offset);
  mod._free(extra);
  // The oversize fallback and return to packed mode require full uploads.
  const limit = alloc(1280*1024);
  assert.deepEqual(native(limit,1280,1024,1280), [0,0,1280,1024]);
  assert.equal(native.simd(), true);
  limit[limit.length-1] ^= 1;
  assert.deepEqual(native(limit,1280,1024,1280), [1279,1023,1,1]);
  const large = alloc(1400*1000);
  assert.deepEqual(native(large,1400,1000,1400), [0,0,1400,1000]);
  assert.equal(native.simd(), false);
  assert.deepEqual(native(frame,1281,31,1281), [0,0,1281,31]);
  assert.equal(native.simd(), true);
  // A missing allocation also needs a full refresh at the same dimensions.
  mod._web_scanout_changes = ptr => ptr ? 0 : diff(0,0,0,0);
  assert.deepEqual(native(frame,1281,31,1281), [0,0,1281,31]);
  assert.equal(native.simd(), false);
  assert.equal(native(frame,1281,31,1281), null);
  mod._web_scanout_changes = diff;
  assert.deepEqual(native(frame,1281,31,1281), [0,0,1281,31]);
  assert.equal(native.simd(), true);
  draws.push(native);
  console.log('Wasm packed frames, tails, memory growth and fallback passed.');
}
if (args[0]==='--bench') measure([...args.slice(1).map(file => harness(file)), ...draws], alloc);
