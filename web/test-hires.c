// Deterministic software-renderer comparison. Build against the original and
// patched sources with the same Emscripten flags. No game files required.
#include <stdio.h>
#include <time.h>
#include "gpu_sw_renderer.c"

static uint16_t pixels[1024*512], input[1024*512];
static uint32_t output[1280*960];
int g_ws_bd_stretch_on, g_ws_bd_stretch_pct, g_psx_vram_dirty_tracking = 1;
int psx_ws_prim_in_backdrop(void) { return 0; }
static uint8_t dirty[512];
void gpu_vram_dirty_mark_row_impl(uint32_t y) { dirty[y] = 1; }
void gpu_vram_dirty_mark_all(void) { memset(dirty, 1, sizeof dirty); }
void gpu_vram_dirty_mark_rect(int x, int y, int w, int h) {
    (void)x; (void)w;
    for (int i = 0; i < h; ++i) dirty[(y+i)&511] = 1;
}

static unsigned digest(const void *data, size_t n) {
    const unsigned char *p = data;
    unsigned hash = 2166136261u;
    for (size_t i = 0; i < n; ++i) hash = (hash ^ p[i]) * 16777619u;
    return hash;
}

static void compare(int s) {
    sw_renderer_set_scale(s);
    sw_vram_transfer_in(0, 0, 1024, 512, input);
    memset(dirty, 0, sizeof dirty);
    for (int i = 0; i < 96; ++i) {
        int x = (i*173)%1000-30, y = (i*71)%420-15;
        int w = (i*41)%107+1, h = (i*31)%51+1;
        int page = ((i&3)<<7) | ((i*13)&31);
        sw_set_texture_filter(i%5 == 2);
        sw_set_texture_window(i%3 ? (i*13891)&0xfffff : 0);
        sw_set_mask_bits(i&1, i%7 == 0);
        sw_set_semi_transparency(i%5 == 1, i&3);
        sw_set_draw_area(3, 5, 1019, 478);
        sw_set_color_modulation(i*11&255, i*17&255, i*33&255, i%3 == 0);
        sw_draw_textured_rect(x,y,w,h,235,247,1010,333,page);
        sw_draw_textured_rect_scaled(x+3,y+18,w,h,237,47,
            i%4 ? i : 237, i%3 ? 240-i : 47,1010,333,page);
        if (i%11 == 0) sw_set_perspective_triangle(1,1.0f,0.75f,0.5f);
        sw_draw_textured_triangle(x,y,180,90,x+2,y+h,30,10,x+w,y,1,190,998,250,page);
        sw_draw_shaded_textured_triangle(x,y,2,1,0x445566,x+w,y,223,13,0xff0077,
            x+w/2,y+h,49,205,0x10fe97,1001,408,page,i%4 == 0);
        sw_draw_gouraud_triangle(x,y+h,0x1234,x+w,y,0x7766,x+3,y+h/2,0x0030);
        sw_draw_flat_rect(x,y+4,w,5,0xf528);
    }
    // Direct color, both neutral and raw. Sample the destination itself,
    // then a page that wraps across x=1023. Input includes transparent texels.
    sw_set_texture_filter(0);
    sw_set_texture_window(0);
    sw_set_semi_transparency(0,0);
    sw_set_perspective_triangle(0,1,1,1);
    for (int raw = 0; raw <= 1; ++raw) {
        sw_set_mask_bits(raw,0);
        sw_set_color_modulation(raw ? 0 : 128,128,128,raw);
        sw_draw_textured_triangle(8,10,7,10,119,10,118,10,8,80,7,80,0,0,0x100);
        sw_draw_textured_triangle(-5,90,0,0,146,90,151,0,19,155,24,65,0,0,0x19f);
    }
    // Mixed transparent, STP and masked lanes. Force perspective and affine
    // interpolation through every blend mode, including clipped SIMD tails.
    for (int i=0; i<32; ++i) {
        sw_set_mask_bits(i&1, (i>>2)&1);
        sw_set_semi_transparency(!(i&16), i&3);
        sw_set_perspective_triangle(i&8, 1, .3f, .7f);
        sw_draw_shaded_textured_triangle(30,20,0,254,0x401040,140,35,220,35,0xf03183,
            -14,75,12,80,0x883020,624,490,8|((i%3)<<7),0);
        sw_set_perspective_triangle(i&8, 1, .7f, .3f);
        sw_draw_textured_triangle(133,10,113,10,145,40,42,10,9,39,20,99,624,490,8);
    }
    // Filtered windows, UV clamps, palette and direct textures, signed
    // gradients, cutouts, both native and mirror targets and clipped tails.
    sw_set_texture_filter(1);
    for (int i=0; i<96; ++i) {
        sw_set_mask_bits(i&1, (i>>2)&1);
        sw_set_semi_transparency(!(i&16), i&3);
        sw_set_texture_window(i&32 ? (i*13891)&0xfffff : 0);
        int page = ((i%4)<<7) | ((i*7)&31);
        int x = (i*67)%352-31, y = (i*29)%223-9;
        sw_set_color_modulation(i*3&255, i*19&255, i*31&255, i&8);
        sw_set_perspective_triangle(i&8, 1, .3f, .7f);
        sw_draw_shaded_textured_triangle(x,y,0,254,0x401040,x+69,y+2,220,35,0xf03183,
            x-14,y+44,12,80,0x883020,1002,490,page,0);
        sw_set_perspective_triangle(i&8, 1, .7f, .3f);
        sw_draw_textured_triangle(x,y,113,10,x+43,y+2,42,10,x+9,y+29,20,99,624,490,page);
        sw_draw_textured_rect(x,y,35,17,236,249,624,490,page);
        sw_draw_textured_rect_scaled(x-9,y+17,41,23,255,0,i%13,240,624,490,page);
    }
    // Magnified, filtered triangles with a changing palette and overlapping
    // UV boxes. Cover uniform opaque, STP and transparent tiles as well as
    // nonuniform pages. Check clipped tails, perspective and mask writes.
    sw_set_texture_window(0);
    sw_set_draw_area(3, 5, 319, 239);
    for (int i = 0; i < 64; ++i) {
        uint16_t palette[256];
        const uint16_t uniform[] = {0, 0x4210, 0x8000, 0xffff};
        for (unsigned j = 0; j < 256; ++j)
            palette[j] = i & 4 ? (j%5 ? (uint16_t)((i+j)*1973) : 0) : uniform[i&3];
        sw_vram_transfer_in(768, 411, 256, 1, palette);
        int x = (i%4)*80-5, y = (i/4)*14;
        int page = (i & 8) ? 136 : 8;
        sw_set_mask_bits(i&1, (i>>4)&1);
        sw_set_semi_transparency(i&16, i&3);
        // Reverse each axis independently and allow partial SIMD groups.
        sw_draw_textured_rect_scaled(x-2,y+1,43+i%6,17,i&1 ? 15 : 0,i&2 ? 11 : 0,
                                     i&1 ? 0 : 15,i&2 ? 0 : 11,768,411,page);
        sw_set_perspective_triangle(i&32, 1, .6f, .9f);
        sw_set_color_modulation(128,128,128,0);
        sw_draw_textured_triangle(x,y,0,0,x+79,y,15,0,x+1,y+29,0,11,768,411,page);
        sw_set_perspective_triangle(i&32, .5f, 1, .6f);
        sw_draw_shaded_textured_triangle(x+79,y,255,244,0x802020,x+1,y+29,240,255,0xe0b010,
            x+79,y+29,255,255,0x6060f0,768,411,page,0);
    }
    sw_set_perspective_triangle(0,1,1,1);
    sw_set_mask_bits(0,0);
    sw_set_semi_transparency(0,0);
    sw_fill_rect(640,0,32,32,0x8432);
    sw_draw_textured_triangle(12,7,0,0,135,7,31,0,12,100,0,31,0,0,0x10a);
    sw_fill_rect(640,2,32,2,0x001f);
    sw_draw_textured_triangle(148,7,0,0,271,7,31,0,148,100,0,31,0,0,0x10a);
    sw_draw_textured_rect_scaled(11,133,177,73,31,31,0,0,0,0,0x10a);
    sw_draw_textured_rect_scaled(-4,97,153,36,0,0,31,31,0,0,0x10a);
    sw_set_draw_area(3, 5, 1019, 478);
    sw_set_texture_filter(0);
    sw_set_texture_window(0);
    sw_set_mask_bits(0,0);
    sw_copy_rect(70,30,77,30,163,45);  // horizontal overlap
    sw_copy_rect(2,509,16,510,68,6);    // vertical overlap and wrap
    sw_copy_rect(1001,12,12,44,70,48);
    sw_fill_rect(1001,506,89,25,0x4321);
    sw_vram_transfer_in(4,504,91,18,input);
    sw_vram_transfer_in(1013,504,43,28,input);
    memset(output, 0, sizeof output);
    sw_render_display_hires(output,1280*4,969,482,313,225);
    printf("%dx %08x %08x %08x %08x\n", s, digest(pixels,sizeof pixels),
           g_hr ? digest(g_hr,(size_t)g_hr_w*g_hr_h*2) : 0, digest(output,sizeof output),
           digest(dirty,sizeof dirty));
}

