// Compile twice with the pinned and web source directories first on the
// include path. Compare stdout to check framebuffer and dirty-row parity.
#include <stdio.h>
#include <time.h>
#include "gpu_sw_renderer.c"

static uint16_t pixels[1024*512];
static unsigned seed = 19;
static unsigned next_word(void) {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}
static unsigned rows[512];
int g_psx_vram_dirty_tracking = 1;
void gpu_vram_dirty_mark_row_impl(uint32_t y) { rows[y] = 1; }

int main(void) {
    g_vram = pixels;
    for (int i = 0; i < 1024*512; ++i)
        pixels[i] = i % 7 ? (uint16_t)next_word() : 0;
    RTarget t = {pixels,1024,512,1,3,7,1016,500};
    for (unsigned i = 0; i < 2048; ++i) {
        int x = (int)(next_word()%1140)-80;
        int y = (int)(next_word()%590)-40;
        int w = next_word()%180, h = next_word()%100;
        g_mask_check_bit = (i % 7 == 0);
        g_mask_set_bit = (i >> 3) & 1;
        g_semi_trans_enabled = i % 5 == 0;
        g_semi_trans_mode = i & 3;
        g_mod_r = g_mod_g = g_mod_b = i % 3 ? 16 : 23;
        g_raw_texture = (i >> 4) & 1;
        g_tw_mask_x = i % 9;
        g_tw_off_x = i % 4;
        g_tw_mask_y = i % 5;
        g_tw_off_y = i % 3;
        unsigned page = next_word();
        raster_flat_triangle(&t,x,y,x+w,y+1,x+2,y+h,(uint16_t)i);
        raster_flat_rect(&t,x,y,w,h,(uint16_t)page);
        raster_textured_rect(&t,x,y,w,h,239,214,998,26,page);
        if ((i & 127) == 127) {
            fwrite(pixels, sizeof pixels, 1, stdout);
            fwrite(rows, sizeof rows, 1, stdout);
        }
    }
    g_semi_trans_enabled = g_mask_check_bit = g_mask_set_bit = 0;
    g_mod_r = g_mod_g = g_mod_b = 16;
    g_tw_mask_x = g_tw_mask_y = 0;
    g_psx_vram_dirty_tracking = 0;
    clock_t start = clock();
    for (int i = 0; i < 400; ++i) {
        raster_flat_rect(&t,0,256,320,240,i);
        raster_textured_rect(&t,0,256,320,240,0,0,0,1,(i%3)<<7);
    }
    fprintf(stderr, "400 flat and textured pairs %.2f ms\n",
            1000.0 * (clock()-start) / CLOCKS_PER_SEC);
    fwrite(pixels, sizeof pixels, 1, stdout);
}
