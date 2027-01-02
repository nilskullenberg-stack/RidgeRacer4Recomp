#pragma once
#include <stdint.h>
#include <wasm_simd128.h>

// Wasm is little-endian. Expand 16 RGB triples into four BGRA vectors.
// Each group consumes exactly 48 bytes, including at the end of a VRAM row.
static inline void web_movie_row(const uint16_t *row, unsigned base,
                                 uint32_t *out, unsigned valid) {
    const uint8_t *p = (const uint8_t *)row + base;
    const v128_t alpha = wasm_i32x4_splat(-16777216);
    for (; valid >= 16; valid -= 16, p += 48, out += 16) {
        v128_t a = wasm_v128_load(p);
        v128_t b = wasm_v128_load(p + 16);
        v128_t c = wasm_v128_load(p + 32);
        v128_t x = wasm_i8x16_shuffle(a,a, 2,1,0,0, 5,4,3,3, 8,7,6,6, 11,10,9,9);
        v128_t y = wasm_i8x16_shuffle(a,b, 14,13,12,12, 17,16,15,15, 20,19,18,18, 23,22,21,21);
        v128_t z = wasm_i8x16_shuffle(b,c, 10,9,8,8, 13,12,11,11, 16,15,14,14, 19,18,17,17);
        v128_t w = wasm_i8x16_shuffle(c,c, 6,5,4,4, 9,8,7,7, 12,11,10,10, 15,14,13,13);
        wasm_v128_store(out,      wasm_v128_or(x, alpha));
        wasm_v128_store(out + 4,  wasm_v128_or(y, alpha));
        wasm_v128_store(out + 8,  wasm_v128_or(z, alpha));
        wasm_v128_store(out + 12, wasm_v128_or(w, alpha));
    }
    for (; valid; --valid, p += 3)
        *out++ = 0xff000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
}
