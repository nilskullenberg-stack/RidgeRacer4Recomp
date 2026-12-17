// Compile against the patched web-runtime/src directory with assertions enabled.
#include <assert.h>
#include <stdio.h>
#define RECOMP_AUDIO_DRC_IMPL
#include "recomp_audio_drc.h"

static int16_t input[4096], output[4096];

// Compare against the ideal 10 kHz sine at the fractional source position.
// Hold the correction fixed so this isolates resampling precision.
static double tone_error(int phases) {
    rab_config cfg;
    rab_config_defaults(&cfg);
    cfg.source_rate = 44100;
    cfg.host_rate = 48000;
    cfg.phases = phases;
    cfg.max_correction = 0;
    rab_bridge bridge;
    int result = rab_init(&bridge, &cfg);
    assert(result == 0);
    const double omega = 6.283185307179586 * 10000 / cfg.source_rate;
    double error = 0;
    for (int block = 0; block <= 20; ++block) {
        for (int k = 0; k < 1882; ++k) {
            int16_t value = (int16_t)(20000 * sin((1882 * block + k) * omega));
            input[2*k] = input[2*k+1] = value;
        }
        rab_push(&bridge, input, 1882);
        double pos = bridge.out_pos;
        rab_pull(&bridge, output, 2048);
        if (block == 20) {
            for (int k = 0; k < 2048; ++k) {
                double t = pos + k * cfg.source_rate / cfg.host_rate;
                double diff = output[2*k] - 20000 * sin(t * omega);
                error += diff * diff;
            }
        }
    }
    rab_free(&bridge);
    return sqrt(error / 2048);
}

int main(void) {
    double before = tone_error(512), after = tone_error(1024);
    printf("10 kHz RMS error in sample units %.2f -> %.2f\n", before, after);
    assert(after < before * .6);
    // Include the sustained speeds observed during movie playback.
    const int speeds[] = {41, 44, 48, 53};
    for (unsigned n = 0; n < sizeof speeds / sizeof *speeds; ++n) {
        int speed = speeds[n];
        for (int adaptive = 0; adaptive <= 1; ++adaptive) {
            rab_config cfg;
            rab_config_defaults(&cfg);
            cfg.source_rate = 44100;
            cfg.host_rate = 48000;
            cfg.phases = 1024;
            cfg.max_correction = .015;
            cfg.slew_pp_per_s = 3;
            rab_bridge bridge;
            int result = rab_init(&bridge, &cfg);
            assert(result == 0);
            bridge.elastic = adaptive;
            for (int i = 0; i < 500; ++i) {
                // Produce at full speed, then at reduced speed for 250 callbacks, then recover.
                int frames = i < 100 || i >= 350 ? 1882 : 1882 * speed / 100;
                rab_push(&bridge, input, frames);
                rab_pull(&bridge, output, 2048);
                if (i == 80) assert(bridge.playback_rate == 1.0);
                if (i == 300 && adaptive) assert(fabs(bridge.playback_rate - speed / 100.0) < .05);
            }
            printf("%d%% speed, adaptive %d, missing frames %llu\n", speed, adaptive,
                   (unsigned long long)bridge.stats.underrun_events);
            assert(bridge.playback_rate == 1.0);
            assert((bridge.stats.underrun_events == 0) == adaptive);
            rab_free(&bridge);
        }
    }
}
