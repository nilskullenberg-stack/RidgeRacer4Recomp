// One observation per reporting interval. Device clocks and the NTSC target
// stay fixed. Only the interpreted CPU's extra wait changes during playback.
#pragma once
#include <stdint.h>

struct WebMovieTiming {
    unsigned slow = 0, fast = 0, missed = 0;
    uint32_t previous = 0;
    unsigned commands = 0, quietTicks = 0;
    double reference = 0;
    bool limited = false;

    void reset(uint32_t count) {
        *this = WebMovieTiming{};
        previous = count;
    }

    // Decoder commands are a progress signal, not a count of unique frames.
    // A quiet decoder must never leave a static screen in extended assist.
    void tick(unsigned &wait, uint32_t count) {
        const uint32_t delta = count - previous;
        previous = count;
        commands += delta;
        if (delta) quietTicks = 0;
        else if (wait > 3 && ++quietTicks >= 18) {
            wait = 3;
            limited = true;
            slow = fast = 0;
        }
    }

    void report(unsigned &wait, unsigned ticks, double speed, double work,
                double draw, double instructions) {
        const double rate = ticks ? double(commands) / ticks : 0;
        commands = 0;
        // Keep a reference from before the extended adjustment. If decoding
        // loses sustained throughput, fall back for the rest of this movie.
        if (wait > 3) {
            missed = rate < reference * 0.60 ? missed + 1 : 0;
            if (missed >= 2) {
                wait = 3;
                limited = true;
                slow = fast = 0;
                return;
            }
        } else {
            reference = rate;
            missed = 0;
        }
        const bool decoding = rate > 0 && !limited;
        // Fewer instructions fit at higher waits. Keep the original load
        // threshold through +3. Above it still require a busy interpreter.
        const bool behind = speed < 0.94 && work > 11 &&
                            instructions > (wait > 3 ? 45000 : 60000);
        slow = behind ? slow + 1 : 0;
        fast = speed > 0.985 && work + draw < (wait > 3 ? 12 : 9) ? fast + 1 : 0;
        const unsigned ceiling = decoding ? 8 : 3;
        if (slow >= 2 && wait < ceiling) {
            // Severe sustained overload can take two steps, but always
            // measure +3 before allowing fewer guest instructions.
            unsigned step = decoding && speed < 0.75 ? 2 : 1;
            if (wait == 2 || wait + step > ceiling) step = 1;
            wait += step;
            slow = fast = 0;
        } else if (fast >= 5 && wait) {
            --wait;
            slow = fast = 0;
        }
    }
};
