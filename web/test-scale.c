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
    return 0;
}
