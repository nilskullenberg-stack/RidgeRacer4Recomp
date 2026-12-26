// node web/test-dirty-rect.js [--bench] [previous-presenter.js]
// Exercise the actual presenter, substituting a recording GPU for the driver.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {performance} = require('node:perf_hooks');

function harness(file) {
  const code = fs.readFileSync(file, 'utf8').replace('  function present(heap,',
    '  engine = fake;\n  function present(heap,');
  const Module = {canvas:{style:{}}};
  const fake = {
    canvas:{style:{}}, resize() {}, draw() {},
    upload(x,y,w,h) { this.rect = [x,y,w,h]; }
  };
  new Function('Module', 'fake', code)(Module, fake);
  return (data, w, h, pitch) => {
    fake.rect = null;
    assert(Module.presenter.present(data, 0, w, h, pitch*4, 1));
    return fake.rect;
  };
}

function check(draw) {
  let state = 42;
  const random = n => ((state = (Math.imul(state,1664525)+1013904223) >>> 0) >>> 8) % n;
  for (const w of [1,2,3,4,5,7,8,13,640,1281]) {
    const h = 31, pitch = w+3;
    const data = new Uint32Array(pitch*(h-1)+w);
    const bytes = new Uint8Array(data.buffer);
    assert.deepEqual(draw(bytes,w,h,pitch),[0,0,w,h]);
    for (let i=0; i<100; ++i) {
      let l=w, r=-1, t=h, b=-1;
      data[w] ^= 1; // padding is never displayed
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

function measure(draws) {
  const w=1280, h=960, data=new Uint32Array(w*h), last=data.length-1;
  const bytes = new Uint8Array(data.buffer);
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
if (process.argv[2]==='--bench') measure([...process.argv.slice(3).map(harness),current]);