// One synthetic 320x240 frame, including both the native and scaled draw.
static void frame(int s, int i) {
    sw_fill_rect(0,0,320,240,0x1234);
    sw_draw_textured_rect(0,0,320,88,0,0,624,490,8);
    sw_draw_textured_rect_scaled(8,12,100,33,60,16,32,30,624,490,8);
    for (int j = 0; j < 40; ++j) {
        int x = (j%8)*40, y = (j/8)*32+80, page = 8 | ((j%3)<<7);
        sw_draw_textured_triangle(x,y,i,8,x+40,y,65,8,x,y+32,2,64,624,490,page);
        sw_draw_shaded_textured_triangle(x+40,y,65,8,0x808080,x,y+32,2,64,0xff7066,
            x+40,y+32,65,64,0x775544,624,490,page,0);
    }
    sw_draw_gouraud_triangle(100,178,0x7700,220,184,0x0603,155,122,0x33);
    sw_render_display_hires(output,320*s*4,0,0,320,240);
}

#ifdef TEST_WEB_DETAIL
// A small palette gives repeated neighbors, transparent cutouts, and colors
// differing only in the semi-transparency bit. Check every corner and border.
static int check_expansion(void) {
    static WebPage page;
    static uint16_t src[65536];
    const uint16_t colors[] = {0, 1, 0x1234, 0x7fff, 0x8000, 0x8001, 0x9234, 0xffff};
    unsigned state = 42;
    for (int i = 0; i < 65536; ++i) {
        state = state*1664525u + 1013904223u;
        src[i] = colors[state >> 29];
    }
    web_expand(&page, src);
    for (int y = 0; y < 512; ++y) {
        for (int x = 0; x < 512; ++x) {
            int i = (y/2)*256 + x/2;
            uint16_t c = src[i];
            if (c && x >= 2 && x < 510 && y >= 2 && y < 510 &&
                src[i-1] != src[i+1] && src[i-256] != src[i+256])
                c = web_corner(c, src[i+((x&1) ? 1 : -1)], src[i+((y&1) ? 256 : -256)]);
            if (page.hd[y*512+x] != c) {
                fprintf(stderr, "HD texture mismatch at %d,%d\n", x, y);
                return 0;
            }
        }
    }
    return 1;
}
#endif

