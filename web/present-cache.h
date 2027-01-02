#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#ifdef __wasm_simd128__
#include <wasm_simd128.h>
#endif

// Compare the final composited scanout, including any movie bands or
// blending. No guesses based on draw counts or dirty VRAM flags.
class WebPresentCache {
    uint32_t *last = nullptr;
    size_t capacity = 0;
    unsigned width = 0, height = 0, flags = 0, cooldown = 0, repeats = 0;
    // On a changing screen, sample sixteen distributed pixels before
    // paying for the next full snapshot. These probes can only reject
    // reuse. A hit always requires a complete, bit-exact comparison.
    uint32_t probes[16] = {};
    bool moving = false;
    bool changed(const uint32_t *pixels, unsigned w, unsigned h) {
        uint32_t diff = 0;
        for (unsigned i = 0; i < 16; ++i) {
            const size_t row = (h * (2*i + 1)) >> 5;
            const size_t col = (w * (2*((i*7) & 15) + 1)) >> 5;
            const uint32_t value = pixels[row*w + col];
            diff |= probes[i] ^ value;
            probes[i] = value;
        }
        return diff != 0;
    }
    static bool equal(const uint32_t *a, const uint32_t *b, size_t count) {
#ifdef __wasm_simd128__
        while (count >= 4) {
            if (wasm_v128_any_true(wasm_v128_xor(wasm_v128_load(a), wasm_v128_load(b))))
                return false;
            a += 4;
            b += 4;
            count -= 4;
        }
#endif
        return !std::memcmp(a, b, count * sizeof(*a));
    }
public:
    void reset() { moving = false; width = cooldown = repeats = 0; }
    bool reusable(const uint32_t *pixels, unsigned w, unsigned h, unsigned mode) {
        // Cap retained memory at 5 MiB, enough for 1280x960.
        if (!w || !h || w > 1310720 / h) { reset(); return false; }
        const size_t count = w * h;
        // Bit zero is the 24-bit display flag. A movie image may last only
        // two ticks. Capture the changed tick so its very next repeat can
        // be reused. Drop any cooldown inherited from a large 3D frame.
        const bool movie = (mode & 1u) && count <= 307200;
        if (movie && moving) reset();
        if (cooldown) { --cooldown; return false; }
        if (moving) {
            if (changed(pixels, w, h)) return false;
            moving = false;
        }
        if (width == w && height == h && flags == mode) {
            if (!equal(last, pixels, count)) {
                if (movie) {
                    std::memcpy(last, pixels, count * sizeof(*last));
                    repeats = 0;
                    return false;
                }
                // Moving scene. Avoid a full copy every frame. Try again
                // after four frames on large surfaces.
                reset();
                changed(pixels, w, h);
                moving = true;
                cooldown = count > 307200 ? 4 : 0;
                return false;
            }
            // Redraw periodically for canvas capture and OS repaint requests.
            if (++repeats < 6) return true;
            repeats = 0;
            return false;
        }
        if (count > capacity) {
            void *p = std::realloc(last, count * sizeof(*last));
            if (!p) { reset(); return false; }
            last = static_cast<uint32_t *>(p);
            capacity = count;
        }
        std::memcpy(last, pixels, count * sizeof(*last));
        width = w;
        height = h;
        flags = mode;
        repeats = 0;
        return false;
    }
};
