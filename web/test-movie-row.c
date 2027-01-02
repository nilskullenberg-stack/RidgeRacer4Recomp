// Build: emcc -O3 -msimd128 web/test-movie-row.c -o /tmp/test-movie-row.js
// Correctness and a small Node microbenchmark for the RGB24 row helper.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <emscripten/emscripten.h>
#include "movie-row.h"

enum { WORDS = 1024, MAX_PIXELS = 1024, LOOPS = 24000 };
static uint16_t row[WORDS];
static uint32_t fast_out[MAX_PIXELS + 2], ref_out[MAX_PIXELS + 2];
static volatile uint32_t sink;

static void original(const uint16_t *src, unsigned base, uint32_t *out,
                     unsigned count, unsigned valid) {
    unsigned x;
    for (x = 0; x < valid; ++x) {
        unsigned byte_x = base + x * 3u;
        unsigned bx1 = byte_x + 1u, bx2 = byte_x + 2u;
        uint32_t hw0 = src[byte_x >> 1], hw1 = src[bx1 >> 1], hw2 = src[bx2 >> 1];
        uint8_t r = (byte_x & 1u) ? (uint8_t)(hw0 >> 8) : (uint8_t)hw0;
        uint8_t g = (bx1 & 1u) ? (uint8_t)(hw1 >> 8) : (uint8_t)hw1;
        uint8_t b = (bx2 & 1u) ? (uint8_t)(hw2 >> 8) : (uint8_t)hw2;
        out[x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    }
    for (; x < count; ++x) out[x] = 0xFF000000u;
}

static unsigned clamp_valid(unsigned base, unsigned count) {
    unsigned n = base <= 2045u ? (2045u - base) / 3u + 1u : 0u;
    return n < count ? n : count;
}

int main(void) {
    for (unsigned i = 0; i < WORDS; ++i) row[i] = (uint16_t)(i * 40503u + 0x3197u);
    for (unsigned base = 0; base <= 2046; base += 2) {
        for (unsigned count = 0; count <= MAX_PIXELS; ++count) {
            unsigned valid = clamp_valid(base, count);
            for (unsigned i = 0; i < MAX_PIXELS + 2; ++i) fast_out[i] = ref_out[i] = 0x12345678u;
            original(row, base, ref_out, valid, valid);
            web_movie_row(row, base, fast_out, valid);
            for (unsigned i = 0; i < valid; ++i) if (fast_out[i] != ref_out[i]) {
                printf("mismatch base=%u count=%u pixel=%u\n", base, count, i); return 1;
            }
            if (fast_out[valid] != 0x12345678u || fast_out[MAX_PIXELS + 1] != 0x12345678u) {
                printf("sentinel overwritten base=%u count=%u valid=%u\n", base, count, valid); return 1;
            }
        }
    }
    puts("correctness: all even bases, counts 0..1024, and sentinels passed");
    // Use process CPU time to limit interference from host scheduling.
    for (unsigned width = 320; width <= 640; width *= 2) {
        const unsigned base = 14;
        for (int pass = 0; pass < 10; ++pass) {
            double elapsed[2];
            for (int trial = 0; trial < 2; ++trial) {
                int simd = (trial + pass) & 1;
                double start = EM_ASM_DOUBLE({ return process.cpuUsage().user; });
                for (unsigned n = 0; n < LOOPS; ++n) {
                    if (simd) web_movie_row(row, base, fast_out, width);
                    else original(row, base, fast_out, width, width);
                    sink += fast_out[n % width];
                }
                elapsed[simd] = EM_ASM_DOUBLE({ return process.cpuUsage().user; }) - start;
            }
            if (pass >= 2)
                printf("%u pixels, scalar %.3f and SIMD %.3f us/row\n",
                       width, elapsed[0]/LOOPS, elapsed[1]/LOOPS);
        }
    }
    return 0;
}
