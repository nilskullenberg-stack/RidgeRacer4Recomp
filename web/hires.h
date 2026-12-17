// Fast paths for the software renderer's high-resolution mirror. Its texture
// source is native VRAM, so mirror writes cannot affect later texture reads.
#pragma once

// Compute the three fixed-point slopes once per triangle. The skipped
// horizontal edges of flat-top and flat-bottom triangles have zero height.
typedef struct {
    int64_t top, mid, full_step, upper_step, lower_step;
} WebEdges;

static inline WebEdges web_edges(int x0, int y0, int x1, int y1, int x2, int y2) {
    WebEdges e = {
        psx_edge_fp(x0), psx_edge_fp(x1),
        psx_edge_step(x2-x0, y2-y0),
        y1 > y0 ? psx_edge_step(x1-x0, y1-y0) : 0,
        y2 > y1 ? psx_edge_step(x2-x1, y2-y1) : 0
    };
    return e;
}

static inline void web_edge_pair(WebEdges e, int y0, int y1, int y, int *a, int *b) {
    *a = psx_edge_unfp(e.top + e.full_step * (y-y0));
    *b = psx_edge_unfp(y < y1 ? e.top + e.upper_step * (y-y0)
                               : e.mid + e.lower_step * (y-y1));
}

// For nearest filtering, apply modulation once per source texel. Mask tests
// and blending still use each individual destination subpixel.
static inline void web_sprite_block(uint16_t *dst, int pitch, int w, int h, uint16_t texel) {
    if (!texel) return;
    const int blend = g_semi_trans_enabled && (texel & 0x8000);
    const uint16_t mask = g_mask_set_bit ? 0x8000 : 0;
    uint16_t p = web_modulate(texel, g_mod_r, g_mod_g, g_mod_b, g_raw_texture);
    if (blend || g_mask_check_bit) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                uint16_t *d = dst + y*pitch + x;
                if (g_mask_check_bit && (*d & 0x8000)) continue;
                *d = (blend ? blend_pixels(*d, p, g_semi_trans_mode) : p) | mask;
            }
        }
        return;
    }
    p |= mask;
    if (w == 4) {
        uint64_t block = (uint64_t)p * UINT64_C(0x0001000100010001);
        for (int y = 0; y < h; ++y) memcpy(dst+y*pitch, &block, sizeof(block));
    } else if (w == 2 || w == 3) {
        for (int y = 0; y < h; ++y) {
            dst[y*pitch] = dst[y*pitch+1] = p;
            if (w == 3) dst[y*pitch+2] = p;
        }
    } else {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) dst[y*pitch+x] = p;
    }
}

// Find the first destination coordinate that maps to the next source
// texel. The scalar rasterizer truncates signed delta*pos/extent toward
// zero, so reversed UVs have exactly the same run lengths as forward UVs.
static inline int web_texel_run(int pos, int extent, int delta, int *offset) {
    if (!delta) {
        *offset = 0;
        return extent - pos;
    }
    int step = abs(delta);
    int64_t texel = (int64_t)pos * step / extent;
    *offset = delta < 0 ? -(int)texel : (int)texel;
    return (int)(((texel+1)*extent + step-1) / step) - pos;
}

static void web_scaled_sprite(const RTarget *t, int x, int y, int w, int h,
                              int u, int v, int du, int dv,
                              uint16_t cx, uint16_t cy, uint16_t page) {
    const int left = max_i(x, t->cx1), right = min_i(x+w, t->cx2+1);
    const int top = max_i(y, t->cy1), bottom = min_i(y+h, t->cy2+1);
    if (left >= right || top >= bottom) return;
    // The clipped U runs repeat for every row. Compute the divisions once
    // per sprite, in bounded batches even for UV spans larger than a page.
    // Only mirror writes may be reordered, as the texture lives in VRAM.
    struct { int u, width; } runs[256];
    for (int px = left; px < right;) {
        const int start = px;
        int count = 0;
        while (px < right && count < 256) {
            int tx;
            int cols = min_i(right-px, web_texel_run(px-x, w, du, &tx));
            runs[count].u = (u+tx)&255;
            runs[count++].width = cols;
            px += cols;
        }
        for (int py = top; py < bottom;) {
            int ty;
            int rows = min_i(bottom-py, web_texel_run(py-y, h, dv, &ty));
            uint16_t *dst = t->buf + py*t->w + start;
            for (int i = 0; i < count; ++i) {
                uint16_t p = texel_fetch(runs[i].u, (v+ty)&255, page, cx, cy);
                web_sprite_block(dst, t->w, runs[i].width, rows, p);
                dst += runs[i].width;
            }
            py += rows;
        }
    }
}

#ifdef __wasm_simd128__
#include <wasm_simd128.h>

typedef float WebFloat4 __attribute__((vector_size(16)));
typedef int WebInt4 __attribute__((vector_size(16)));

static inline WebFloat4 web_span_fraction(int start, int span) {
    // Preserve the reference division and truncation at texel boundaries.
    WebFloat4 positions = (WebFloat4){0, 1, 2, 3} + (float)start;
    return positions / (float)span;
}

static inline WebInt4 web_trunc(WebFloat4 value) {
    return (WebInt4)wasm_i32x4_trunc_sat_f32x4((v128_t)value);
}