static void setup_scene(void) {
    for (unsigned i = 0; i < 1024*512; ++i)
        input[i] = i%9 ? (uint16_t)((i*33504491u)>>8) : 0;
    sw_renderer_init(pixels);
}

#ifdef TEST_PAIRED_SPANS
#include <emscripten.h>
EMSCRIPTEN_KEEPALIVE void prep(int s, int filtered) {
    setup_scene();
    sw_renderer_set_scale(s);
    sw_vram_transfer_in(0, 0, 1024, 512, input);
    sw_set_texture_filter(filtered);
}

EMSCRIPTEN_KEEPALIVE unsigned scene(int s, int n) {
    for (int i = 0; i < n; ++i) frame(s, i);
    return digest(output, 320*240*s*s*4);
}
#else
int main(void) {
#ifdef TEST_WEB_DETAIL
    if (!check_expansion()) return 1;
#endif
    setup_scene();
    for (int s = 1; s <= 4; ++s) compare(s);
    // Disabling rewind tracking also permits native SIMD on disjoint spans.
    // Repeat the same self-sampling, clipping and palette overlap tests.
    g_psx_vram_dirty_tracking = 0;
    for (int s = 1; s <= 4; ++s) compare(s);
    sw_renderer_init(pixels);
    for (int s = 2; s <= 4; ++s) {
        sw_renderer_set_scale(s);
        sw_vram_transfer_in(0, 0, 1024, 512, input);
        for (int i = 0; i < 6; ++i) frame(s,i);
        clock_t start = clock();
        for (int i = 0; i < 24; ++i) frame(s,i);
        fprintf(stderr, "%dx mixed %.3f ms/frame\n", s,
                1000.0*(clock()-start)/(24*CLOCKS_PER_SEC));
        printf("%dx mixed %08x\n",s,digest(output,320*240*s*s*4));
        sw_set_texture_filter(1);
        for (int i = -6; i < 24; ++i) {
            if (!i) start = clock();
            frame(s,i+6);
        }
        fprintf(stderr, "%dx filtered %.3f ms/frame\n", s,
                1000.0*(clock()-start)/(24*CLOCKS_PER_SEC));
        printf("%dx filtered %08x\n", s, digest(output,320*240*s*s*4));
        // A changing set of magnified 4-bit and 8-bit textures. Include
        // both the native draw and its high-resolution mirror.
        for (int i = -6; i < 48; ++i) {
            if (!i) start = clock();
            for (int j = 0; j < 48; ++j) {
                int x = j%8*40, y = j/8*40, u = (i+6+j)%96;
                sw_draw_textured_triangle(x,y,u,0,x+40,y,u+15,0,x,y+40,u,15,
                                          624,490,8|((j&1)<<7));
            }
        }
        fprintf(stderr, "%dx magnified palette %.3f ms/frame\n", s,
                1000.0*(clock()-start)/(48*CLOCKS_PER_SEC));
        printf("%dx palette %08x\n",s,digest(g_hr,(size_t)g_hr_w*g_hr_h*2));
        // Change the starting texture column between frames. Both the
        // reference and web paths must produce the same filtered image.
        for (int i = -6; i < 32; ++i) {
            if (!i) start = clock();
            for (int j = 0; j < 25; ++j) {
                int u = (i+6+j)%96;
                sw_draw_textured_rect_scaled(j%5*64,j/5*48,64,48,u,0,u+30,22,
                                             624,490,8|((j%3)<<7));
            }
        }
        fprintf(stderr, "%dx filtered rectangle %.3f ms/frame\n", s,
                1000.0*(clock()-start)/(32*CLOCKS_PER_SEC));
        printf("%dx rectangle %08x\n",s,digest(g_hr,(size_t)g_hr_w*g_hr_h*2));
        // Exercise large stretched, reversed and clipped HUD/background quads.
        sw_set_texture_filter(0);
        sw_set_draw_area(4, 3, 319, 239);
        for (int i = -8; i < 80; ++i) {
            if (i == 0) start = clock();
            sw_draw_textured_rect_scaled(-3,0,326,240,255,0,i&7,232,624,490,8);
        }
        fprintf(stderr, "%dx scaled sprite %.3f ms/frame\n", s,
                1000.0*(clock()-start)/(80*CLOCKS_PER_SEC));
        printf("%dx sprite %08x\n",s,digest(g_hr,(size_t)g_hr_w*g_hr_h*2));
        sw_set_draw_area(0, 0, 1023, 511);
        for (int i = -8; i < 48; ++i) {
            if (i == 0) start = clock();
            sw_set_semi_transparency(1,i&3);
            sw_set_mask_bits(i&1, (i>>2)&1);
            sw_set_perspective_triangle(i&8,1,0.6f,0.8f);
            sw_draw_shaded_textured_triangle(0,0,0,0,0x401040,320,0,255,0,0xf03183,
                0,240,0,255,0x883020,624,490,8|((i%3)<<7),0);
        }
        fprintf(stderr, "%dx blended triangle %.3f ms/frame\n", s,
                1000.0*(clock()-start)/(48*CLOCKS_PER_SEC));
        printf("%dx blended %08x\n",s,digest(g_hr,(size_t)g_hr_w*g_hr_h*2));
        sw_set_semi_transparency(0,0);
        sw_set_mask_bits(0,0);
        sw_set_perspective_triangle(0,1,1,1);
    }
    // Exercise the 1x path separately. Use changing colors and positions
    // so copies and scanout have live inputs on each iteration.
    sw_renderer_set_scale(1);
    sw_renderer_init(pixels);
    clock_t start_native = 0;
    for (int i = -12; i < 300; ++i) {
        if (!i) start_native = clock();
        sw_fill_rect(900,490,320,240,(uint16_t)(i+100));
        sw_copy_rect(16,450,32,462,320,240);
        sw_render_display(output,320*4,900+(i&15),490,320,240);
    }
    fprintf(stderr, "1x fill/copy/scanout %.3f ms/frame\n",
            1000.0*(clock()-start_native)/(300*CLOCKS_PER_SEC));
    printf("1x native %08x %08x\n",digest(output,320*240*4),digest(pixels,sizeof pixels));
    return 0;
}
#endif
