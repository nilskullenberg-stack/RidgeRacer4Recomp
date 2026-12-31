// Fast paths for the software renderer's high-resolution mirror. Its texture
// source is native VRAM, so mirror writes cannot affect later texture reads.
#pragma once

static inline int web_hd_offset(float u, float v, int mip) {
    if (mip) return (((int)v & 255) << 8) | ((int)u & 255);
    return (((int)(v*2) & 511) << 9) | ((int)(u*2) & 511);
}

// Reject before edge setup or HD page generation, in each target's own
// coordinates so precise positions and the independent wide target survive.
static inline int web_clipped(const RTarget *t, int x0,int y0,int x1,int y1,int x2,int y2) {
    return max_i(x0,max_i(x1,x2)) <= t->cx1 || min_i(x0,min_i(x1,x2)) > t->cx2 ||
           max_i(y0,max_i(y1,y2)) <= t->cy1 || min_i(y0,min_i(y1,y2)) > t->cy2;
}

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

// Keep the four bilinear taps in one Wasm function so the compiler can
// share page, row and texture-window calculations across neighbors.
static inline __attribute__((always_inline)) WebInt4 web_texels(WebInt4 u, WebInt4 v, uint16_t page, uint16_t cx, uint16_t cy) {
    u = (u & ~(g_tw_mask_x * 8)) | ((g_tw_off_x & g_tw_mask_x) * 8);
    v = (v & ~(g_tw_mask_y * 8)) | ((g_tw_off_y & g_tw_mask_y) * 8);
    const int base = (page & 15) * 64, depth = (page >> 7) & 3;
    WebInt4 row = (v | ((page & 16) << 4)) << 10;
    if (depth >= 2) return web_gather(g_vram, row | ((u + base) & 1023));
    WebInt4 column = depth ? u >> 1 : u >> 2;
    WebInt4 words = web_gather(g_vram, row | ((column + base) & 1023));
    // Wasm has a uniform shift only. Pick bytes and then nibbles with
    // vector masks instead of extracting four separate shift counts.
    WebInt4 high = (u & (depth ? 1 : 2)) != 0;
    WebInt4 index = (WebInt4)wasm_v128_bitselect((v128_t)(words >> 8), (v128_t)words, (v128_t)high);
    if (depth) index &= 255;
    else {
        index = (WebInt4)wasm_v128_bitselect((v128_t)(index >> 4), (v128_t)index,
                                              (v128_t)((u & 1) != 0)) & 15;
    }
    return web_gather(g_vram + ((cy & 511) << 10), (index + (int)cx) & 1023);
}

// Four independent bilinear samples. Apply wrap before primitive limits,
// and let texture windows override those limits as in bl_fetch.
static inline WebInt4 web_limit_uv(WebInt4 pos, int axis) {
    pos &= 255;
    if (g_tw_mask_x | g_tw_mask_y) return pos;
    v128_t lo = wasm_i32x4_splat(g_uv_lim[axis]);
    v128_t hi = wasm_i32x4_splat(g_uv_lim[axis+2]);
    return (WebInt4)wasm_i32x4_min(hi, wasm_i32x4_max(lo, (v128_t)pos));
}

