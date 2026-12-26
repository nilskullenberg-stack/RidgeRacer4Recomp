// Feed a continuous stereo tone through the real browser rate controller.
#include <assert.h>
#include <stdio.h>
#include <math.h>
#define RECOMP_AUDIO_DRC_IMPL
#include "recomp_audio_drc.h"

static double test(int hz, int speed, int keep, int host) {
    rab_config cfg;
    rab_config_defaults(&cfg);
    cfg.source_rate = 44100;
    cfg.host_rate = host;
    cfg.target_ms = 120;  // Worklet mode has its own output ring.
    cfg.phases = 1024;
    cfg.max_correction = .015;
    cfg.slew_pp_per_s = 3;
    rab_bridge b;
    int ok = rab_init(&b, &cfg);
    assert(!ok);
    b.elastic = 1;
    b.preserve_pitch = keep;
    int16_t in[4096], out[4096];
    int pos = 0, prev = 0, crossings = 0;
    for (int block = 0; block < 400; ++block) {
        int count = (int)(2048 * cfg.source_rate/host *
            (block < 80 || block >= 300 ? 1 : speed*.01) + .5);
        for (int i = 0; i < count; ++i) {
            in[2*i] = (int16_t)(16000*sin(6.283185307179586*hz*pos++/cfg.source_rate));
            in[2*i+1] = -in[2*i];
        }
        rab_push(&b, in, count);
        rab_pull(&b, out, 2048);
        for (int i = 0; i < 2048; ++i) {
            int v = out[2*i];
            assert(abs(v + out[2*i+1]) <= 1);
            if (block >= 150 && block < 300 && prev <= 0 && v > 0) ++crossings;
            prev = v;
        }
    }
    assert(b.stats.pulled_frames == 400u*2048);
    assert(!b.stats.underrun_events && b.playback_rate == 1.0);
    rab_free(&b);
    return crossings * (double)host / (150*2048);
}

int main(void) {
    // Sweep all accepted source lengths with exact allocations for ASan.
    int16_t block[4096], tail[256] = {0};
    for (int n = 640; n < 2048; ++n) {
        int16_t *input = malloc(n*2*sizeof(*input));
        assert(input);
        for (int j = 0; j < n; ++j) {
            input[2*j] = (int16_t)((j*379 + n*411) % 64000 - 32000);
            input[2*j+1] = -input[2*j];
        }
        web_stretch(block, input, n, tail, n & 1);
        for (int j = 0; j < 4096; j += 2) assert(block[j] == -block[j+1]);
        free(input);
    }
    int speeds[] = {41, 53, 70, 85, 100};
    for (int host = 44100; host <= 48000; host += 3900) {
        for (int i = 0; i < 5; ++i) {
            int speed = speeds[i];
            double slow = test(440, speed, 0, host);
            double pitch = test(440, speed, 1, host);
            printf("%d Hz host, %d%% speed, 440 Hz input: %.1f Hz -> %.1f Hz\n",host,speed,slow,pitch);
            assert(fabs(pitch-440) < 1);
            if (speed == 100) assert(slow == pitch);
        }
    }
}
