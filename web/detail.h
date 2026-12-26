// Browser texture pack. Only the display mirror may use replacement artwork.
// Cache decoded palette pages so even the SIMD path needs just one gather.
#pragma once
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
typedef struct {
    uint16_t page, cx, cy;
    unsigned frame;
    int mip_ready;
    uint16_t words[128*256], palette[256], hd[512*512], mip[256*256];
} WebPage;

// Up to 24 independent allocations (~16.6 MiB in total). Keep a bit per
// slot for each 64-word run in VRAM. Writes flag only overlapping pages
// and palettes. A hit still verifies the source before spending decode
// budget, since drawing to an adjacent CLUT or reuploading is common.
enum { WEB_PAGES = 24, WEB_IDLE_FRAMES = 180 };
static WebPage *web_pages[WEB_PAGES];
static uint32_t web_watch[512][16], web_changed;
static unsigned web_frame, web_lod, web_budget, web_resident;

static void web_watch_page(int i, int enable) {
    WebPage *p = web_pages[i];
    uint32_t bit = 1u << i, value = enable ? bit : 0;
    int wide = (p->page & 128) != 0;
    int y = (p->page & 16)*16, x = p->page & 15;
    for (int row = y; row < y+256; ++row)
        for (int col = x; col <= x+wide; ++col)
            web_watch[row][col] = (web_watch[row][col] & ~bit) | value;
    int last = (p->cx + (wide ? 255 : 15)) >> 6;
    for (int col = p->cx >> 6; col <= last; ++col)
        web_watch[p->cy][col] = (web_watch[p->cy][col] & ~bit) | value;
    web_changed &= ~bit;
}

static inline void web_touch(int x, int y) {
    if (web_resident) web_changed |= web_watch[y][x >> 6];
}

// Also called by GP0 before a command can sample a partially overwritten page.
void web_detail_write(int x, int y, int w, int h) {
    if (!web_resident || w <= 0 || h <= 0) return;
    if (w >= 1024 && h >= 512) { web_changed = UINT32_MAX; return; }
    int count = min_i(16, ((x & 63) + min_i(w,1024) + 63) >> 6);
    for (int row = 0; row < min_i(h,512); ++row)
        for (int i = 0; i < count; ++i)
            web_changed |= web_watch[(y+row)&511][(((x&1023)>>6)+i)&15];
}

void web_detail_frame(unsigned lod, int reload) {
    web_lod = lod;
    web_budget = 2; // Bound generation spikes after scene changes.
    if (!lod || reload || ++web_frame == 0) {
        web_frame = 1;
        reload = 1;
    }
    if (!web_resident) return;
    for (int i = 0; i < WEB_PAGES; ++i) {
        WebPage *p = web_pages[i];
        if (p && (reload || web_frame-p->frame >= WEB_IDLE_FRAMES)) {
            web_watch_page(i, 0);
            free(p);
            web_pages[i] = NULL;
            --web_resident;
        }
    }
}

// Scale2x diagonal rule. Never extend a cutout or move the semi-transparency bit.
static inline uint16_t web_corner(uint16_t center, uint16_t a, uint16_t b) {
    return a == b && a && !((a ^ center) & 0x8000) ? a : center;
}

#ifdef __wasm_simd128__
#include <wasm_simd128.h>

// Each row of output interleaves the left and right corners of eight texels.
static inline void web_corner_row(uint16_t *out, v128_t c, v128_t l, v128_t r,
                                  v128_t neighbor, v128_t eligible) {
    // Signed XOR is nonnegative exactly when the two mask bits agree.
    v128_t valid = eligible & wasm_i16x8_ne(neighbor, wasm_i16x8_splat(0))
                  & wasm_i16x8_ge(c ^ neighbor, wasm_i16x8_splat(0));
    v128_t a = wasm_v128_bitselect(neighbor, c, valid & wasm_i16x8_eq(l, neighbor));
    v128_t b = wasm_v128_bitselect(neighbor, c, valid & wasm_i16x8_eq(r, neighbor));
    wasm_v128_store(out, wasm_i16x8_shuffle(a,b,0,8,1,9,2,10,3,11));
    wasm_v128_store(out+8, wasm_i16x8_shuffle(a,b,4,12,5,13,6,14,7,15));
}
#endif

