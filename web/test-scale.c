// Compile with web-runtime/src before the pinned runtime on the include path.
// This exercises the same software renderer as the browser, without a disc.
#include <stdio.h>
#include <string.h>
#include "gpu_sw_renderer.c"

static uint16_t pixels[1024 * 512], snapshot[1024 * 512];
static uint32_t frame[133 * 128];
int g_psx_vram_dirty_tracking;
int g_ws_bd_stretch_on, g_ws_bd_stretch_pct;
int psx_ws_prim_in_backdrop(void) { return 0; }
void gpu_vram_dirty_mark_row_impl(uint32_t y) { (void)y; }
void gpu_vram_dirty_mark_rect(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }
void gpu_vram_dirty_mark_all(void) {}

#ifdef __wasm_simd128__
// Include palette wraparound, transparent edges, STP ties, UV limits,
// texture windows and fractional positions just below zero.
static int check_bilinear(void) {
    uint32_t seed = 9325;
    for (unsigned i = 0; i < 1024*512; ++i)
        pixels[i] = i%7 ? (uint16_t)((i*33504491u)>>8) : 0;
    for (int i=0; i<65536; ++i) {
        int page = (i & 31) | (((i>>5)&3)<<7);
        sw_set_texture_window(i&128 ? (i*13891)&0xfffff : 0);
        sw_rect_uv_limits(i&256 ? 245 : 0, 0, i&256 ? 11 : 256, i&512 ? 230 : 256);
        WebFloat4 u, v;
        for (int k=0; k<4; ++k) {
            seed = 1664525u*seed + 1013904223u;
            u[k] = ((int)(seed >> 14) - 65536) / 512.0f;
            seed = 1664525u*seed + 1013904223u;
            v[k] = ((int)(seed >> 14) - 65536) / 512.0f;
        }
        u[0] = (i & 255) + ((i>>8) / 256.0f);
        v[0] = (i>>8) + ((i & 255) / 256.0f);
        WebInt4 got = web_bilinear4(u, v, page, 1013, 490);
        for (int k=0; k<4; ++k) {
            int expected = texel_fetch_bilinear(u[k], v[k], page, 1013, 490);
            if (got[k] != expected) {
                fprintf(stderr, "Filtered sample %d lane %d got %x expected %x\n",i,k,got[k],expected);
                return 0;
            }
        }
    }
    sw_set_texture_window(0);
    puts("262,144 filtered samples matched the scalar renderer.");
    return 1;
}

// Compare every rendered lane and untouched tail against the scalar path.
// Include 3x fractional rounding, nonzero clip offsets and rows spanning
// two scratch chunks. Change palette data between calls.
static int check_sprite_rows(void) {
    uint16_t actual[1152], expected[1152];
    const int widths[] = {8, 12, 13, 15, 16, 27, 251, 256, 257, 259, 267};
    unsigned rows = 0;
    for (int s = 1; s <= 4; ++s) {
        RTarget t = {expected, 1152, 1, s, 0, 0, 1151, 0};
        float shift = bilinear_center_shift_for_target(&t);
        for (unsigned k = 0; k < sizeof widths / sizeof *widths; ++k) {
            int end = 2 + widths[k]*s + (k & 3);
            for (int i = 0; i < 128; ++i) {
                int u = (i*37) & 255, page = ((i&3)<<7) | ((i*13)&31);
                int left = 2 - (i%17)*s;
                float v = 251.0f + (float)(i%21)/s;
                sw_rect_uv_limits(u, 251, u+widths[k], 258);
                sw_set_texture_window(i&4 ? (i*13891)&0xfffff : 0);
                sw_set_mask_bits(i&8, i&16);
                sw_set_semi_transparency(i&32, (i>>2)&3);
                sw_set_color_modulation(i*17&255, i*23&255, i*41&255, i&64);
                pixels[490*1024+1013] ^= 0xff80;
                for (int x = 0; x < 1152; ++x)
                    actual[x] = expected[x] = (uint16_t)(x*45311u + i);
                int stop = web_filtered_row(actual,2,end,left,u,1,s,v,shift,page,1013,490);
                if (stop != 2 + ((end-2)&~3)) return 0;
                for (int x = 2; x < stop; ++x) {
                    float fu = (float)u + (float)(x-left)/s;
                    uint16_t p = texel_fetch_bilinear(fu+shift, v+shift, page,1013,490);
                    put_textured(&t,x,0,p,g_mod_r,g_mod_g,g_mod_b,g_raw_texture);
                }
                if (memcmp(actual,expected,sizeof actual)) {
                    fprintf(stderr,"Sprite mismatch at %dx, width %d, case %d\n",s,widths[k],i);
                    return 0;
                }
                ++rows;
            }
        }
    }
    sw_renderer_init(pixels);
    printf("%u filtered sprite rows matched the scalar renderer.\n",rows);
    return 1;
}
#endif

