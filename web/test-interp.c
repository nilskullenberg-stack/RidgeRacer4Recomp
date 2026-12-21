// Exercise the disc-only ALU using the configured runtime's real decoder fields.
#include <assert.h>
#include <stdio.h>
#include "dirty_ram_interp.c"

uint64_t psx_cycle_count, psx_next_service_cycle;
uint32_t g_psx_cyc_batch, g_psx_cyc_batch_limit;
uint64_t g_psx_cycle_fast_limit;
int g_event_step_conservative, psx_in_device_service;
void psx_devices_service_to_now(void) { assert(0 && "unexpected device deadline"); }
void psx_advance_cycles_slow(uint32_t cycles) { (void)cycles; assert(0 && "unexpected slow path"); }
uint32_t g_psx_icache_tv[1024];
int g_psx_icache_active;
static int pgxp, backdrop, angle, bias;
int pgxp_enabled(void) { return pgxp; }
int psx_ws_backdrop_preload(void) { return backdrop; }
int psx_ws_angle_site(uint32_t pc, uint32_t insn, uint32_t *out) { return angle; }
int psx_ws_is_cull_bias_site(uint32_t pc) { return bias; }

int psx_ws_is_cull_negsub_site(uint32_t pc) { return bias; }
int psx_ws_is_signed_x_bound_site(uint32_t pc, uint32_t insn) { return bias; }

static int hook;
int psx_ws_aspect_cone_site(CPUState *cpu, uint32_t pc, uint32_t insn, uint32_t value, uint32_t *out) {
    assert(!out);
    return hook == 1;
}
int psx_ws_cull_keep_site(uint32_t pc, uint32_t insn, uint32_t value, uint32_t *out) {
    assert(!out);
    return hook == 2;
}
int psx_ws_is_cull_slti_lower_site(uint32_t pc) { return hook == 3; }
int psx_ws_is_cull_slti_site(uint32_t pc) { return hook == 4; }
int psx_ws_is_cull_vxrange_site(uint32_t pc) { return hook == 5; }
int psx_ws_is_cull_range_site(uint32_t pc) { return hook == 6; }
int psx_ws_is_cull_depth_site(uint32_t pc) { return hook == 7; }
int psx_ws_auto_cull_on(void) { return hook == 8; }

