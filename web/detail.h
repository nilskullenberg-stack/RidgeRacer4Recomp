// Browser texture pack. Only the display mirror may use replacement artwork.
// Cache decoded palette pages so even the SIMD path needs just one gather.
#pragma once
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
typedef struct {
    uint16_t page, cx, cy;
    unsigned frame;
    uint16_t words[128*256], palette[256], hd[512*512];
} WebPage;

static WebPage *web_pages;
static unsigned web_frame, web_lod, web_budget;
enum { WEB_PAGES = 12 };

void web_detail_frame(unsigned lod, int reload) {
    web_lod = lod;
    web_budget = 2; // Bound generation spikes after scene changes.
    if (!lod || reload || ++web_frame == 0) {
        free(web_pages);
        web_pages = NULL;
        web_frame = 1;
    }
}

// Scale2x diagonal rule. Never extend a cutout or move the semi-transparency bit.
static inline uint16_t web_corner(uint16_t center, uint16_t a, uint16_t b) {
    return a == b && a && !((a ^ center) & 0x8000) ? a : center;
}

static void web_expand(WebPage *slot, const uint16_t *src) {
    for (int i = 0; i < 65536; ++i) {
        uint16_t *p = slot->hd + (i >> 8)*1024 + (i & 255)*2;
        uint16_t c = src[i];
        p[0] = p[1] = p[512] = p[513] = c;
        if (!c || !(i & 255) || (i & 255)==255 || i<256 || i>=65280) continue;
        uint16_t l=src[i-1], r=src[i+1], u=src[i-256], d=src[i+256];
        if (l == r || u == d) continue;
        p[0] = web_corner(c,l,u);
        p[1] = web_corner(c,r,u);
        p[512] = web_corner(c,l,d);
        p[513] = web_corner(c,r,d);
    }
}

static void web_build_page(WebPage *slot, int width) {
    static uint16_t decoded[65536];
    const int bits = width == 64 ? 4 : 8;
    const int count = 16 / bits;
    unsigned hash = 2166136261u;
    for (int i=0; i<65536; ++i) {
        int index = (slot->words[i/count] >> ((i%count)*bits)) & ((1<<bits)-1);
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

// Projected area per source texel is a distance proxy when the PSX submits
// affine polygons without depth. Test in native pixels so scale changes do
// not move the LOD threshold.
static const uint16_t *web_detail(const RTarget *t, int page, int cx, int cy,
        int x0,int y0,int x1,int y1,int x2,int y2,
        int u0,int v0,int u1,int v1,int u2,int v2) {
    if (!web_lod || t->buf != g_hr || g_texture_filter || g_tw_mask_x || g_tw_mask_y ||
        (page & 256) || cy >= 512) return NULL;
    int width = page & 128 ? 128 : 64, colors = width == 128 ? 256 : 16;
    int x = (page & 15)*64, y = (page & 16)*16;
    if (x+width>1024 || cx+colors>1024) return NULL;
    if (web_lod < 3) {
        double area = fabs((double)(x1-x0)*(y2-y0) - (double)(x2-x0)*(y1-y0));
        int uv = abs((u1-u0)*(v2-v0)-(u2-u0)*(v1-v0));
        if (area*(web_lod == 1 ? 1 : 4) < (double)uv*t->s*t->s) return NULL;
    }
    if (!web_pages) {
        // Initialize only metadata. A page becomes valid after the full decode.
        web_pages = malloc(WEB_PAGES*sizeof(WebPage));
        if (!web_pages) return NULL;
        for (int i=0; i<WEB_PAGES; ++i) web_pages[i].frame = 0;
    }
    page &= 159;
    WebPage *slot = NULL;
    const uint16_t *palette = g_vram + cy*1024+cx;
    const uint16_t *base = g_vram + y*1024+x;
    for (int i=0; i<WEB_PAGES; ++i) {
        WebPage *p = web_pages+i;
        if (p->frame && p->page==page && p->cx==cx && p->cy==cy) {
            if (p->frame == web_frame) return p->hd;
            if (!memcmp(p->palette,palette,colors*2)) {
                int row = 0;
                while (row<256 && !memcmp(p->words+row*width,base+row*1024,width*2)) ++row;
                if (row==256) {
                    p->frame = web_frame;
                    return p->hd;
                }
            }
            // A stale page must not trigger 256 row checks per triangle
            // when the two new pages for this frame have already been built.
            p->frame = 0;
            slot = p;
            break;
        }
        if (!slot || p->frame < slot->frame) slot = p;
    }
    if (!web_budget || slot->frame == web_frame) return NULL;
    --web_budget;
    slot->page = page;
    slot->cx = cx;
    slot->cy = cy;
    slot->frame = web_frame;
    memcpy(slot->palette,palette,colors*2);
    for (int row=0; row<256; ++row)
        memcpy(slot->words+row*width,base+row*1024,width*2);
    web_build_page(slot,width);
    return slot->hd;
}
