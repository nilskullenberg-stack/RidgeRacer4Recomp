// Compile against the patched web-runtime/src directory with assertions enabled.
#include <assert.h>
#include <stdio.h>
#define RECOMP_AUDIO_DRC_IMPL
#include "recomp_audio_drc.h"

static int16_t input[4096], output[4096];

int main(void) {
    for (int adaptive = 0; adaptive <= 1; ++adaptive) {
        rab_config cfg;
        rab_config_defaults(&cfg);
        cfg.source_rate = 44100;
        cfg.host_rate = 48000;
        cfg.max_correction = .015;
        cfg.slew_pp_per_s = 3;
        rab_bridge bridge;
        int result = rab_init(&bridge, &cfg);
        assert(result == 0);
        bridge.elastic = adaptive;
        for (int i = 0; i < 500; ++i) {
            // Produce at full speed, then 44% for 250 callbacks, then recover.
            int frames = i < 100 || i >= 350 ? 1882 : 828;
            rab_push(&bridge, input, frames);
            rab_pull(&bridge, output, 2048);
            if (i == 80) assert(bridge.playback_rate == 1.0);
            if (i == 300 && adaptive) assert(bridge.playback_rate < .5);
        }
        printf("Adaptive %d, missing frames %llu\n", adaptive,
               (unsigned long long)bridge.stats.underrun_events);
        assert(bridge.playback_rate == 1.0);
        assert((bridge.stats.underrun_events == 0) == adaptive);
        rab_free(&bridge);
    }
}
