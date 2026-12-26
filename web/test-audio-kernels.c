// emcc -O3 -msimd128 -Ibuild/web/web-runtime/src -Ipsxrecomp/runtime/include \
//   -Ipsxrecomp/runtime/src web/test-audio-kernels.c -o /tmp/audio.js && node /tmp/audio.js
// Include the actual static functions, letting dead code elimination discard
// the rest of the emulator.
#include <assert.h>
#include "spu.c"
#include "cdrom.c"

static uint32_t rng = 9;
static uint32_t next_random(void) {
    rng = 1664525u * rng + 1013904223u;
    return rng;
}

static void test_mix(void) {
    for (int block = 0; block < 2000; block++) {
        v128_t buses = wasm_i32x4_splat(0);
        int32_t reference[4] = {0};
        for (int i = 0; i < 24; i++) {
            int16_t s = i ? (int16_t)next_random() : -32768;
            int16_t l = i ? (int16_t)next_random() : -32768;
            int16_t r = i ? (int16_t)next_random() : 32767;
            int send = next_random() >> 31;
            buses = web_voice_mix(buses, s, l, r, send);
            reference[0] += (s * l) >> 15;
            reference[1] += (s * r) >> 15;
            if (send) {
                reference[2] += (s * l) >> 15;
                reference[3] += (s * r) >> 15;
            }
        }
        assert(!memcmp(reference, &buses, sizeof(reference)));
    }
}

static void test_xa(int stereo) {
    uint8_t data[XA_SOUND_GROUPS * 128];
    int16_t native[XA_NATIVE_FRAMES * 2], output[XA_MAX_44100_FRAMES * 2];
    int32_t history[2][2] = {{0}};
    xa_reset_decode();
    for (int trial = 0; trial < 12; ++trial) {
        for (unsigned i = 0; i < sizeof(data); i++) data[i] = next_random() >> 24;
        int frames = stereo ? xa_decode_sector_4bit_stereo(data, native)
                            : xa_decode_sector_4bit_mono(data, native);
        assert(frames == XA_NATIVE_FRAMES / (1 + stereo));
        // Decode by sound unit, independent of the interleaved inner loop.
        for (int g = 0; g < XA_SOUND_GROUPS; g++) {
            const uint8_t *group = data + g*128;
            for (int u = 0; u < 8; u++) {
                const int a[] = {0,60,115,98}, b[] = {0,0,-52,-55};
                int channel = u & stereo, hdr = group[4+u], filter = hdr / 16 % 4;
                int shift = 12 - (hdr & 15);
                int32_t *h = history[channel];
                for (int i = 0; i < 28; ++i) {
                    int v = group[16 + 4*i + u/2] >> (4*(u%2)) & 15;
                    if (v >= 8) v -= 16;
                    int expected = clamp16_cd(v * (1 << (shift < 0 ? 0 : shift)) +
                        ((h[0]*a[filter] + h[1]*b[filter] + 32) >> 6));
                    int pos = ((8*g + u) / (1 + stereo) * 28 + i) * 2;
                    assert(native[pos + channel] == expected);
                    if (!stereo) assert(native[pos+1] == expected);
                    h[1] = h[0];
                    h[0] = expected;
                }
            }
        }
        for (int rate = 18900; rate <= 37800; rate *= 2) {
            int count = xa_resample_to_44100(native, frames, rate, output, XA_MAX_44100_FRAMES);
            assert(count == frames * 44100 / rate);
            for (int f = 0; f < count; ++f) {
                int pos = (f * rate) / 44100;
                int next = pos + (pos + 1 < frames);
                for (int c = 0; c < 2; ++c) {
                    int x = native[2*pos+c], y = native[2*next+c];
                    int64_t phase = (f * rate) % 44100;
                    assert(output[2*f+c] == x + (y-x)*phase/44100);
                }
            }
        }
    }
}

int main(void) {
    test_mix();
    test_xa(0);
    test_xa(1);
    puts("SPU SIMD mix and stereo/mono XA decoding and resampling passed");
}