int main(void) {
    // Include the last lane in every group, row boundaries and palette mask bits.
    for (int w = 64; w <= 128; w *= 2) {
        if (!web_page_equal(snapshot, pixels, w)) return 17;
        for (int i = 0; i < w*256; i += 31) {
            pixels[(i/w)*1024+i%w] = 0x8000;
            if (web_page_equal(snapshot, pixels, w)) return 18;
            pixels[(i/w)*1024+i%w] = 0;
        }
        snapshot[w*256-1] = 1;
        if (web_page_equal(snapshot, pixels, w)) return 19;
        snapshot[w*256-1] = 0;
    }
    sw_renderer_init(pixels);
    // Exercise every 16-bit input through native scanout, including STP.
    // Keep guard words at the end of each row to catch excess stores.
    for (int part = 0; part < 4; ++part) {
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x)
                pixels[y*1024+x] = (uint16_t)((part << 14) + y*128 + x);
        memset(frame, 0, sizeof frame);
        if (sw_render_display(frame, 133*4, 0, 0, 128, 128) != 128*128) return 42;
        for (int y = 0; y < 128; ++y) {
            for (int x = 0; x < 128; ++x)
                if (frame[y*133+x] != rgb555_to_argb(pixels[y*1024+x])) return 43;
            for (int x = 128; x < 133; ++x)
                if (frame[y*133+x]) return 44;
        }
    }
    puts("All 65,536 native scanout colors matched scalar conversion.");
#ifdef __wasm_simd128__
    if (!check_bilinear()) return 40;
    if (!check_sprite_rows()) return 41;
