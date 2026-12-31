// Check the actual memory barrier used by straight-line RAM stores.
#include <assert.h>
#include <stdio.h>
#include "memory.c"

uint32_t g_dirty_ram_exec_page_bitmap[DIRTY_RAM_BITMAP_WORDS];
void (*g_overlay_flush_pending_cycles)(void);
static void flush(void) { assert(0); }
uint32_t g_debug_last_store_pc, g_dma_initiator_pc;
int g_dma_exec_depth, g_ram_read_watch_active;
static unsigned traced, captured, expected_width, expected_addr, expected_value;
void parity_trace_note_write(uint32_t addr, uint32_t width, uint32_t pc) {
    assert(addr == expected_addr && width == expected_width && pc == 0x80020000);
    ++traced;
}
int card_data_writes_check(uint32_t addr, uint32_t value, uint8_t width) {
    assert(addr == expected_addr && value == expected_value && width == expected_width);
    ++captured;
    return 0;
}

int main(void) {
    uint32_t addr = 0x80210000u;  // First RAM mirror.
    assert(web_plain_store_allowed(addr));
    assert(!web_plain_store_allowed(0x8000fffcu));
    assert(!web_plain_store_allowed(0xc0010000u));
    assert(!web_plain_store_allowed(0x1f801800u));
    assert(!web_plain_store_allowed(0x1f800400u));
    assert(!web_plain_store_allowed(0xdf800000u));
    assert(!web_plain_store_allowed(D44_PHYS));
    uint32_t sr = 0x10000;
    memory_set_sr_ptr(&sr);
    assert(!web_plain_store_allowed(addr));
    assert(!web_plain_store_allowed(0x1f800000));
    sr = 0;
    g_overlay_flush_pending_cycles = flush;
    assert(!web_plain_store_allowed(addr));
    assert(!web_plain_store_allowed(0x9f8003fc));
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
    expected_width = 4;
    expected_addr = 0x10000;
    expected_value = 0xabcdef01;
    web_plain_store(addr, 0xabcdef01, 4);
    assert(g_guest_store_count == 1 && traced == 1 && captured == 1);
    assert(read_ram_word(0x10000) == 0xabcdef01);
    expected_width = 2;
    expected_addr += 2;
    expected_value = 0x4321;
    web_plain_store(addr + 2, 0x12344321, 2);
    assert(read_ram_word(0x10000) == 0x4321ef01);
    expected_width = 1;
    expected_addr++;
    expected_value = 0x76;
    web_plain_store(addr + 3, 0x12345676, 1);
    assert(read_ram_word(0x10000) == 0x7621ef01);
    assert(g_guest_store_count == 3 && traced == 3 && captured == 3);
    assert(web_plain_byte_allowed());
    ++g_dma_exec_depth;
    assert(!web_plain_byte_allowed());
    --g_dma_exec_depth;
    g_ram_read_watch_active = 1;
    assert(!web_plain_byte_allowed());
    assert(web_plain_store_allowed(0x1f8003fc));
    assert(web_plain_store_allowed(0x9f8003fe));
    assert(web_plain_store_allowed(0xbf8003ff));
    web_plain_store(0x1f8003fc, 0x11223344, 4);
    web_plain_store(0x9f8003fe, 0x5566, 2);
    web_plain_store(0xbf8003ff, 0x77, 1);
    uint32_t last;
    memcpy(&last, scratchpad + 1020, 4);
    assert(last == 0x77663344 && g_guest_store_count == 6 && traced == 3 && captured == 3);
    puts("RAM mirror, observer and write barrier checks passed.");
}