// Common palette-resolved blend for arbitrary UVs and aligned sprites.
static inline __attribute__((always_inline)) WebInt4 web_filter4(
        WebInt4 a, WebInt4 b, WebInt4 c, WebInt4 d, WebInt4 fx, WebInt4 fy) {
    if (!wasm_v128_any_true((v128_t)((a^b) | (a^c) | (a^d)))) return a;
    fx = (WebInt4)wasm_i32x4_abs((v128_t)fx);
    fy = (WebInt4)wasm_i32x4_abs((v128_t)fy);
    WebInt4 wa = (256-fx)*(256-fy);
    WebInt4 wb = (fx*(256-fy)) & (b != 0);
    WebInt4 wc = ((256-fx)*fy) & (c != 0);
    WebInt4 wd = (fx*fy) & (d != 0);
    WebInt4 total = wa + wb + wc + wd;
#define WEB_WEIGHTED(shift, mask) \
    ((((a >> shift) & mask) * wa) + (((b >> shift) & mask) * wb) + \
     (((c >> shift) & mask) * wc) + (((d >> shift) & mask) * wd))
    WebInt4 r = WEB_WEIGHTED(0, 31), g = WEB_WEIGHTED(5, 31), blue = WEB_WEIGHTED(10, 31);
    WebInt4 stp = (WEB_WEIGHTED(15, 1) * 2 >= total) & 0x8000;
#undef WEB_WEIGHTED
    if (wasm_i32x4_all_true((v128_t)(total == 65536))) {
        r >>= 16;
        g >>= 16;
        blue >>= 16;
    } else {
        // All numerators fit exactly in f32. A non-integral quotient is
        // at least 1/65536 from an integer, much greater than one ulp at
        // 31. Truncating a correctly rounded division matches integer /.
        WebFloat4 denom = (WebFloat4)wasm_f32x4_convert_i32x4((v128_t)total);
        r = web_trunc((WebFloat4)wasm_f32x4_convert_i32x4((v128_t)r) / denom);
        g = web_trunc((WebFloat4)wasm_f32x4_convert_i32x4((v128_t)g) / denom);
        blue = web_trunc((WebFloat4)wasm_f32x4_convert_i32x4((v128_t)blue) / denom);
    }
    return (r | (g << 5) | (blue << 10) | stp) & (a != 0);
}

// Keep sampling and shading inside their span loops. This lets Wasm reuse
// loop-invariant state and avoids calls for each group of four pixels.
static inline __attribute__((always_inline)) WebInt4 web_bilinear4(WebFloat4 fu, WebFloat4 fv,
                                    uint16_t page, uint16_t cx, uint16_t cy) {
    WebFloat4 iu = (WebFloat4)wasm_f32x4_floor((v128_t)fu);
    WebFloat4 iv = (WebFloat4)wasm_f32x4_floor((v128_t)fv);
    WebInt4 u = web_trunc(iu), v = web_trunc(iv);
    WebInt4 x0 = web_limit_uv(u, 0), y0 = web_limit_uv(v, 1);
    WebInt4 a = web_texels(x0, y0, page, cx, cy);
    if (!wasm_v128_any_true((v128_t)a)) return a;
    WebInt4 fx = web_trunc((fu-iu)*256.0f) - 128;
    WebInt4 fy = web_trunc((fv-iv)*256.0f) - 128;
    WebInt4 x1 = web_limit_uv(u + ((fx < 0) | 1), 0);
    WebInt4 y1 = web_limit_uv(v + ((fy < 0) | 1), 1);
    WebInt4 b = web_texels(x1, y0, page, cx, cy);
    WebInt4 c = web_texels(x0, y1, page, cx, cy);
    WebInt4 d = web_texels(x1, y1, page, cx, cy);
    return web_filter4(a, b, c, d, fx, fy);
}

static inline WebInt4 web_blend_channel(WebInt4 bg, WebInt4 fg, int subtract) {
    if (subtract) return (WebInt4)wasm_i32x4_max((v128_t)(bg - fg), wasm_i32x4_splat(0));
    return web_channel(bg + fg);
}

static inline WebInt4 web_blend4(WebInt4 bg, WebInt4 fg, int mode) {
    bg &= 32767;
    if (!mode) return (bg & fg) + (((bg ^ fg) & 0x7bde) >> 1);
    if (mode == 3) fg = (fg >> 2) & 0x1ce7;
    return web_blend_channel(bg & 31, fg & 31, mode == 2)
        | (web_blend_channel((bg >> 5) & 31, (fg >> 5) & 31, mode == 2) << 5)
        | (web_blend_channel(bg >> 10, fg >> 10, mode == 2) << 10);
}

// The native renderer can also use four-lane stores if the entire span
// is disjoint from the texture page and CLUT. Keep ordered scalar accesses
// on overlap, dirty-row capture or HD cache tracking.
static inline int web_span_safe(const RTarget *t, int y, int x, int end,
                                int page, int cy) {
    if (t->buf == g_hr) return 1;
    if (t->buf != g_vram || GPU_VRAM_DIRTY_TRACKING_ON() || web_lod) return 0;
    int depth = (page >> 7) & 3;
    if (depth < 2 && y == (cy & 511)) return 0;
    if ((y >> 8) != ((page >> 4) & 1)) return 1;
    int base = (page & 15) << 6;
    int limit = base + (64 << min_i(depth,2));
    return limit <= 1024 && (end <= base || x >= limit);
}

