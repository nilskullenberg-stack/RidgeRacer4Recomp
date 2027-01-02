// em++ -O3 -msimd128 web/test-present-cache.cpp -o /tmp/cache.js && node /tmp/cache.js
#include "present-cache.h"
#include <initializer_list>
#include <cassert>
#include <cstdio>

int main() {
    static WebPresentCache cache;
    static uint32_t screen[1280 * 960];
    for (unsigned w : {1u, 3u, 4u, 7u, 320u, 1280u}) {
        const unsigned h = w == 1280 ? 960 : 3;
        auto hit = [&]() { return cache.reusable(screen, w, h, 0); };
        cache.reset();
        assert(!hit());
        for (int i = 0; i < 5; ++i) assert(hit());
        assert(!hit()); // periodic capture refresh
        assert(hit());
        for (unsigned pos : {0u, w*h / 2, w*h - 1}) {
            screen[pos] ^= 1;
            assert(!hit());
            for (int i = 0; i < (w*h > 307200 ? 5 : 1); ++i) assert(!hit());
            assert(hit());
        }
        assert(!cache.reusable(screen, w, h, 1));
        assert(!hit());
        assert(!cache.reusable(screen, w, h-1, 0));
        assert(!hit());
    }
    cache.reset();
    std::memset(screen, 0, sizeof(screen));
    auto movie = [&]() { return cache.reusable(screen, 320, 240, 0); };
    for (int i = 0; i < 120; ++i) {
        ++screen[(240 / 32) * 320 + 320 / 32];
        assert(!movie());
    }
    assert(!movie()); // capture the first stable frame
    assert(movie());
    ++screen[0]; // change outside the probes
    assert(!movie());
    assert(!cache.reusable(screen, 640, 480, 2));
    assert(!movie()); // samples changed with dimensions, recapture now
    assert(!movie());
    assert(movie());
    assert(!cache.reusable(screen, 2560, 1920, 0));
    for (unsigned duration : {1u, 2u, 3u, 4u}) {
        cache.reset();
        // Enter movie mode during the cooldown of a moving 4x frame.
        assert(!cache.reusable(screen, 1280, 960, 32));
        ++screen[0];
        assert(!cache.reusable(screen, 1280, 960, 32));
        unsigned hits = 0;
        for (unsigned tick = 0; tick < 120; ++tick) {
            const bool repeat = tick % duration != 0;
            if (!repeat) ++screen[(tick * 991u) % (320 * 240)];
            const bool reused = cache.reusable(screen, 320, 240, 9);
            assert(reused == repeat);
            hits += reused;
        }
        printf("%u ticks per movie image, %u of 120 uploads avoided.\n", duration, hits);
        assert(!cache.reusable(screen, 320, 240, 8));
    }
    puts("Scanout equality, changes, invalidation, size cap and repaint passed.");
}
