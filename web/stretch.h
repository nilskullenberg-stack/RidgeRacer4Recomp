// Short waveform-similarity overlap-add for the browser's 2048-frame stereo callback.
// Match both channels at one offset. Carry the final overlap into the next
// pull to avoid a forced splice to an unrelated phase at buffer boundaries.
#pragma once
#include <stdint.h>
#include <string.h>

static void web_fade(int16_t *dst, const int16_t *a, const int16_t *b) {
    for (int i = 0; i < 256; ++i) {
        int mix = (i >> 1) + 1;
        dst[i] = (int16_t)((a[i]*(128-mix) + b[i]*mix)/128);
    }
}

static void web_stretch(int16_t *out, const int16_t *in, int count, int16_t *tail, int carry) {
    enum { hop = 512, fade = 128, search = 112 };
    if (carry) memcpy(out, tail, 2 * fade * sizeof(*in));
    else memcpy(out, in, (hop + fade) * 2 * sizeof(*in));
    for (int k = carry ? 0 : 1; k <= 3; ++k) {
        int16_t *dst = out + k * hop * 2;
        int best = 0;
        {
            // Search outwards, preferring the expected position on ties.
            const int center = k * (count - hop - fade) / 3;
            uint64_t lowest = UINT64_MAX;
            for (int j = 0; j <= search*2; ++j) {
                int pos = center + ((j & 1) ? -(j+1)/2 : j/2);
                if (pos < 0 || pos + hop + fade > count) continue;
                const int16_t *src = in + 2*pos;
                uint64_t error = 0;
                // Each squared difference fits unsigned 32 bits. Widen
                // before adding so opposite full-scale peaks stay exact.
                for (int i = 0; i < 2*fade; i += 8) {
                    uint32_t l = (uint32_t)(dst[i] - src[i]);
                    uint32_t r = (uint32_t)(dst[i+1] - src[i+1]);
                    error += (uint64_t)(l*l) + (r*r);
                    if (error >= lowest) break;
                }
                if (error < lowest) {
                    lowest = error;
                    best = pos;
                    if (error == 0) break;
                }
            }
        }
        const int16_t *src = in + 2*best;
        web_fade(dst, dst, src);
        // For interior hops the next overlap is contiguous with the body.
        int body = k == 3 ? hop - fade : hop;
        memcpy(dst + 2*fade, src + 2*fade, 2*body*sizeof(*src));
        if (k == 3) memcpy(tail, src + 2*hop, 2*fade*sizeof(*src));
    }
}