static inline __attribute__((always_inline)) void web_shade4(uint16_t *dst, WebInt4 tex, WebFloat4 t, int neutral,
                              float ra, float ga, float ba, float rb, float gb, float bb) {
    if (!wasm_v128_any_true((v128_t)tex)) return;
    WebInt4 pixel = tex & 0x7fff;
    if (!neutral) {
        WebInt4 r = web_trunc(ra + (rb-ra)*t);
        WebInt4 g = web_trunc(ga + (gb-ga)*t);
        WebInt4 b = web_trunc(ba + (bb-ba)*t);
        pixel = web_channel(((tex & 31) * r) >> 4)
              | (web_channel((((tex >> 5) & 31) * g) >> 4) << 5)
              | (web_channel((((tex >> 10) & 31) * b) >> 4) << 10);
    }
    // Only read destination colors if the mask, STP or a transparent lane needs them.
    const int blend = g_semi_trans_enabled && wasm_v128_any_true((v128_t)(tex >> 15));
    if (!blend && !g_mask_check_bit && wasm_i32x4_all_true((v128_t)tex)) {
        web_store4(dst, g_mask_set_bit ? pixel | 0x8000 : pixel);
        return;
    }
    WebInt4 old = (WebInt4)wasm_u32x4_extend_low_u16x8(wasm_v128_load64_zero(dst));
    // STP controls blending independently for each nonzero texel.
    if (blend) {
        WebInt4 mixed = web_blend4(old, pixel, g_semi_trans_mode);
        pixel = (WebInt4)wasm_v128_bitselect((v128_t)mixed, (v128_t)pixel, (v128_t)(tex >= 32768));
    }
    if (g_mask_set_bit) pixel |= 0x8000;
    WebInt4 keep = tex == 0;
    if (g_mask_check_bit) keep |= old >= 32768;
    web_store4(dst, (WebInt4)wasm_v128_bitselect((v128_t)old, (v128_t)pixel, (v128_t)keep));
}

// A filtered sprite reuses the same pair of source rows for its entire
// scanline. Decode the two rows together, including neighbor texels, and
// pack each vertical pair into one word. The row is local to this draw
// so a palette update cannot go stale. web_span_safe rules out aliasing.
static inline int web_sprite_row(uint16_t *line, int x, int end, int left,
                                 int u, int scale, float v, float shift,
                                 uint16_t page, uint16_t cx, uint16_t cy, int neutral) {
    const int iv = (int)floorf(v);
    const int dy = (int)((v - (float)iv) * 256.0f) - 128;
    WebInt4 y0 = web_limit_uv((WebInt4){0} + iv, 1);
    WebInt4 y1 = web_limit_uv((WebInt4){0} + (iv + (dy < 0 ? -1 : 1)), 1);
    while (x+4 <= end) {
        // Bound scratch space to one texture width plus two neighbors,
        // rounded up to a whole SIMD group. Each chunk starts aligned.
        uint32_t pairs[260];
        int stop = min_i(end, x+256*scale);
        int start = u + (x-left)/scale;
        // At 4x the last shuffle also loads an unused fourth lane.
        int columns = (stop-x + scale-1) / scale + (scale == 4 ? 3 : 2);
        for (int i = 0; i < columns; i+=4) {
            WebInt4 col = web_limit_uv((WebInt4){-1,0,1,2} + (start+i), 0);
            WebInt4 top = web_texels(col, y0, page, cx, cy);
            WebInt4 bottom = web_texels(col, y1, page, cx, cy);
            wasm_v128_store(pairs+i, wasm_v128_or((v128_t)top, wasm_i32x4_shl((v128_t)bottom, 16)));
        }
        int step = 4 / scale;
        for (int i = 0; x+4 <= stop; x+=4, i+=step) {
            WebInt4 ac, bd, fx;
            if (scale == 3) {
                // Match scalar rounding. Even the middle subpixel can have
                // a weight of either -4 or -5 depending on its position.
                WebFloat4 pos = (WebFloat4){0,1,2,3} + (float)(x-left);
                WebFloat4 fu = (float)u + pos/3.0f + shift;
                WebFloat4 iu = (WebFloat4)wasm_f32x4_floor((v128_t)fu);
                WebInt4 center = web_trunc(iu) - start + 1;
                fx = web_trunc((fu-iu)*256.0f) - 128;
                WebInt4 side = center + ((fx < 0) | 1);
                ac = (WebInt4){pairs[center[0]],pairs[center[1]],pairs[center[2]],pairs[center[3]]};
                bd = (WebInt4){pairs[side[0]],pairs[side[1]],pairs[side[2]],pairs[side[3]]};
            } else {
                // At power-of-two scales the horizontal phases repeat every
                // four lanes. Include the -1/64 center shift in each weight.
                v128_t p = wasm_v128_load(pairs+i);
                if (scale == 4) {
                    ac = (WebInt4)wasm_i32x4_shuffle(p,p,1,1,1,1);
                    bd = (WebInt4)wasm_i32x4_shuffle(p,p,0,0,2,2);
                    fx = (WebInt4){-100,-36,28,92};
                } else if (scale == 2) {
                    ac = (WebInt4)wasm_i32x4_shuffle(p,p,1,1,2,2);
                    bd = (WebInt4)wasm_i32x4_shuffle(p,p,0,2,1,3);
                    fx = (WebInt4){-68,60,-68,60};
                } else {
                    ac = (WebInt4)wasm_v128_load(pairs+i+1);
                    bd = (WebInt4)p;
                    fx = (WebInt4){-4,-4,-4,-4};
                }
            }
            if (!wasm_v128_any_true((v128_t)(ac & 65535))) continue;
            WebInt4 tex = web_filter4(ac & 65535, bd & 65535, (ac >> 16) & 65535,
                                      (bd >> 16) & 65535, fx, (WebInt4){0} + dy);
            web_shade4(line+x, tex, (WebFloat4){0}, neutral,
                       g_mod_r, g_mod_g, g_mod_b, g_mod_r, g_mod_g, g_mod_b);
        }
    }
    return x;
}

