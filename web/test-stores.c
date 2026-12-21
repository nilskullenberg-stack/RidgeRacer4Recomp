// Check the actual memory barrier used by straight-line RAM stores.
#include <assert.h>
#include <stdio.h>
#include "memory.c"

uint32_t g_dirty_ram_exec_page_bitmap[DIRTY_RAM_BITMAP_WORDS];
void (*g_overlay_flush_pending_cycles)(void);
static void flush(void) { assert(0); }
uint32_t g_debug_last_store_pc, g_dma_initiator_pc;
int g_dma_exec_depth;
static unsigned traced, captured;
void parity_trace_note_write(uint32_t addr, uint32_t width, uint32_t pc) {
    assert(addr == 0x10000 && width == 4 && pc == 0x80020000);
    ++traced;
}
int card_data_writes_check(uint32_t addr, uint32_t value, uint8_t width) {
    assert(addr == 0x10000 && value == 0xabcdef01 && width == 4);
    ++captured;
    return 0;
}

int main(void) {
    uint32_t addr = 0x80210000u;  // First RAM mirror.
    assert(web_plain_store_allowed(addr));
    assert(!web_plain_store_allowed(0x8000fffcu));
    assert(!web_plain_store_allowed(0xc0010000u));
    assert(!web_plain_store_allowed(0x1f801800u));
    assert(!web_plain_store_allowed(D44_PHYS));
    uint32_t sr = 0x10000;
    memory_set_sr_ptr(&sr);
    assert(!web_plain_store_allowed(addr));
    sr = 0;
    g_overlay_flush_pending_cycles = flush;
    assert(!web_plain_store_allowed(addr));
    g_overlay_flush_pending_cycles = NULL;
    text_ref_image = ram;
    text_ref_lo = 0x10000;
    text_ref_hi = 0x11000;
    assert(!web_plain_store_allowed(addr));
    text_ref_image = NULL;
    overlay_watch_bitmap[0] = 1u << 16;
    assert(!web_plain_store_allowed(addr));
    overlay_watch_bitmap[0] = 0;
    g_dirty_ram_exec_page_bitmap[0] = 1u << 16;
    assert(!web_plain_store_allowed(addr));
    g_dirty_ram_exec_page_bitmap[0] = 0;
    assert(web_plain_store_allowed(addr));
    g_debug_last_store_pc = 0x80020000;
    web_plain_store(addr, 0xabcdef01);
    assert(g_guest_store_count == 1 && traced == 1 && captured == 1);
    assert(read_ram_word(0x10000) == 0xabcdef01);
    puts("RAM mirror, observer and write barrier checks passed.");
}
