// Post-process the software scanout on a separate surface. SDL keeps ownership
// of its context, input and fallback path. No GPU resources at startup.
Module['presenter'] = (() => {
  let backend = 'off', scale = 1, engine, pending, glCanvas;
  let visible = false, redraw = false, smaller = 0;
  let source, shadow, bytes, width, height, stride, packed = false;
  const settings = new Float32Array(4);
  const totals = {frames: 0, skipped: 0, bytes: 0};

  // Both backends use the same filter. Estimate the edge tangent from a
  // luma cross, interpolate along it, then sharpen within local color bounds.
  // The source is SDL ARGB8888 (BGRA bytes on wasm32). Ignore mask alpha.
  function filter(wgsl) {
    const f = wgsl ? 'let' : 'float', v2 = wgsl ? 'let' : 'vec2', v3 = wgsl ? 'let' : 'vec3';
    const pair = wgsl ? 'vec2f' : 'vec2', rgb = wgsl ? 'vec3f' : 'vec3';
    return `
      ${v3} c = readColor(uv);
      ${v3} l = readColor(uv - ${pair}(stepUV.x, 0.0));
      ${v3} r = readColor(uv + ${pair}(stepUV.x, 0.0));
      ${v3} t = readColor(uv - ${pair}(0.0, stepUV.y));
      ${v3} b = readColor(uv + ${pair}(0.0, stepUV.y));
      ${v3} lum = ${rgb}(0.2126, 0.7152, 0.0722);
      ${v2} grad = ${pair}(dot(r-l, lum), dot(b-t, lum));
      ${f} edge = length(grad);
      ${v2} along = ${pair}(-grad.y, grad.x) / max(edge, 0.001);
      ${v2} shift = along * stepUV * (0.36 + 0.36 * opts.y);
      ${v3} nearEdge = (readColor(uv + shift) + readColor(uv - shift)) * 0.5;
      ${v3} base = mix(c, nearEdge, smoothstep(0.06, 0.5, edge) * (0.32 + 0.36 * opts.y));
      ${v3} lo = min(c, min(min(l,r), min(t,b)));
      ${v3} hi = max(c, max(max(l,r), max(t,b)));
      ${f} gain = opts.x * (1.0 - 0.75 * dot(hi-lo, lum));
      ${v3} sharp = clamp(base + gain * (c - (l+r+t+b) * 0.25), lo, hi);
      ${f} noise = fract(52.982 * fract(dot(pixel, ${pair}(0.06711056, 0.00583715))));
      ${v3} color = sharp + ${rgb}((noise - 0.5) * opts.z / 255.0);
    `;
  }

  function overlay() {
    if (Module.workerOutput) return Module.workerOutput;
    const canvas = document.createElement('canvas');
    canvas.hidden = true;
    canvas.setAttribute('aria-hidden', 'true');
    canvas.style.pointerEvents = 'none';
    Module.canvas.after(canvas);
    return canvas;
  }

  function webgl() {
    if (!glCanvas) {
      glCanvas = overlay();
      glCanvas.addEventListener('webglcontextlost', event => {
        event.preventDefault();
        if (engine?.canvas === glCanvas) release();
      });
      glCanvas.addEventListener('webglcontextrestored', () => {
        if (backend !== 'off' && !engine && !pending) startGL();
      });
    }
    const canvas = glCanvas;
    const gl = canvas.getContext('webgl2', {alpha:false, antialias:false, depth:false});
    if (!gl || gl.isContextLost()) return;
    const program = gl.createProgram();
    function attach(type, code) {
      const shader = gl.createShader(type);
      gl.shaderSource(shader, '#version 300 es\n' + code);
      gl.compileShader(shader);
      gl.attachShader(program, shader);
      gl.deleteShader(shader);
    }
    attach(gl.VERTEX_SHADER, `
      out vec2 coord;
      void main() {
        vec2 p = vec2(gl_VertexID == 1 ? 2.0 : 0.0, gl_VertexID == 2 ? 2.0 : 0.0);
        coord = vec2(p.x, 1.0-p.y);
        gl_Position = vec4(p*2.0-1.0, 0.0, 1.0);
      }`);
    attach(gl.FRAGMENT_SHADER, `
      precision highp float;
      uniform sampler2D frame;
      uniform vec4 opts;
      in vec2 coord;
      out vec4 result;
      vec3 readColor(vec2 uv) { return textureLod(frame, uv, 0.0).bgr; }
      void main() {
        vec2 stepUV = 1.0 / vec2(textureSize(frame, 0));
        vec2 pixel = gl_FragCoord.xy;
        vec2 uv = vec2(coord.x, (coord.y - 0.5)/opts.w + 0.5);
        if (uv.y < 0.0 || uv.y > 1.0) { result = vec4(0.0,0.0,0.0,1.0); return; }
        ${filter(false)}
        result = vec4(color, 1.0);
      }`);
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
      const error = gl.getProgramInfoLog(program);
      gl.deleteProgram(program);
      throw Error(error);
    }
    gl.useProgram(program);
    gl.disable(gl.DITHER);
    const opts = gl.getUniformLocation(program, 'opts');
    const texture = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    return {
      canvas, name: 'webgl2',
      resize() {
        gl.pixelStorei(gl.UNPACK_ROW_LENGTH, stride);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
        if (gl.getError() !== gl.NO_ERROR) throw Error('Cannot allocate scanout texture');
      },
      upload(x, y, w, h) {
        gl.texSubImage2D(gl.TEXTURE_2D, 0, x, y, w, h, gl.RGBA, gl.UNSIGNED_BYTE,
                         bytes, (y * stride + x) * 4);
      },
      draw() {
        gl.viewport(0, 0, canvas.width, canvas.height);
        gl.uniform4fv(opts, settings);
        gl.drawArrays(gl.TRIANGLES, 0, 3);
      },
      dispose() {
        gl.deleteTexture(texture);
        gl.useProgram(null);
        gl.deleteProgram(program);
        canvas.width = canvas.height = 1;
      }
    };
  }

  async function webgpu(token) {
    const adapter = await navigator.gpu.requestAdapter();
    if (pending !== token || !adapter) return;
    const device = await adapter.requestDevice();
    if (pending !== token) { device.destroy(); return; }
    const canvas = overlay();
    const context = canvas.getContext('webgpu');
    const format = navigator.gpu.getPreferredCanvasFormat();
    function dispose() {
      context?.unconfigure();
      canvas.remove();
      device.destroy();
    }
    try {
      const shader = device.createShaderModule({code: `
        @group(0) @binding(0) var frame: texture_2d<f32>;
        @group(0) @binding(1) var linearSampler: sampler;
        @group(0) @binding(2) var<uniform> opts: vec4f;
        struct Vertex {
          @builtin(position) pos: vec4f,
          @location(0) coord: vec2f
        }
        @vertex fn vs(@builtin(vertex_index) i: u32) -> Vertex {
          let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
          return Vertex(vec4f(p*2.0-1.0, 0.0, 1.0), vec2f(p.x, 1.0-p.y));
        }
        fn readColor(uv: vec2f) -> vec3f {
          return textureSampleLevel(frame, linearSampler, uv, 0.0).bgr;
        }
        @fragment fn fs(input: Vertex) -> @location(0) vec4f {
          let stepUV = vec2f(1.0) / vec2f(textureDimensions(frame));
          let pixel = input.pos.xy;
          let uv = vec2f(input.coord.x, (input.coord.y-0.5)/opts.w+0.5);
          if (uv.y < 0.0 || uv.y > 1.0) { return vec4f(0.0,0.0,0.0,1.0); }
          ${filter(true)}
          return vec4f(color,1.0);
        }`});
      const pipeline = await device.createRenderPipelineAsync({
        layout: 'auto', vertex: {module:shader, entryPoint:'vs'},
        fragment: {module:shader, entryPoint:'fs', targets:[{format}]}
      });
      if (pending !== token) { dispose(); return; }
      context.configure({device, format, alphaMode:'opaque'});
      const sampler = device.createSampler({minFilter:'linear', magFilter:'linear'});
      const uniform = device.createBuffer({size:16, usage:GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST});
      let texture, group;
      function recover() {
        if (engine?.canvas !== canvas) return;
        release();
        startGL();
      }
      device.lost.then(recover);
      device.addEventListener('uncapturederror', recover);
      return {
        canvas, name:'webgpu', dispose,
        resize() {
          texture?.destroy();
          texture = device.createTexture({size:[width,height], format:'rgba8unorm',
            usage:GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST});
          group = device.createBindGroup({layout:pipeline.getBindGroupLayout(0), entries:[
            {binding:0, resource:texture.createView()}, {binding:1, resource:sampler},
            {binding:2, resource:{buffer:uniform}}
          ]});
        },
        upload(x, y, w, h) {
          device.queue.writeTexture({texture, origin:[x,y]}, bytes,
            {offset:(y*stride+x)*4, bytesPerRow:stride*4}, [w,h]);
        },
        draw() {
          device.queue.writeBuffer(uniform, 0, settings);
          const encoder = device.createCommandEncoder();
          const pass = encoder.beginRenderPass({colorAttachments:[{
            view:context.getCurrentTexture().createView(), loadOp:'clear', storeOp:'store'
          }]});
          pass.setPipeline(pipeline);
          pass.setBindGroup(0, group);
          pass.draw(3);
          pass.end();
          device.queue.submit([encoder.finish()]);
        }
      };
    } catch (error) {
      dispose();
      throw error;
    }
  }

  function fallback() {
    if (visible) {
      if (Module.workerOutput) postMessage({type:'r4.surface', visible:false});
      else engine.canvas.hidden = true;
    }
    visible = false;
    return false;
  }

  function release() {
    fallback();
    pending = undefined;
    engine?.dispose();
    if (packed) Module['_web_scanout_changes'](0, 0, 0, 0);
    packed = false;
    source = bytes = shadow = engine = undefined;
    smaller = 0;
  }

  function startGL() {
    try { engine = webgl(); }
    catch (error) { console.warn('WebGL2 unavailable, using SDL', error); }
  }

  function configure(options) {
    scale = Math.max(1, Math.min(4, Number(options.scale) || 1));
    settings[0] = Math.max(0, Math.min(1, Number(options.sharp) || 0));
    settings[1] = options.aa ? 1 : 0;
    settings[2] = options.dither ? 1 : 0;
    redraw = true;
    if (backend !== options.backend) {
      release();
      backend = options.backend;
      if (backend === 'webgpu' && navigator.gpu) {
        const token = pending = {};
        webgpu(token).catch(error => console.warn('WebGPU unavailable', error)).then(result => {
          if (token !== pending) return result?.dispose();
          pending = undefined;
          if (result) engine = result;
          else startGL();
        });
      } else if (backend === 'webgpu' || backend === 'webgl2') startGL();
    }
    if (engine && !Module.workerOutput) engine.canvas.style.filter = Module.canvas.style.filter;
  }

  // Compare exact packed pixels. Find the first and last changed rows,
  // tightening horizontal bounds only while a clean margin remains. Motion
  // reaching both edges needs just one comparison per end plus a bulk copy.
  function update(first) {
    const src = source, prev = shadow, pitch = stride, w = width;
    let x = 0, y = 0, right = w, bottom = height;
    if (!first) {
      // Skip equal groups of four, then find the exact pixel in the
      // remaining group. Bitwise OR catches every bit, including alpha.
      function leftEdge(start, end) {
        let i = start;
        for (; i+3 < end; i+=4) {
          if ((src[i]^prev[i]) | (src[i+1]^prev[i+1]) |
              (src[i+2]^prev[i+2]) | (src[i+3]^prev[i+3])) break;
        }
        while (i < end && src[i] === prev[i]) ++i;
        return i - start;
      }
      function rightEdge(start, end) {
        let i = end;
        for (; i-4 >= start; i-=4) {
          if ((src[i-1]^prev[i-1]) | (src[i-2]^prev[i-2]) |
              (src[i-3]^prev[i-3]) | (src[i-4]^prev[i-4])) break;
        }
        while (i > start && src[i-1] === prev[i-1]) --i;
        return end - i;
      }
      while (y < height && (x = leftEdge(y*pitch, y*pitch+w)) === w) ++y;
      if (y === height) return false;
      while (bottom > y) {
        const start = (bottom-1)*pitch;
        right = w - rightEdge(start, start+w);
        if (right) break;
        --bottom;
      }
      // Seed both edges from the outer rows before scanning the interior.
      // Two opposite corners can already prove the entire frame is dirty.
      if (bottom > y + 1) {
        const last = (bottom-1)*pitch;
        x = leftEdge(last, last+x);
        right = w - rightEdge(y*pitch+right, y*pitch+w);
        for (let row = y+1; row < bottom-1 && (x || right < w); ++row) {
          const start = row*pitch;
          if (x) x = leftEdge(start, start+x);
          if (right < w) right = w - rightEdge(start+right, start+w);
        }
      }
    }
    if ((right-x)*2 < w && w >= 640) {
      for (let row = y; row < bottom; ++row) {
        const start = row*pitch;
        prev.set(src.subarray(start+x, start+right), start+x);
      }
    } else {
      const start = y*pitch;
      prev.set(src.subarray(start, (bottom-1)*pitch+w), start);
    }
    return upload(x, y, right-x, bottom-y);
  }

  function upload(x, y, w, h) {
    if (!w) return false;
    engine.upload(x, y, w, h);
    totals.bytes += w * h * 4;
    return true;
  }

  function present(heap, ptr, w, h, pitch, activeScale, pin43 = false) {
    if (!engine) return false;
    if (w < 1 || h < 1 || activeScale < 1 || pitch < w*4 || ((ptr | pitch) & 3) ||
        ptr < 0 || ptr + (h-1)*pitch + w*4 > heap.byteLength) return fallback();
    try {
      const canvas = engine.canvas;
      const diff = Module['_web_scanout_changes'];
      const resize = !bytes || width !== w || height !== h || stride !== pitch/4;
      // The original JS path remains available for personal builds, padded
      // frames and surfaces above the 5 MiB Wasm snapshot limit.
      let rect = 0;
      if (diff && heap === Module['HEAPU8'] && ptr && pitch === w*4 && w*h <= 1310720) {
        rect = diff(ptr, w, h, resize || !packed) >>> 2;
        heap = Module['HEAPU8']; // realloc may have grown Wasm memory
      }
      const first = resize || packed !== !!rect;
      if (first) {
        if (packed && !rect) diff(0, 0, 0, 0);
        packed = !!rect;
        width = w;
        height = h;
        stride = pitch/4;
        if (packed) {
          shadow = source = undefined;
        } else {
          if (!shadow || shadow.length < stride*h) shadow = new Uint32Array(stride*h);
          bytes = new Uint8Array(shadow.buffer);
        }
        if (resize) engine.resize();
      }
      if (packed) {
        if (first || bytes.buffer !== heap.buffer || bytes.byteOffset !== heap.byteOffset+ptr)
          bytes = new Uint8Array(heap.buffer, heap.byteOffset+ptr, w*h*4);
      } else if (first || source.buffer !== heap.buffer || source.byteOffset !== heap.byteOffset+ptr) {
        source = new Uint32Array(heap.buffer, heap.byteOffset+ptr, (h-1)*stride+w);
      }
      const out = Math.max(scale, activeScale);
      const small = w <= 320*activeScale && h <= 240*activeScale;
      const target = Math.round((small ? 80 : 160) * out) * 4;
      if (target >= canvas.width) smaller = 0;
      if (!visible || target > canvas.width || (target < canvas.width && ++smaller >= 8)) {
        if (canvas.width !== target) canvas.width = target;
        if (canvas.height !== target*3/4) canvas.height = target*3/4;
        smaller = 0;
        redraw = true;
      }
      const band = pin43 ? Math.fround(Math.min(1, h/(240*activeScale))) : 1;
      const words = Module['HEAPU32'];
      const changed = packed ? upload(words[rect], words[rect+1], words[rect+2], words[rect+3])
                             : update(first);
      if (!changed && visible && !redraw && settings[3] === band) {
        ++totals.skipped;
        return true;
      }
      settings[3] = band;
      engine.draw();
      ++totals.frames;
      if (!visible) {
        if (Module.workerOutput) postMessage({type:'r4.surface', visible:true});
        else {
          canvas.style.filter = Module.canvas.style.filter;
          canvas.hidden = false;
        }
        visible = true;
      }
      redraw = false;
      return true;
    } catch (error) {
      console.warn('GPU presentation failed, falling back', error);
      const retry = engine.name === 'webgpu';
      release();
      if (retry) startGL();
      return false;
    }
  }

  function captureCanvas() {
    if (!visible) return Module.canvas;
    // A stream needs a new draw even on a static title screen.
    redraw = true;
    return engine.canvas;
  }

  function status() {
    const canvas = visible ? engine.canvas : Module.canvas;
    return {...totals, simd:visible && packed, backend:visible ? engine.name : 'sdl', width:canvas.width, height:canvas.height};
  }
  return {configure, present, fallback, status, captureCanvas};
})();