static inline WebInt4 web_channel(WebInt4 c) {
    return (WebInt4)wasm_i32x4_min((v128_t)c, wasm_i32x4_splat(31));
}

static inline void web_store4(uint16_t *dst, WebInt4 pixels) {
    v128_t words = wasm_u16x8_narrow_i32x4((v128_t)pixels, wasm_i32x4_splat(0));
    wasm_v128_store64_lane(dst, words, 0);
}

// Gouraud spans truncate the delta before adding the left endpoint.
static inline int web_gouraud_span(uint16_t *line, int x, int end, int xa, int span,
                                   int ra, int ga, int ba, int rb, int gb, int bb) {
    for (; x+4 <= end; x += 4) {
        WebFloat4 t = web_span_fraction(x-xa, span);
        WebInt4 r = ra + web_trunc((float)(rb-ra) * t);
        WebInt4 g = ga + web_trunc((float)(gb-ga) * t);
        WebInt4 b = ba + web_trunc((float)(bb-ba) * t);
        web_store4(line+x, r | (g << 5) | (b << 10) | (g_mask_set_bit ? 0x8000 : 0));
    }
    return x;
}

static inline WebInt4 web_gather(const uint16_t *p, WebInt4 offsets) {
    return (WebInt4){p[offsets[0]], p[offsets[1]], p[offsets[2]], p[offsets[3]]};
}

static inline WebInt4 web_texels(WebInt4 u, WebInt4 v, uint16_t page, uint16_t cx, uint16_t cy) {
    u = (u & ~(g_tw_mask_x * 8)) | ((g_tw_off_x & g_tw_mask_x) * 8);
    v = (v & ~(g_tw_mask_y * 8)) | ((g_tw_off_y & g_tw_mask_y) * 8);
    const int base = (page & 15) * 64, depth = (page >> 7) & 3;
    WebInt4 row = (v | ((page & 16) << 4)) << 10;
    if (depth >= 2) return web_gather(g_vram, row | ((u + base) & 1023));
    WebInt4 column = depth ? u >> 1 : u >> 2;
    WebInt4 words = web_gather(g_vram, row | ((column + base) & 1023));
    WebInt4 index = depth ? (words >> ((u & 1) << 3)) & 255
                          : (words >> ((u & 3) << 2)) & 15;
    return web_gather(g_vram + ((cy & 511) << 10), (index + (int)cx) & 1023);
}

// WebAssembly has no gather instruction. Interpolate coordinates in parallel,
// fetch each palette/direct texel, then modulate and pack four lanes together.
static inline int web_texture_span(const uint16_t *hd, uint16_t *line, int x, int end, int xa, int span,
                                   float ua, float va, float ub, float vb,
                                   uint16_t page, uint16_t cx, uint16_t cy, int raw,
                                   float ra, float ga, float ba, float rb, float gb, float bb) {
    const int neutral = raw || (ra == 16 && ga == 16 && ba == 16 &&
                                rb == 16 && gb == 16 && bb == 16);
    for (; x+4 <= end; x += 4) {
        WebFloat4 t = web_span_fraction(x-xa, span);
        WebFloat4 fu = ua + (ub-ua)*t, fv = va + (vb-va)*t;
        WebInt4 tex;
        if (hd) {
            WebInt4 offsets = ((web_trunc(fv*2) & 511) << 9) | (web_trunc(fu*2) & 511);
            tex = web_gather(hd, offsets);
        } else {
            tex = web_texels(web_trunc(fu) & 255, web_trunc(fv) & 255, page, cx, cy);
        }
        WebInt4 pixel = tex & 0x7fff;
        if (!neutral) {
            WebInt4 r = web_trunc(ra + (rb-ra)*t);
            WebInt4 g = web_trunc(ga + (gb-ga)*t);
            WebInt4 b = web_trunc(ba + (bb-ba)*t);
            pixel = web_channel(((tex & 31) * r) >> 4)
                  | (web_channel((((tex >> 5) & 31) * g) >> 4) << 5)
                  | (web_channel((((tex >> 10) & 31) * b) >> 4) << 10);
        }
        if (g_mask_set_bit) pixel |= 0x8000;
        // A zero texel leaves the old destination (including its mask) intact.
        v128_t old = wasm_u32x4_extend_low_u16x8(wasm_v128_load64_zero(line+x));
        web_store4(line+x, (WebInt4)wasm_v128_bitselect(old, (v128_t)pixel, (v128_t)(tex == 0)));
    }
    return x;
}

// Expand eight RGB555 pixels in parallel. Pair blue and green in one lane,
// then interleave BG and RA for SDL's little-endian ARGB8888 texture.
static inline void web_scanout8(uint32_t *dst, const uint16_t *src) {
    typedef unsigned short Words __attribute__((vector_size(16)));
    Words p = (Words)wasm_v128_load(src);
    Words bg = ((p & 0x7c00) >> 7) | ((p & 0x03e0) << 6);
    bg |= (bg >> 5) & 0x0707;
    Words r = (p & 31) << 3;
    Words ra = r | (r >> 5) | 0xff00;
    wasm_v128_store(dst, wasm_i16x8_shuffle(bg, ra, 0,8,1,9,2,10,3,11));
    wasm_v128_store(dst+4, wasm_i16x8_shuffle(bg, ra, 4,12,5,13,6,14,7,15));
}
#endif
