// Exercise the disc-only ALU using the configured runtime's real decoder fields.
#include <assert.h>
#include <stdio.h>
#include "dirty_ram_interp.c"

uint64_t psx_cycle_count, psx_next_service_cycle;
uint32_t g_psx_cyc_batch;
int g_event_step_conservative;
uint32_t g_psx_icache_tv[1024];
int g_psx_icache_active;
static int pgxp, backdrop, angle, bias;
int pgxp_enabled(void) { return pgxp; }
int psx_ws_backdrop_preload(void) { return backdrop; }
int psx_ws_angle_site(uint32_t pc, uint32_t insn, uint32_t *out) { return angle; }
int psx_ws_is_cull_bias_site(uint32_t pc) { return bias; }

static uint32_t random_word(void) {
    static uint32_t seed = 77;
    return seed = seed * 1664525u + 1013904223u;
}

int main(void) {
    const uint32_t pc = 0x8007d8f4;
    uint32_t *tag = &g_psx_icache_tv[(pc & 0xffc) >> 2];
    *tag = pc;
    g_psx_icache_active = 1;
    psx_next_service_cycle = 102;
    CPUState before = {0}, cpu;
    for (int i = 0; i < 4096; ++i) {
        for (int j = 1; j < 32; ++j) before.gpr[j] = random_word();
        for (unsigned j = 0; j < sizeof before.read_absorb; ++j)
            before.read_absorb[j] = random_word() >> 29;
        before.read_absorb_which = random_word() >> 27;
        before.ld_which_t = i % 33;
        before.ld_absorb = i % 6;
        unsigned rs = random_word() >> 27, rt = random_word() >> 27;
        unsigned rd = random_word() >> 27, sh = random_word() >> 27;
        uint32_t a = before.gpr[rs], b = before.gpr[rt];
        uint32_t reg = (rs << 21) | (rt << 16) | (rd << 11) | (sh << 6);
        uint32_t imm = random_word() & 65535u;
        uint32_t arg = (rs << 21) | (rt << 16) | imm;
        uint32_t ops[][2] = {
            {reg, b << sh}, {reg | 2, b >> sh}, {reg | 3, (uint32_t)((int32_t)b >> sh)},
            {reg | 33, a + b}, {reg | 36, a & b}, {reg | 37, a | b},
            {reg | 38, a ^ b}, {reg | 39, ~(a | b)},
            {arg | (9u << 26), a + (int16_t)imm}, {arg | (12u << 26), a & imm},
            {arg | (13u << 26), a | imm}, {arg | (14u << 26), a ^ imm}
        };
        for (unsigned k = 0; k < sizeof ops / sizeof *ops; ++k) {
            uint32_t word = ops[k][0];
            cpu = before;
            psx_cycle_count = 100;
            assert(web_try_alu(&cpu, pc, word));
            CPUState ref = before;
            uint8_t *credit = &ref.read_absorb[ref.read_absorb_which];
            assert(psx_cycle_count == (*credit ? 100 : 101));
            if (*credit) --*credit;
            psx_cyc_deps(&ref, psx_cyc_dep_res_mask(word));
            psx_cyc_lds(&ref);
            ref.gpr[word >> 26 ? rt : rd] = ops[k][1];
            ref.gpr[0] = 0;
            assert(!memcmp(&ref, &cpu, sizeof cpu));
        }
    }
    // Refusals leave the original decoder a clean state.
    int *gates[] = {&pgxp, &backdrop, &angle, &bias, &s_ld_pend_armed,
                    &g_event_step_conservative, &g_precise_mode, &g_ls_replay_active};
    cpu = before;
    psx_cycle_count = 100;
    for (unsigned k = 0; k < sizeof gates / sizeof *gates; ++k) {
        *gates[k] = 1;
        assert(!web_try_alu(&cpu, pc, 0x24420001));
        *gates[k] = 0;
    }
    assert(!web_try_alu(&cpu, pc, 0x03e00008)); // jr ra
    assert(!web_try_alu(&cpu, pc, 0x8d4d0000)); // lw
    *tag = 0;
    assert(!web_try_alu(&cpu, pc, 0x24420001));
    *tag = pc;
    g_psx_cyc_batch = 1;
    assert(!web_try_alu(&cpu, pc, 0x24420001));
    g_psx_cyc_batch = 0;
    psx_next_service_cycle = 101;
    assert(!web_try_alu(&cpu, pc, 0x24420001));
    assert(!memcmp(&before, &cpu, sizeof cpu) && psx_cycle_count == 100);
    puts("49,152 integer operations and fallback gates passed.");
}