static void web_expand(WebPage *slot, const uint16_t *src) {
    for (int y = 0; y < 256; ++y) {
        const uint16_t *row = src + y*256;
        uint16_t *out = slot->hd + y*1024;
        int x = 0;
#ifdef __wasm_simd128__
        if (y && y < 255) {
            out[0] = out[1] = out[512] = out[513] = row[0];
            // Leave both border columns unchanged and keep all neighbor
            // loads on the current row or one of its two adjacent rows.
            for (x = 1; x+8 < 256; x += 8) {
                v128_t c = wasm_v128_load(row+x);
                v128_t l = wasm_v128_load(row+x-1), r = wasm_v128_load(row+x+1);
                v128_t u = wasm_v128_load(row+x-256), d = wasm_v128_load(row+x+256);
                v128_t eligible = wasm_i16x8_ne(c, wasm_i16x8_splat(0))
                                 & wasm_i16x8_ne(l,r) & wasm_i16x8_ne(u,d);
                web_corner_row(out+2*x, c,l,r,u,eligible);
                web_corner_row(out+2*x+512, c,l,r,d,eligible);
            }
        }
#endif
        for (; x < 256; ++x) {
            uint16_t *p = out + 2*x;
            uint16_t c = row[x];
            p[0] = p[1] = p[512] = p[513] = c;
            if (!c || !x || x == 255 || !y || y == 255) continue;
            uint16_t l=row[x-1], r=row[x+1], u=row[x-256], d=row[x+256];
            if (l == r || u == d) continue;
            p[0] = web_corner(c,l,u);
            p[1] = web_corner(c,r,u);
            p[512] = web_corner(c,l,d);
            p[513] = web_corner(c,r,d);
        }
    }
}

static void web_build_page(WebPage *slot, int width) {
    static uint16_t decoded[65536];
    const int bits = width == 64 ? 4 : 8;
    const int shift = width == 64 ? 2 : 1;
    unsigned hash = 2166136261u;
    for (int i=0; i<65536; ++i) {
        int index = (slot->words[i >> shift] >> ((i & ((1 << shift)-1))*bits)) & ((1<<bits)-1);
        decoded[i] = slot->palette[index];
        hash = (hash ^ decoded[i]) * 16777619u;
    }
#ifdef __EMSCRIPTEN__
    if (EM_ASM_INT({
        return Module['texturePage'] ? Module['texturePage']($0 >>> 0,
            HEAPU16.subarray($1>>1, ($1>>1)+65536),
            HEAPU16.subarray($2>>1, ($2>>1)+262144)) : 0;
    }, hash, decoded, slot->hd)) return;
#endif
    web_expand(slot, decoded);
}

// The cache compares complete 128 or 256 byte rows, with a 2048 byte VRAM pitch.
// Reduce four vectors at once. Exit early on a changed group, including mask bits.
static inline int web_page_equal(const uint16_t *words, const uint16_t *base, int width) {
    for (int y = 0; y < 256; ++y, words += width, base += 1024) {
#ifdef __wasm_simd128__
        for (int x = 0; x < width; x += 32) {
            v128_t diff = wasm_v128_load(words+x) ^ wasm_v128_load(base+x);
            diff |= wasm_v128_load(words+x+8) ^ wasm_v128_load(base+x+8);
            diff |= wasm_v128_load(words+x+16) ^ wasm_v128_load(base+x+16);
            diff |= wasm_v128_load(words+x+24) ^ wasm_v128_load(base+x+24);
            if (wasm_v128_any_true(diff)) return 0;
        }
#else
        if (memcmp(words, base, width*sizeof(*words))) return 0;
#endif
    }
    return 1;
}

