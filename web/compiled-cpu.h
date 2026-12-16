#pragma once
#include "cpu_state.h"

#if defined(PSX_ENABLE_BLOCK_CYCLES) && !defined(PSX_COSIM) && !defined(PSX_OVERLAY_DLL_BUILD)
/* A generated instruction normally runs inside a deferred basic block.
 * Specialize just the one-cycle charge, keeping the dependency and load
 * interlocks in upstream order. Keep one copy per shard instead of expanding
 * the full timing machinery (including Asyncify) at every instruction. */
static __attribute__((noinline)) void web_cyc_base(CPUState *cpu) {
    uint8_t *credit = &cpu->read_absorb[cpu->read_absorb_which];
    if (*credit) {
        --*credit;
    } else if (!(g_ls_replay_active | g_event_step_conservative | psx_in_device_service) &&
               !g_psx_cyc_local_acc && g_psx_cyc_bb_defer > 0 && g_psx_cyc_batch != UINT32_MAX) {
        ++g_psx_cyc_batch;
    } else {
        psx_cyc_charge(1u);
    }
}

/* The emitter supplies a literal mask per instruction. Let Clang fold the
 * dependency walk to fixed offsets without duplicating the charge logic. */
static inline __attribute__((always_inline)) void web_cyc_step(CPUState *cpu, uint32_t mask) {
    web_cyc_base(cpu);
    psx_cyc_deps(cpu, mask);
    psx_cyc_lds(cpu);
}

/* A valid, matching word tag costs zero cycles and preserves load credit.
 * Use the shared refill path for initialization, misses and uncached fetches,
 * including its special handling of transactional replay. */
static inline void web_icache_fetch(CPUState *cpu, uint32_t addr) {
    if (g_psx_icache_active < 0 || g_psx_icache_tv[(addr & 0xffcu) >> 2] != addr)
        psx_icache_fetch_miss(cpu, addr);
}

#define psx_cyc_step web_cyc_step
#define psx_icache_fetch web_icache_fetch
#endif
