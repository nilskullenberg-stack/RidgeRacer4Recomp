// Compare the browser's generated-code helpers to the pinned CPU implementation.
#include <assert.h>
#include <stdio.h>
#include "compiled-cpu.h"
#undef psx_cyc_step
#undef psx_icache_fetch

uint64_t psx_cycle_count, psx_next_service_cycle;
uint32_t g_psx_cyc_batch, g_psx_cyc_batch_limit, *g_psx_cyc_local_acc;
int g_psx_cyc_bb_defer, g_ls_replay_active, g_event_step_conservative, psx_in_device_service;
static unsigned services, slow;
void psx_devices_service_to_now(void) { ++services; }
void psx_advance_cycles_slow(uint32_t cycles) { ++slow; psx_cycle_count += cycles; }

typedef struct {
    CPUState cpu;
    uint64_t clock;
    uint32_t local, batch, limit, services, slow;
    uint32_t tags[1024];
    int active;
} Result;

static void run(Result *r, unsigned flags, unsigned steps, int optimized) {
    memset(r, 0, sizeof *r);
    CPUState *cpu = &r->cpu;
    cpu->ld_which_t = (flags & 1) ? 32 : 8;
    cpu->ld_absorb = 5;
    cpu->read_absorb_which = 4;
    memset(cpu->read_absorb, 1, sizeof cpu->read_absorb);
    cpu->read_absorb[0] = 3;
    cpu->read_absorb[4] = flags & 2;
    g_psx_cyc_bb_defer = !!(flags & 4);
    psx_in_device_service = !!(flags & 8);
    g_ls_replay_active = !!(flags & 16);
    g_event_step_conservative = !!(flags & 32);
    g_psx_cyc_local_acc = (flags & 64) ? &r->local : NULL;
    g_psx_cyc_batch = (flags & 128) ? UINT32_MAX : 0;
    g_psx_cyc_batch_limit = 0;
    psx_cycle_count = services = slow = 0;
    psx_next_service_cycle = 5;
    psx_icache_reset();
    g_psx_icache_active = (int)(flags >> 8) - 1;
    const uint32_t pcs[] = {0x80010004u, 0x80010008u, 0x80010000u,
                            0x80011000u, 0x80010000u, 0xbfc10000u};
    const uint32_t masks[] = {0u, 1u, 0x10u, 0x300u, 0x80000001u, 0xffffffffu};
    assert(steps <= sizeof pcs / sizeof *pcs);
    for (unsigned i = 0; i < steps; ++i) {
        if (optimized) {
            web_cyc_step(cpu, masks[i]);
            web_icache_fetch(cpu, pcs[i]);
        } else {
            psx_cyc_step(cpu, masks[i]);
            psx_icache_fetch(cpu, pcs[i]);
        }
    }
    r->clock = psx_cycle_count;
    r->batch = g_psx_cyc_batch;
    r->limit = g_psx_cyc_batch_limit;
    r->services = services;
    r->slow = slow;
    r->active = g_psx_icache_active;
    memcpy(r->tags, g_psx_icache_tv, sizeof r->tags);
    g_psx_cyc_local_acc = NULL;
}

int main(void) {
    for (unsigned flags = 0; flags < 3 * 256; ++flags) {
        Result expected, actual;
        // Compare every prefix so a later miss cannot mask a wrong hit.
        for (unsigned steps = 1; steps <= 6; ++steps) {
            run(&expected, flags, steps, 0);
            run(&actual, flags, steps, 1);
            assert(memcmp(&expected, &actual, sizeof actual) == 0);
        }
    }
    puts("CPU timing and instruction cache matched in 768 cases.");
}
