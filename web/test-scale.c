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
    #define DETAIL(target, size) web_detail(&(target), 8,0,0, 0,0,size,0,0,size, 0,0,8,0,0,8)
    web_detail_frame(1,0);
    if (DETAIL(native,32) || DETAIL(hi,16)) return 6;
    web_detail_frame(2,0);
    const uint16_t *hd = DETAIL(hi,16);
    if (!hd || hd[1026] != 31 || hd[1027] != 0x7c00 || DETAIL(hi,8)) return 7;
    pixels[1] = 0x3e0;
    web_detail_frame(3,0);
    hd = DETAIL(hi,8);
    if (!hd || hd[1026] != 0x3e0) return 8;
    pixels[0] = 0;
    web_detail_frame(3,0);
    hd = DETAIL(hi,8);
    if (!hd || hd[1026] != 0) return 9;
    // A second page is allowed, a third falls back until the next frame.
    if (!web_detail(&hi, 9,0,0, 0,0,8,0,0,8, 0,0,8,0,0,8) || web_budget) return 12;
    if (web_detail(&hi, 10,0,0, 0,0,8,0,0,8, 0,0,8,0,0,8)) return 13;
    web_detail_frame(3,0);
    if (!DETAIL(hi,8) || web_budget != 2) return 14;
    pixels[512] = 1;
    web_detail_frame(3,0);
    hd = DETAIL(hi,8);
    if (!hd || hd[0] != 0x3e0 || web_budget != 1) return 15;
    web_detail_frame(3,1);
    if (web_pages || !DETAIL(hi,8)) return 16;
    sw_set_texture_filter(1);
    if (DETAIL(hi,32)) return 10;
    web_detail_frame(0,0);
    if (web_pages) return 11;
    sw_renderer_set_scale(1);
    puts("Texture LOD, palette refresh and cutouts passed");
    return 0;
}