// Scale2x and imported pages preserve the original cutout and STP bit
// across all four subpixels. Filter inside one original texel only, so
// packed sprites never bleed and a visible near-black stays visible.
static const uint16_t *web_level(WebPage *p, int mip) {
    if (!mip) return p->hd;
    if (!p->mip_ready) {
        for (int i = 0; i < 65536; ++i) {
            const uint16_t *q = p->hd + (i >> 8)*1024 + (i & 255)*2;
            unsigned a=q[0], b=q[1], c=q[512], d=q[513];
            unsigned rb = ((a&0x7c1f)+(b&0x7c1f)+(c&0x7c1f)+(d&0x7c1f)+0x802) >> 2;
            unsigned g = ((a&992)+(b&992)+(c&992)+(d&992)+64) >> 2;
            unsigned color = (a & 32768) | (rb & 0x7c1f) | (g & 992);
            p->mip[i] = color ? color : a;
        }
        p->mip_ready = 1;
    }
    return p->mip;
}

// Projected area per source texel is a distance proxy when the PSX
// submits affine polygons without depth. Use native area for visibility,
// actual render area for the nearest mip level (1x or 2x).
static const uint16_t *web_detail(const RTarget *t, int page, int cx, int cy,
        int x0,int y0,int x1,int y1,int x2,int y2,
        int u0,int v0,int u1,int v1,int u2,int v2, int *mip) {
    *mip = 0;
    if (!web_lod || t->buf != g_hr || g_texture_filter || g_tw_mask_x || g_tw_mask_y ||
        (page & 256) || cy >= 512) return NULL;
    int width = page & 128 ? 128 : 64, colors = width == 128 ? 256 : 16;
    int x = (page & 15)*64, y = (page & 16)*16;
    if (x+width>1024 || cx+colors>1024) return NULL;
    double area = fabs((double)(x1-x0)*(y2-y0) - (double)(x2-x0)*(y1-y0));
    double uv = fabs((double)(u1-u0)*(v2-v0)-(double)(u2-u0)*(v1-v0));
    if (web_lod < 3 && area*(web_lod == 1 ? 1 : 4) < uv*t->s*t->s) return NULL;
    page &= 159;
    int slot = -1;
    const uint16_t *palette = g_vram + cy*1024+cx;
    const uint16_t *base = g_vram + y*1024+x;
    for (int i=0; i<WEB_PAGES; ++i) {
        WebPage *p = web_pages[i];
        if (!p) { slot = i; continue; }
        if (p->page==page && p->cx==cx && p->cy==cy) {
            if (web_changed & (1u << i)) {
                if (memcmp(p->palette,palette,colors*2) || !web_page_equal(p->words, base, width)) {
                    slot = i;
                    if (!web_budget) {
                        // Invalidate now. Subsequent triangles this frame must
                        // neither recompare this page nor reuse stale artwork.
                        web_watch_page(i, 0);
                        free(p);
                        web_pages[i] = NULL;
                        --web_resident;
                        return NULL;
                    }
                    break;
                }
                web_changed &= ~(1u << i);
            }
            p->frame = web_frame;
            *mip = area < uv*2;
            return web_level(p, *mip);
        }
        if (p->frame != web_frame && (slot < 0 ||
            (web_pages[slot] && p->frame < web_pages[slot]->frame))) slot = i;
    }
    if (!web_budget || slot < 0) return NULL;
    WebPage *p = web_pages[slot];
    if (p) web_watch_page(slot, 0);
    else {
        p = malloc(sizeof(*p));
        if (!p) return NULL;
        web_pages[slot] = p;
        ++web_resident;
    }
    --web_budget;
    p->page = page;
    p->cx = cx;
    p->cy = cy;
    p->frame = web_frame;
    p->mip_ready = 0;
    memcpy(p->palette,palette,colors*2);
    for (int row=0; row<256; ++row)
        memcpy(p->words+row*width,base+row*1024,width*2);
    web_watch_page(slot, 1);
    web_build_page(p,width);
    *mip = area < uv*2;
    return web_level(p, *mip);
}