static uint8_t ram[2 << 20];
uint8_t *g_psx_ram = ram;
int g_psx_load_delay = 1, g_psx_cyc_bb_defer;
uint32_t *g_psx_cyc_local_acc;
volatile int g_ds_recording;
int psx_load_delay_enabled(void) { assert(0); return 0; }
uint32_t psx_cyc_load_word_slow(CPUState *cpu, uint32_t addr, uint32_t rt, uint32_t mask) {
    assert(0);
    return 0;
}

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
            {reg | 4, b << (a & 31)}, {reg | 6, b >> (a & 31)},
            {reg | 7, (uint32_t)((int32_t)b >> (a & 31))},
            {reg | 33, a + b}, {reg | 35, a - b}, {reg | 36, a & b}, {reg | 37, a | b},
            {reg | 38, a ^ b}, {reg | 39, ~(a | b)},
            {reg | 42, (int32_t)a < (int32_t)b}, {reg | 43, a < b},
            {arg | (10u << 26), (int32_t)a < (int16_t)imm},
            {arg | (11u << 26), a < (uint32_t)(int16_t)imm},
            {arg | (9u << 26), a + (int16_t)imm}, {arg | (12u << 26), a & imm},
            {arg | (13u << 26), a | imm}, {arg | (14u << 26), a ^ imm},
            {arg | (15u << 26), imm << 16}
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
    // Check every register pairing, including $zero, load cancellation,
    // mirrored RAM, absorbed cycles, batches and device deadline fallback.
    for (unsigned i = 0; i < 16384; ++i) {
        unsigned rs = i & 31, rt = (i >> 5) & 31;
        uint32_t addr = 0x80000000u | (random_word() & 0x7ffffcu);
        uint32_t data = random_word();
        memcpy(ram + (addr & 0x1fffffu), &data, 4);
        cpu = before;
        cpu.ld_which_t = (i & 1024) ? rt : i % 33;
        cpu.read_absorb[cpu.read_absorb_which] = (i >> 11) & 1;
        CPUState ref = cpu;
        unsigned pending = (i & 4096) ? i % 32 + 1 : 0;
        unsigned room = pending + ((i & 8192) ? 8 : 40);
        psx_cycle_count = 100;
        psx_next_service_cycle = 100 + room;
        g_psx_cyc_batch = pending;
        unsigned limit = pending ? (room < 64 ? room : 64) : 0;
        g_psx_cyc_batch_limit = limit;
        int handled = web_try_load(&cpu, addr, rs, rt);
        assert(handled == !(i & 8192));
        unsigned sum = g_psx_cyc_batch, end_limit = g_psx_cyc_batch_limit;
        g_psx_cyc_batch = pending;
        g_psx_cyc_batch_limit = limit;
        if (handled) {
            ref.gpr[rt] = psx_cyc_load_word(&ref, addr, rt, 1u << rs);
            ref.gpr[0] = 0;
        }
        assert(psx_cycle_count == 100 && sum == g_psx_cyc_batch &&
               end_limit == g_psx_cyc_batch_limit && !memcmp(&ref, &cpu, sizeof cpu));
        assert(psx_cyc_dep_res_mask((43u << 26) | (rs << 21) | (rt << 16)) ==
               ((1u << rs) | (1u << rt)));
    }
    g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    cpu = before;
    psx_next_service_cycle = 164;
    int *load_gates[] = {&g_ls_mode, &g_ls_replay_active, &g_event_step_conservative,
                         &psx_in_device_service, &g_psx_cyc_bb_defer};
    for (unsigned k = 0; k < sizeof load_gates / sizeof *load_gates; ++k) {
        *load_gates[k] = 1;
        assert(!web_try_load(&cpu, 0x80100000, 1, 2));
        *load_gates[k] = 0;
    }
    g_ds_recording = 1;
    assert(!web_try_load(&cpu, 0x80100000, 1, 2));
    g_ds_recording = 0;
    g_psx_load_delay = 0;
    assert(!web_try_load(&cpu, 0x80100000, 1, 2));
    g_psx_load_delay = 1;
    uint32_t local = 0;
    g_psx_cyc_local_acc = &local;
    assert(!web_try_load(&cpu, 0x80100000, 1, 2));
    g_psx_cyc_local_acc = NULL;
    assert(!local && !g_psx_cyc_batch && !g_psx_cyc_batch_limit &&
           psx_cycle_count == 100 && !memcmp(&cpu, &before, sizeof cpu));
    psx_next_service_cycle = 102;
    puts("16,384 RAM load and store dependency checks passed.");
    // Refusals leave the original decoder a clean state.
    int *gates[] = {&pgxp, &backdrop, &angle, &bias, &s_ld_pend_armed,
                    &g_event_step_conservative, &g_precise_mode, &g_ls_replay_active};
    before.read_absorb[before.read_absorb_which] = 0;
    cpu = before;
    psx_cycle_count = 100;
    for (unsigned k = 0; k < sizeof gates / sizeof *gates; ++k) {
        *gates[k] = 1;
        assert(!web_try_alu(&cpu, pc, 0x24420001));
        *gates[k] = 0;
    }
    assert(!web_try_alu(&cpu, pc, 0x03e00008)); // jr ra
    assert(!web_try_alu(&cpu, pc, 0x8d4d0000)); // lw
    for (hook = 1; hook <= 8; ++hook) {
        if (hook <= 2) assert(!web_try_alu(&cpu, pc, 0x0043202a));
        if (hook == 2) assert(!web_try_alu(&cpu, pc, 0x0043202b));
        if (hook != 5 && hook != 6) assert(!web_try_alu(&cpu, pc, 0x2864ffff));
        if (hook == 2 || hook >= 5) assert(!web_try_alu(&cpu, pc, 0x2c64ffff));
        assert(psx_cycle_count == 100 && !memcmp(&cpu, &before, sizeof cpu));
    }
    hook = 0;
    bias = 1;
    assert(!web_try_alu(&cpu, pc, 0x00020823));
    assert(!web_try_alu(&cpu, pc, 0x3c028000));
    bias = 0;
    *tag = 0;
    assert(!web_try_alu(&cpu, pc, 0x24420001));
    *tag = pc;
    g_psx_cyc_batch = 1;
    assert(!web_try_alu(&cpu, pc, 0x24420001));
    g_psx_cyc_batch = 0;
    psx_next_service_cycle = 101;
    assert(!web_try_alu(&cpu, pc, 0x24420001));
    assert(!memcmp(&before, &cpu, sizeof cpu) && psx_cycle_count == 100);
    // Compare the clock and load interlock with the real decoder path.
    // At equality, leave everything untouched for device service.
    const uint32_t word = 0x24420001;
    for (unsigned batch = 1; batch < 64; ++batch) {
        for (unsigned absorbed = 0; absorbed <= 1; ++absorbed) {
            for (unsigned room = batch; room <= batch + 2; ++room) {
                cpu = before;
                cpu.read_absorb[cpu.read_absorb_which] = absorbed;
                CPUState ref = cpu;
                psx_cycle_count = 100;
                psx_next_service_cycle = 100 + room;
                g_psx_cyc_batch = batch;
                g_psx_cyc_batch_limit = 64;
                int handled = web_try_alu(&cpu, pc, word);
                if (!handled) {
                    assert(room <= batch + 1 && (!absorbed || room == 1));
                    assert(!memcmp(&cpu, &ref, sizeof cpu));
                    assert(psx_cycle_count == 100 && g_psx_cyc_batch == batch &&
                           g_psx_cyc_batch_limit == 64);
                    continue;
                }
                uint64_t cycles = psx_cycle_count;
                unsigned pending = g_psx_cyc_batch, limit = g_psx_cyc_batch_limit;
                psx_cycle_count = 100;
                g_psx_cyc_batch = batch;
                g_psx_cyc_batch_limit = 64;
                interp_cyc_step(&ref, psx_cyc_dep_res_mask(word));
                ++ref.gpr[2];
                assert(!memcmp(&cpu, &ref, sizeof cpu));
                assert(cycles == psx_cycle_count && pending == g_psx_cyc_batch &&
                       limit == g_psx_cyc_batch_limit);
            }
        }
    }
    puts("86,016 integer operations, batch timing and fallback gates passed.");
}