// Keep the multiply before the divide for scaled and reversed rectangles.
// The scalar loop handles tails and reads that may overlap destination VRAM.
static inline int web_filtered_row(uint16_t *line, int x, int end, int left,
                                   int u, int du, int extent, float fv, float shift,
                                   uint16_t page, uint16_t cx, uint16_t cy) {
    const int neutral = g_raw_texture || (g_mod_r == 16 && g_mod_g == 16 && g_mod_b == 16);
    if (du == 1 && end-x >= 8 && (unsigned)u < 256 && (unsigned)(end-left) <= 4096 &&
        extent >= 1 && extent <= 4 && (x-left) % extent == 0 &&
        shift == 0.5f / (float)extent - 1.0f / 64.0f)
        return web_sprite_row(line, x, end, left, u, extent, fv+shift, shift, page, cx, cy, neutral);
    for (; x+4 <= end; x+=4) {
        WebFloat4 col = (WebFloat4){0, 1, 2, 3} + (float)(x-left);
        WebFloat4 fu = (float)u + ((float)du * col) / (float)extent;
        WebInt4 tex = web_bilinear4(fu + shift, (WebFloat4){0} + (fv+shift), page, cx, cy);
        web_shade4(line+x, tex, (WebFloat4){0}, neutral,
                   g_mod_r, g_mod_g, g_mod_b, g_mod_r, g_mod_g, g_mod_b);
    }
    return x;
}

// A mirror draw cannot modify its own source. Resolve the clamped UV box
// once when the primitive covers enough pixels to amortize the palette
// lookups. Scratch storage is shared only within this synchronous draw.
// The next primitive rereads both VRAM and the CLUT, even on the same page.
enum { WEB_UNCACHED = -2, WEB_RESOLVED = -1 };
static uint16_t web_resolved[256 * 256];

