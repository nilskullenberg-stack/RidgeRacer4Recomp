// Compare packed software frames for the GPU presenters. Keep the snapshot
// in Wasm so the CPU can compare 16 pixels at a time without crossing into
// JS per row. SDL, padded inputs and larger surfaces retain their own paths.
#include <emscripten.h>
#include <wasm_simd128.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { unsigned x, y, width, height; } Rect;

static inline v128_t different(const uint32_t *a, const uint32_t *b) {
    return wasm_v128_xor(wasm_v128_load(a), wasm_v128_load(b));
}

static inline int same16(const uint32_t *a, const uint32_t *b) {
    v128_t lo = wasm_v128_or(different(a, b), different(a+4, b+4));
    v128_t hi = wasm_v128_or(different(a+8, b+8), different(a+12, b+12));
    return !wasm_v128_any_true(wasm_v128_or(lo, hi));
}

// Return the length of the common prefix or suffix, including short tails.
// Never read beyond the row or the end of the frame.
static inline unsigned margin(const uint32_t *a, const uint32_t *b,
                              unsigned count, int reverse) {
    unsigned n = 0;
    while (n + 16 <= count) {
        unsigned i = reverse ? count - n - 16 : n;
        if (!same16(a+i, b+i)) break;
        n += 16;
    }
    while (n + 4 <= count) {
        unsigned i = reverse ? count - n - 4 : n;
        if (wasm_v128_any_true(different(a+i, b+i))) break;
        n += 4;
    }
    while (n < count) {
        unsigned i = reverse ? count - n - 1 : n;
        if (a[i] != b[i]) break;
        ++n;
    }
    return n;
}

// One active GPU surface per runtime. A null source releases its snapshot.
// The caller reads the returned rectangle synchronously before the next draw.
EMSCRIPTEN_KEEPALIVE const Rect *web_scanout_changes(
        const uint32_t *src, unsigned w, unsigned h, int first) {
    static Rect box;
    static uint32_t *last;
    static unsigned capacity, width, height;
    if (!src) {
        free(last);
        last = NULL;
        capacity = width = height = 0;
        return NULL;
    }
    if (!w || !h || w > 1310720u / h) return NULL;
    unsigned count = w*h;
    if (count > capacity) {
        uint32_t *next = realloc(last, count * sizeof(*last));
        if (!next) return NULL;
        last = next;
        capacity = count;
    }
    unsigned left = 0, right = w, top = 0, bottom = h;
    if (!first && w == width && h == height) {
        unsigned start = margin(src, last, count, 0);
        if (start == count) {
            box = (Rect){0};
            return &box;
        }
        unsigned end = count - margin(src+start, last+start, count-start, 1);
        top = start / w;
        bottom = (end-1) / w + 1;
        left = start % w;
        right = (end-1) % w + 1;
        // The first and last changed rows bound the vertical extent.
        // Check only the still-clean left and right margins of other rows.
        for (unsigned y = bottom-1; y > top && left; --y)
            left = margin(src+y*w, last+y*w, left, 0);
        for (unsigned y = top; y+1 < bottom && right < w; ++y)
            right = w - margin(src+y*w+right, last+y*w+right, w-right, 1);
    }
    width = w;
    height = h;
    box = (Rect){left, top, right-left, bottom-top};
    if (2*box.width < w) {
        for (unsigned y = top; y < bottom; ++y)
            memcpy(last+y*w+left, src+y*w+left, box.width * sizeof(*last));
    } else {
        memcpy(last+top*w, src+top*w, box.height*w * sizeof(*last));
    }
    return &box;
}