#endif
    const int sizes[] = {2, 3, 4, 1, 4, 2, 1};
    for (unsigned k = 0; k < sizeof(sizes)/sizeof(sizes[0]); ++k) {
        const int s = sizes[k];
        for (int i = 0; i < 1024 * 512; ++i) pixels[i] = (uint16_t)(i * 17 + k);
        memcpy(snapshot, pixels, sizeof(pixels));
        sw_renderer_set_scale(s);
        if (sw_renderer_scale() != s || memcmp(pixels, snapshot, sizeof(pixels))) return 1;

        // Cross both edges, including the last column of a non-tight pitch.
        memset(frame, 0, sizeof(frame));
        const int pitch = 133;
        int n = sw_render_display_hires(frame, pitch * 4, 1007, 500, 32, 32);
        if (n != 32 * 32 * s * s) return 2;
        for (int y = 0; y < 32 * s; ++y) {
            for (int x = 0; x < 32 * s; ++x) {
                int i = ((500 + y/s) % 512) * 1024 + (1007 + x/s) % 1024;
                if (frame[y*pitch + x] != rgb555_to_argb(snapshot[i])) return 3;
            }
            if (frame[y*pitch + 32*s]) return 4;
        }

        // A sloped polygon must add genuine coverage detail, unlike a simple
        // nearest-neighbour enlargement of the native image.
        sw_draw_flat_triangle(1, 1, 30, 7, 2, 31, 0x7fff);
        sw_render_display_hires(frame, pitch * 4, 0, 0, 32, 32);
        int differences = 0;
        for (int y = 0; y < 32 * s; ++y)
            for (int x = 0; x < 32 * s; ++x)
                differences += frame[y*pitch+x] != rgb555_to_argb(pixels[(y/s)*1024+x/s]);
        if ((differences > 0) != (s > 1)) return 5;
        printf("%dx: %d subpixels differ from native enlargement\n", s, differences);
    }
    sw_renderer_set_scale(4);
    RTarget native = rt_native(), hi = rt_hires();
    memset(pixels, 0, sizeof pixels);
    pixels[0] = 0x7c00;
    pixels[1] = 31;
    // Page 8, palette at (0,0), L-shaped diagonal around (1,1).
    pixels[512] = 0x10;
    pixels[1536] = 1;
    int mip;
    #define DETAIL(target, size) web_detail(&(target), 8,0,0, 0,0,size,0,0,size, 0,0,8,0,0,8,&mip)
    web_detail_frame(1,0);
    if (DETAIL(native,32) || DETAIL(hi,16)) return 6;
    web_detail_frame(2,0);
    const uint16_t *hd = DETAIL(hi,16);
    if (!hd || hd[1026] != 31 || hd[1027] != 0x7c00 || DETAIL(hi,8)) return 7;
    // Same-frame CLUT updates and unrelated writes. The second change hits
    // the per-frame decode cap, so the stale texture must become unavailable.
    sw_vram_write(700,0,31);
    if (DETAIL(hi,16) != hd || web_budget != 1) return 20;
    sw_vram_write(1,0,0x3e0);
    hd = DETAIL(hi,16);
    if (!hd || mip || hd[1026] != 0x3e0 || web_budget) return 21;
    sw_vram_write(1,0,31);
    if (DETAIL(hi,16) || web_resident) return 22;
    web_detail_frame(3,0);
    hd = DETAIL(hi,8);
    // A single red corner among three blues rounds to (8,0,23).
    if (!hd || !mip || hd[257] != (8 | (23<<10))) return 8;
    sw_vram_write(0,0,0);
    web_detail_frame(3,0);
    hd = DETAIL(hi,8);
    if (!hd || !mip || hd[257] != 0) return 9;
    // A second page is allowed, a third falls back until the next frame.
    if (!web_detail(&hi, 9,0,0, 0,0,8,0,0,8, 0,0,8,0,0,8,&mip) || web_budget) return 12;
    if (web_detail(&hi, 10,0,0, 0,0,8,0,0,8, 0,0,8,0,0,8,&mip)) return 13;
    web_detail_frame(3,0);
    if (!DETAIL(hi,8) || web_budget != 2) return 14;
    sw_vram_write(1,0,0x3e0);
    sw_vram_write(512,0,1);
    web_detail_frame(3,0);
    hd = DETAIL(hi,8);
    if (!hd || hd[0] != 0x3e0 || web_budget != 1) return 15;
    web_detail_frame(3,1);
    if (web_resident || !DETAIL(hi,8)) return 16;
    // An opaque black with STP set must remain visible through the mip.
    sw_vram_write(1,0,0x8000);
    hd = DETAIL(hi,8);
    if (!hd || !mip || hd[0] != 0x8000) return 23;
    web_detail_frame(3,0);
    // Rewriting the same bytes revalidates without another build.
    sw_vram_write(1,0,0x8000);
    if (DETAIL(hi,8) != hd || web_budget != 2) return 24;
    sw_draw_flat_rect(512,0,1,1,0);
    hd = DETAIL(hi,8);
    if (!hd || hd[0] || web_budget != 1) return 25;
    for (int i=0; i<WEB_IDLE_FRAMES; ++i) web_detail_frame(3,0);
    if (web_resident) return 26;
    // 8-bit page, palette spans a partial fifth run. Check the last word
    // of the second source run and the last palette entry independently.
    #define WIDE_PAGE() web_detail(&hi,136,16,511,0,0,32,0,0,32,0,0,8,0,0,8,&mip)
    sw_vram_write(639,255,0xff00);
    sw_vram_write(271,511,0x7fff);
    hd = WIDE_PAGE();
    if (!hd || mip || hd[512*512-1] != 0x7fff) return 27;
    sw_vram_write(271,511,0x9123);
    hd = WIDE_PAGE();
    if (!hd || hd[512*512-1] != 0x9123) return 28;
    sw_vram_write(639,255,0);
    if (WIDE_PAGE()) return 29;
    web_detail_frame(3,0);
    if (!DETAIL(hi,16)) return 30;
    // Wrap an upload onto the first CLUT entry and force a full restore.
    const uint16_t wrap[] = {0, 0, 0, 0x1234};
    sw_vram_transfer_in(1023,511,2,2,wrap);
    hd = DETAIL(hi,16);
    if (!hd || hd[1026] != 0x1234 || web_budget) return 31;
    sw_vram_transfer_in(0,0,1024,512,snapshot);
    if (DETAIL(hi,16)) return 32;
    // Fill every cache slot, touch them all, then release one via LRU.
    #define PAGE(i) web_detail(&hi,(i),0,0,0,0,32,0,0,32,0,0,8,0,0,8,&mip)
    for (int i=0; i<WEB_PAGES; ++i) {
        if (!(i&1)) web_detail_frame(3,0);
        if (!PAGE(i)) return 33;
    }
    web_detail_frame(3,0);
    for (int i=0; i<WEB_PAGES; ++i)
        if (!PAGE(i) || web_budget != 2) return 34;
    if (PAGE(24) || web_resident != WEB_PAGES) return 35;
    web_detail_frame(3,0);
    if (!PAGE(24) || web_resident != WEB_PAGES || web_budget != 1) return 36;
    sw_set_texture_filter(1);
    if (DETAIL(hi,32)) return 10;
    web_detail_frame(0,0);
    if (web_resident) return 11;
    sw_renderer_set_scale(1);
    puts("Texture LOD, palette refresh and cutouts passed");
    return 0;
}