static uint8_t web_solid_row[256];
static int web_resolve_tile(const RTarget *t, int page, int cx, int cy,
                            double twice_area, int rectangle) {
    if (!g_texture_filter || t->buf != g_hr || t->s < 2 ||
        g_tw_mask_x || g_tw_mask_y) return WEB_UNCACHED;
    const int l = g_uv_lim[0], top = g_uv_lim[1], r = g_uv_lim[2], bot = g_uv_lim[3];
    if (l < 0 || top < 0 || r > 255 || bot > 255 || l > r || top > bot) return WEB_UNCACHED;
    int need = (r-l+1)*(bot-top+1);
    if (twice_area < 512 || twice_area < 3*need) return WEB_UNCACHED;
    uint16_t first = texel_fetch(l, top, page, cx, cy);
    if (!rectangle && (page & 256)) {
        // Direct color needs no palette. Stop at the first difference.
        for (int v = top; v <= bot; ++v)
            for (int u = l; u <= r; ++u)
                if (texel_fetch(u, v, page, cx, cy) != first) return WEB_UNCACHED;
        return first;
    }
    unsigned different = 0;
    for (int v = top; v <= bot; ++v) {
        uint16_t row = texel_fetch(l, v, page, cx, cy);
        unsigned changed = 0;
        for (int u = l; u <= r; ++u) {
            uint16_t color = texel_fetch(u, v, page, cx, cy);
            web_resolved[(v<<8) | u] = color;
            changed |= color ^ row;
        }
        if (rectangle) web_solid_row[v] = !changed;
        different |= changed | (row ^ first);
    }
    return different ? WEB_RESOLVED : first;
}

static inline int web_prepare_tile(const RTarget *t, int page, int cx, int cy,
        int x0, int y0, int x1, int y1, int x2, int y2) {
    if (!g_texture_filter || t->buf != g_hr) return WEB_UNCACHED;
    double area = fabs((double)(x1-x0)*(y2-y0) - (double)(x2-x0)*(y1-y0));
    return web_resolve_tile(t, page, cx, cy, area, 0);
}

// Keep the reference order of floor, wrap and clamp, including the
// opposite neighbor when a coordinate crosses an edge at 0 or 255.
static inline WebInt4 web_resolved4(WebFloat4 fu, WebFloat4 fv) {
    WebFloat4 iu = (WebFloat4)wasm_f32x4_floor((v128_t)fu);
    WebFloat4 iv = (WebFloat4)wasm_f32x4_floor((v128_t)fv);
    WebInt4 u = web_trunc(iu), v = web_trunc(iv);
    WebInt4 x0 = web_limit_uv(u, 0), y0 = web_limit_uv(v, 1) << 8;
    WebInt4 a = web_gather(web_resolved, x0 | y0);
    if (!wasm_v128_any_true((v128_t)a)) return a;
    WebInt4 fx = web_trunc((fu-iu)*256.0f) - 128;
    WebInt4 fy = web_trunc((fv-iv)*256.0f) - 128;
    WebInt4 x1 = web_limit_uv(u + ((fx < 0) | 1), 0);
    WebInt4 y1 = web_limit_uv(v + ((fy < 0) | 1), 1) << 8;
    return web_filter4(a, web_gather(web_resolved, x1 | y0),
            web_gather(web_resolved, x0 | y1), web_gather(web_resolved, x1 | y1), fx, fy);
}

// A scaled rectangle has the same vertical taps across an entire line.
// If each source row is uniform, even across a color boundary, the
// horizontal weights sum out. Shade one texel and keep per-pixel mask
// and blend behavior. Otherwise use the resolved colors four at a time.
static inline int web_tile_row(int tile, uint16_t *line, int x, int end,
        int left, int u, int du, int extent, float fv, float shift) {
    float v = fv + shift;
    int iy = (int)floorf(v);
    int step = v - (float)iy < 0.5f ? -1 : 1;
    int top = max_i(g_uv_lim[1], min_i(iy & 255, g_uv_lim[3]));
    int side = max_i(g_uv_lim[1], min_i((iy+step) & 255, g_uv_lim[3]));
    if (tile >= 0 || (web_solid_row[top] && web_solid_row[side])) {
        if (tile < 0) tile = web_resolved4((WebFloat4){0}, (WebFloat4){0}+v)[0];
        web_sprite_block(line+x, 0, end-x, 1, (uint16_t)tile);
        return end;
    }
    const int neutral = g_raw_texture || (g_mod_r == 16 && g_mod_g == 16 && g_mod_b == 16);
    for (; x+4 <= end; x+=4) {
        WebFloat4 col = (WebFloat4){0, 1, 2, 3} + (float)(x-left);
        WebFloat4 fu = (float)u + ((float)du * col) / (float)extent;
        WebInt4 tex = web_resolved4(fu + shift, (WebFloat4){0} + v);
        web_shade4(line+x, tex, (WebFloat4){0}, neutral,
                   g_mod_r, g_mod_g, g_mod_b, g_mod_r, g_mod_g, g_mod_b);
    }
    return x;
}

