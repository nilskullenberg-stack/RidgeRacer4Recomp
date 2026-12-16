// No compiled game entries. The pinned runtime interprets live disc-loaded
// RAM for clean game-text misses, including pages populated by CD DMA.
#include "psx_runtime.h"

int psx_game_address_in_text(uint32_t addr) {
    // US boot executable range from game.toml, including KSEG aliases.
    return (addr & 0x1fffffffu) - 0x10000u < 0x9c000u;
}
int psx_game_text_native_ok(uint32_t addr) { (void)addr; return 0; }
int psx_game_text_native_ok_full(uint32_t addr) { (void)addr; return 0; }
int psx_game_is_function_entry(uint32_t addr) { (void)addr; return 0; }
int psx_dispatch_game_compiled(CPUState *cpu, uint32_t addr) {
    (void)cpu;
    (void)addr;
    return 0;
}
