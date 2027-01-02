var Module = globalThis.Module || {};
// Wasm owns the SPU, rate controller, volume ramp and pitch correction. The
// audio thread owns this output ring. Only finished stereo blocks cross the
// port, so neither cross-origin isolation nor re-entry into Wasm is needed.
Module['webAudio'] = (() => {
  const processor = `
    class StereoSink extends AudioWorkletProcessor {
      constructor() {
        super();
        this.ring = new Int16Array(32768 * 2);
        this.read = this.fill = this.gain = 0;
        this.used = this.missed = this.dropped = 0;
        this.started = false;
        this.returned = [];
        this.port.onmessage = ({data}) => {
          const n = data.length / 2;
          const excess = Math.max(0, this.fill + n - 32768);
          this.read = (this.read + excess) & 32767;
          this.fill -= excess;
          this.dropped += excess;
          const offset = ((this.read + this.fill) & 32767) * 2;
          const first = Math.min(data.length, this.ring.length - offset);
          if (first === data.length) this.ring.set(data, offset);
          else {
            this.ring.set(data.subarray(0, first), offset);
            this.ring.set(data.subarray(first));
          }
          this.fill += n;
          // Send bounded batches back with the next acknowledgement. The
          // worklet has copied these samples into its own ring by now.
          if (data.byteLength === 8192 && data.buffer.byteLength === 8192 &&
              this.returned.length < 8) this.returned.push(data.buffer);
          this.started = true;
        };
      }
      process(inputs, outputs) {
        if (!this.started) return true;
        const left = outputs[0][0], right = outputs[0][1];
        const n = Math.min(this.fill, left.length);
        // A full gain block with at least 128 frames in reserve needs
        // no fade. Standard 128-frame callbacks rarely straddle the ring.
        const ring = this.ring, start = this.read;
        if (this.gain === 128 && this.fill - n >= 128 && start + n <= 32768) {
          const scale = 1 / 32768;
          for (let i = 0, j = start * 2; i < n; ++i, j += 2) {
            left[i] = ring[j] * scale;
            right[i] = ring[j + 1] * scale;
          }
        } else {
          // Fade the last 128 frames before starvation and ramp back on
          // refill. Web Audio zeroes the unwritten part of each output.
          let gain = this.gain;
          for (let i = 0; i < n; ++i) {
            gain = Math.min(128, gain + 1, this.fill - i - 1);
            const scale = gain / (128 * 32768);
            const j = ((start + i) & 32767) * 2;
            left[i] = ring[j] * scale;
            right[i] = ring[j + 1] * scale;
          }
          this.gain = gain;
        }
        this.read = (start + n) & 32767;
        this.fill -= n;
        this.used += n;
        this.missed += left.length - n;
        // Batch acknowledgements and include partial blocks on starvation.
        if (this.used + this.missed >= 512 || n < left.length && this.used) {
          const report = [this.used, this.missed, this.dropped];
          if (this.returned.length) {
            report.push(this.returned);
            this.port.postMessage(report, this.returned);
            this.returned.length = 0;
          } else this.port.postMessage(report);
          this.used = this.missed = this.dropped = 0;
        }
        return true;
      }
    }
    registerProcessor('stereo-sink', StereoSink);
  `;
  let context, node, queued = 0, missing = 0, dropped = 0;
  const pool = [];
  let last = 0, elapsed = 0, peak = 0;
  function resetCadence() {
    last = elapsed = peak = 0;
  }
  const worker = typeof importScripts === 'function';
  const enabled = !worker && typeof AudioWorkletNode !== 'undefined' && typeof AudioContext !== 'undefined' &&
    new URLSearchParams(location.search).get('audio') !== 'sdl';
  Module['audioBackend'] = 'SDL';

  // The disc picker supplies the first user activation. Resume also handles
  // browsers requiring another gesture after an interruption.
  function unlock() {
    try {
      context ??= new AudioContext({latencyHint: 'interactive'});
      if (!document.hidden && context.state !== 'running') context.resume().catch(() => {});
    } catch (_) { /* open() can still fall back to SDL */ }
  }
  function visibility() {
    resetCadence();
    if (document.hidden) context.suspend().catch(() => {});
    else unlock();
  }
  const gestures = ['pointerdown', 'keydown', 'touchend'];
  if (enabled) for (const event of gestures) document.addEventListener(event, unlock, true);

  return {
    targetMs: 56, pressure: false, recycled: 0,
    deviceMs() {
      if (!Number.isFinite(context?.outputLatency)) return null;
      return 1000 * (context.outputLatency + (context.baseLatency || 0));
    },
    listen() {
      node.port.onmessage = ({data: [used, lost, overflow, buffers]}) => {
        if (buffers) for (const buffer of buffers) {
          if (pool.length < 8 && buffer.byteLength === 8192) pool.push(buffer);
        }
        queued -= used + overflow;
        missing += lost;
        dropped += overflow;
        if (lost) {
          this.pressure = true;
          this.targetMs = Math.min(120, this.targetMs + 8);
          elapsed = peak = 0;
        }
      };
    },
    // A worker cannot create AudioContext. Open on the page and transfer
    // the worklet's MessagePort so steady-state PCM bypasses the UI.
    attachWorker(emulator) {
      emulator.addEventListener('message', async ({data}) => {
        if (!data?.audioOpen) return;
        const rate = await this.open();
        if (rate) {
          const port = node.port;
          port.onmessage = null;
          context.onstatechange = () => emulator.postMessage({audioState: context.state});
          emulator.postMessage({audioReady: rate, audioState: context.state, port}, [port]);
        } else emulator.postMessage({audioReady: 0});
      });
    },
    async open() {
      if (worker) return new Promise(resolve => {
        self.addEventListener('message', ({data}) => {
          if (data?.audioReady !== undefined) {
            if (data.audioReady) {
              context = {sampleRate: data.audioReady, state: data.audioState};
              node = {port: data.port};
              this.listen();
              Module['audioBackend'] = 'worklet';
            }
            resolve(data.audioReady);
          } else if (data?.audioState && context) {
            context.state = data.audioState;
            resetCadence();
          }
        });
        self.postMessage({audioOpen: true});
      });
      if (!enabled) return 0;
      unlock();
      let url;
      try {
        if (!context?.audioWorklet) throw new Error('AudioWorklet unavailable');
        url = URL.createObjectURL(new Blob([processor], {type: 'text/javascript'}));
        await context.audioWorklet.addModule(url);
        node = new AudioWorkletNode(context, 'stereo-sink', {
          numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2]
        });
        this.listen();
        context.onstatechange = resetCadence;
        navigator.mediaDevices?.addEventListener?.('devicechange', () => {
          resetCadence();
          this.targetMs = Math.max(56, this.targetMs);
          unlock();
        });
        node.connect(context.destination);
        document.addEventListener('visibilitychange', visibility);
        Module['audioBackend'] = 'worklet';
        return context.sampleRate;
      } catch (error) {
        console.warn('AudioWorklet startup failed, using SDL', error);
        for (const event of gestures) document.removeEventListener(event, unlock, true);
        if (context) context.close().catch(() => {});
        return 0;
      } finally {
        if (url) URL.revokeObjectURL(url);
      }
    },
    queueMs() { return node ? queued * 1000 / context.sampleRate : 0; },
    takeMissing() { const n = missing; missing = 0; return n; },
    takeDropped() { const n = dropped; dropped = 0; return n; },
    request() {
      if (document.hidden || context.state !== 'running') return 0;
      const now = performance.now(), gap = last ? now - last : 0;
      last = now;
      // Track the worst gap per two-second window. Occasional missed
      // VBlanks must not pin the reserve at a much older stall's peak.
      const reserve = Module.audioReserve;
      const floor = reserve === 18 || reserve === 72 ? reserve : 28;
      const need = Math.min(120, Math.max(floor, gap + (gap > 30 ? 20 : 10)));
      peak = Math.max(peak, need);
      this.targetMs = Math.max(this.targetMs, need);
      elapsed += gap;
      if (elapsed >= 2000) {
        this.targetMs = Math.max(peak, this.targetMs - 16);
        elapsed = peak = 0;
      }
      const fill = this.queueMs();
      this.pressure = fill < Math.max(15, gap);
      // Bound each refill to two normal blocks (~85 ms) and scale the
      // budget for devices running at 96 or 192 kHz.
      const budget = 2 * Math.ceil(context.sampleRate / 48000);
      const blocks = Math.ceil((this.targetMs - fill) * context.sampleRate / (2048 * 1000));
      return Math.min(budget, Math.max(0, blocks));
    },
    push(samples) {
      const reuse = samples.length === 4096 && pool.pop();
      const packet = reuse ? new Int16Array(reuse) : new Int16Array(samples.length);
      if (reuse) ++this.recycled;
      packet.set(samples);
      queued += packet.length / 2;
      node.port.postMessage(packet, [packet.buffer]);
    }
  };
})();
