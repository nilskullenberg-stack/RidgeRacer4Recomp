#include "psx_fiber.h"
#include <emscripten/fiber.h>
#include <stdlib.h>

// Each suspended fiber owns a separate Asyncify rewind stack.
typedef struct {
    emscripten_fiber_t context;
    _Alignas(16) unsigned char rewind[65536];
    void *stack;
} WebFiber;

static WebFiber main_fiber;
static WebFiber *current;

psx_fiber_t psx_fiber_convert_thread(void) {
    if (!current) {
        current = &main_fiber;
        emscripten_fiber_init_from_current_context(
            &current->context, current->rewind, sizeof current->rewind);
    }
    return current;
}

psx_fiber_t psx_fiber_current(void) {
    return current;
}

psx_fiber_t psx_fiber_create(size_t size, psx_fiber_entry entry, void *arg) {
    WebFiber *fiber = aligned_alloc(16, sizeof *fiber);
    if (!fiber) return NULL;
    fiber->stack = aligned_alloc(16, size);
    if (!fiber->stack) {
        free(fiber);
        return NULL;
    }
    emscripten_fiber_init(&fiber->context, entry, arg, fiber->stack, size,
                          fiber->rewind, sizeof fiber->rewind);
    return fiber;
}

void psx_fiber_switch(psx_fiber_t target) {
    if (!target || target == current) return;
    WebFiber *from = current;
    current = target;
    emscripten_fiber_swap(&from->context, &current->context);
}

void psx_fiber_destroy(psx_fiber_t handle) {
    WebFiber *fiber = handle;
    if (!fiber || fiber == &main_fiber || fiber == current) return;
    free(fiber->stack);
    free(fiber);
}
