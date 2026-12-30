#include <cassert>
#include <initializer_list>
#include <cstdio>
#include "movie-timing.h"

int main() {
    WebMovieTiming timing;
    unsigned wait = 0;
    uint32_t serial = UINT32_MAX - 3;
    auto reset = [&] { timing.reset(serial); wait = 0; };
    auto sample = [&](double speed, double work, unsigned period = 4, double instructions = 114692) {
        for (unsigned i = 0; i < 36; ++i) {
            if (period && i % period == 0) ++serial;
            timing.tick(wait, serial);
        }
        timing.report(wait, 36, speed, work, 0.9, instructions);
    };
    reset();
    // One bad sample, slow presentation alone and a low guest instruction
    // count must not activate assist. Decoder counter wraps in this test.
    sample(0.57, 28);
    assert(wait == 0 && timing.reference == 0.25);
    sample(1, 10);
    for (int i=0; i<6; ++i) sample(0.57, 8);
    for (int i=0; i<6; ++i) sample(0.57, 28, 4, 2000);
    assert(wait == 0);

    // No MDEC commands, as in the original busy loop benchmark.
    for (int i=0; i<15; ++i) sample(0.57, 28, 0);
    assert(wait == 3);
    for (int i=0; i<10; ++i) sample(0.57, 28, 4, 57000);
    assert(wait == 3);
    // Sustained overload at the old ceiling with continued movie progress.
    for (unsigned target : {5u, 7u, 8u}) {
        sample(0.57, 28);
        sample(0.57, 28);
        assert(wait == target);
    }
    for (int i=0; i<6; ++i) sample(0.57, 28);
    assert(wait == 8);
    for (int i=0; i<4; ++i) sample(1, 8);
    assert(wait == 8);
    sample(1, 8);
    assert(wait == 7);

    // Protect a falling decoder cadence, ignoring one transient.
    sample(0.57, 28, 12);
    assert(!timing.limited);
    sample(1, 14);
    sample(0.57, 28, 12);
    assert(!timing.limited);
    sample(0.57, 28, 12);
    assert(wait == 3 && timing.limited);
    for (int i=0; i<8; ++i) sample(0.57, 28);
    assert(wait == 3);

    reset();
    assert(!timing.limited && timing.commands == 0 && timing.reference == 0);
    for (int i=0; i<6; ++i) sample(0.57, 28);
    assert(wait == 5);
    timing.tick(wait, ++serial);
    for (int i=0; i<17; ++i) timing.tick(wait, serial);
    assert(wait == 5);
    timing.tick(wait, serial);
    assert(wait == 3 && timing.limited);
    reset();
    for (int i=0; i<16; ++i) sample(1.0, 6);
    assert(wait == 0 && !timing.limited);
    puts("Movie timing, progress protection, recovery and reset passed.");
}
