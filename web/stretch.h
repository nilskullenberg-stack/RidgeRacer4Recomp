// Short waveform-similarity overlap-add for SDL's 2048-frame stereo callback.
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
            double lowest = 1e30;
            for (int j = 0; j <= search*2; ++j) {
                int pos = center + ((j & 1) ? -(j+1)/2 : j/2);
                if (pos < 0 || pos + hop + fade > count) continue;
                const int16_t *src = in + 2*pos;
                double error = 0;
                for (int i = 0; i < 2*fade; i += 8) {
                    double l = dst[i] - src[i], r = dst[i+1] - src[i+1];
                    error += l*l + r*r;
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
        memcpy(dst + 2*fade, src + 2*fade, 2*(hop-fade)*sizeof(*src));
        memcpy(k == 3 ? tail : dst + 2*hop, src + 2*hop, 2*fade*sizeof(*src));
    }
}