// Keep the common affine, nearest-neighbor loop small. Dispatch once per
// span so texture filtering, HD lookups and perspective division cannot
// increase register pressure on this path. The native target still needs
// the caller's alias check and the scalar tail.
static __attribute__((noinline)) int web_affine_span(
        uint16_t *line, int x, int end, int xa, int span,
        float ua, float va, float ub, float vb, uint16_t page, uint16_t cx, uint16_t cy,
        int neutral, float ra, float ga, float ba, float rb, float gb, float bb) {
    for (; x+4 <= end; x+=4) {
        WebFloat4 t = web_span_fraction(x-xa, span);
        WebInt4 u = web_trunc(ua + (ub-ua)*t) & 255;
        WebInt4 v = web_trunc(va + (vb-va)*t) & 255;
        WebInt4 tex = web_texels(u, v, page, cx, cy);
        web_shade4(line+x, tex, t, neutral, ra, ga, ba, rb, gb, bb);
    }
    return x;
}

// WebAssembly has no gather instruction. Interpolate coordinates in parallel,
// fetch each palette/direct texel, then modulate and pack four lanes together.
static inline int web_texture_span(int tile, const uint16_t *hd, int mip, uint16_t *line, int x, int end, int xa, int span,
                                   float ua, float va, float ub, float vb,
                                   uint16_t page, uint16_t cx, uint16_t cy, int raw,
                                   float ra, float ga, float ba, float rb, float gb, float bb,
                                   int perspective, float qa, float qb,
                                   float uqa, float uqb, float vqa, float vqb, float shift) {
    const int neutral = raw || (ra == 16 && ga == 16 && ba == 16 &&
                                rb == 16 && gb == 16 && bb == 16);
    if (tile == WEB_UNCACHED && !shift && !hd && !perspective)
        return web_affine_span(line, x, end, xa, span, ua, va, ub, vb, page, cx, cy,
                               neutral, ra, ga, ba, rb, gb, bb);
    if (tile >= 0) {
        // All four taps are identical, including transparency and STP.
        if (!tile) return end;
        if (neutral && !g_mask_check_bit && !(g_semi_trans_enabled && (tile & 0x8000))) {
            uint16_t pixel = (tile & 0x7fff) | (g_mask_set_bit ? 0x8000 : 0);
            for (; x < end; ++x) line[x] = pixel;
            return x;
        }
        for (; x+4 <= end; x+=4)
            web_shade4(line+x, (WebInt4)wasm_i32x4_splat(tile), web_span_fraction(x-xa, span),
                       neutral, ra, ga, ba, rb, gb, bb);
        return x;
    }
    for (; x+4 <= end; x += 4) {
        WebFloat4 t = web_span_fraction(x-xa, span);
        WebFloat4 fu = ua + (ub-ua)*t, fv = va + (vb-va)*t;
        if (perspective) {
            WebFloat4 q = qa + (qb-qa)*t;
            // Same fallback, rounding and division as the scalar reference.
            v128_t valid = (v128_t)(q > 1.0e-12f);
            fu = (WebFloat4)wasm_v128_bitselect((v128_t)((uqa+(uqb-uqa)*t)/q), (v128_t)fu, valid);
            fv = (WebFloat4)wasm_v128_bitselect((v128_t)((vqa+(vqb-vqa)*t)/q), (v128_t)fv, valid);
        }
        WebInt4 tex;
        if (tile == WEB_RESOLVED) {
            tex = web_resolved4(fu+shift, fv+shift);
        } else if (shift != 0) {
            tex = web_bilinear4(fu+shift, fv+shift, page, cx, cy);
        } else if (hd) {
            WebInt4 offsets = mip ? ((web_trunc(fv) & 255) << 8) | (web_trunc(fu) & 255)
                                  : ((web_trunc(fv*2) & 511) << 9) | (web_trunc(fu*2) & 511);
            tex = web_gather(hd, offsets);
        } else {
            tex = web_texels(web_trunc(fu) & 255, web_trunc(fv) & 255, page, cx, cy);
        }
        web_shade4(line+x, tex, t, neutral, ra, ga, ba, rb, gb, bb);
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
