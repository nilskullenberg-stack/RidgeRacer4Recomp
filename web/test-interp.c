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

int psx_ws_is_cull_plane_nx_site(uint32_t pc) { return bias; }
int psx_ws_is_cull_xclip_load_site(uint32_t pc) { return bias; }
uint32_t g_debug_last_store_pc;
void psx_write_word(uint32_t addr, uint32_t value) { assert(0); }
int web_plain_store_allowed(uint32_t addr) { return addr == 0x8007d808; }
void psx_write_half(uint32_t addr, uint16_t value) { assert(0); }
void psx_write_byte(uint32_t addr, uint8_t value) { assert(0); }
int psx_ws_is_backdrop_site(uint32_t pc) { return bias; }
static int watch, overlay;
int web_plain_byte_allowed(void) { return !watch; }
int overlay_loader_is_candidate(uint32_t phys) { return overlay; }
int dirty_ram_is_dirty(uint32_t phys) { return phys < 0x200000; }
void web_plain_store(uint32_t addr, uint32_t value, unsigned width) {
    assert(web_plain_store_allowed(addr));
    memcpy(g_psx_ram + (addr & 0x1fffffu), &value, width);
}

static uint8_t scratch[1024];
uint8_t *memory_get_scratchpad_ptr(void) { return scratch; }
static uint8_t ram[2 << 20];
uint8_t *g_psx_ram = ram;
uint8_t *memory_get_ram_ptr(void) { return ram; }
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

static unsigned web_run_linear(CPUState *cpu, uint32_t pc, uint32_t insn,
                               uint32_t stop, unsigned budget) {
    return web_run_block(cpu, pc, insn, stop, budget, NULL);
}

static int web_try_alu(CPUState *cpu, uint32_t pc, uint32_t insn) {
    if (op_field(insn) >= 0x20) return 0;
    return web_run_linear(cpu, pc, insn, 0, 1);
}

static void check_runs(void) {
    const uint32_t pc = 0x8007d800, inc = 0x24420001;
    const uint32_t ops[] = {inc, inc, 0x28430003, 0x00431021, 0x1000ffff};
    uint8_t *code = ram + (pc & 0x1fffffu);
    memcpy(code, ops, sizeof ops);
    for (unsigned i = 0; i < 5; ++i)
        g_psx_icache_tv[((pc >> 2) + i) & 1023] = pc + 4*i;
    g_psx_icache_active = 1;
    g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    CPUState start = {0};
    start.ld_which_t = 32;
    for (unsigned stop = 1; stop <= 5; ++stop)
        for (unsigned budget = 1; budget <= 5; ++budget)
            for (unsigned room = 1; room <= 6; ++room) {
                CPUState cpu = start, ref = start;
                psx_cycle_count = 100;
                psx_next_service_cycle = 100 + room;
                unsigned done = web_run_linear(&cpu, pc, inc, pc + 4*stop, budget);
                assert(done <= 4 && psx_cycle_count == 100 + done);
                psx_cycle_count = 100;
                unsigned n = 0;
                while (n < stop && n < budget && n < 4 && n + 1 < room) {
                    assert(web_try_alu(&ref, pc + 4*n, ops[n]));
                    ++n;
                }
                assert(done == n && !memcmp(&ref, &cpu, sizeof cpu));
            }

    CPUState cpu = start;
    psx_cycle_count = 100;
    psx_next_service_cycle = 200;
    g_psx_icache_tv[((pc >> 2) + 2) & 1023] = 0;
    assert(web_run_linear(&cpu, pc, inc, 0, 8) == 2 && cpu.gpr[2] == 2);
    g_psx_icache_active = 0;
    // A modified instruction must be fetched anew on the next visit.
    uint32_t replacement = 0x24420005;
    memcpy(code + 4, &replacement, 4);
    assert(web_run_linear(&cpu, pc, inc, 0, 8) == 4 && cpu.gpr[2] == 8);
    // Do not absorb custom stores, cross pages or advance beyond a delay slot.
    replacement = 0xad420000;
    memcpy(code + 4, &replacement, 4);
    assert(web_run_linear(&cpu, pc, inc, 0, 8) == 1);
    assert(web_run_linear(&cpu, pc + 0x7fc, inc, 0, 8) == 1);
    assert(web_run_linear(&cpu, pc, inc, 0, 1) == 1 && cpu.gpr[2] == 11);
    // SW writes the following instruction. Respect the new instruction and
    // then stop before the branch. Check the reversed case with a RAM load.
    uint32_t block[] = {inc, 0xad490008, 0x1000ffff, 0x1000ffff};
    memcpy(code, block, sizeof block);
    cpu.write_word = psx_write_word;
    cpu.gpr[10] = pc;
    cpu.gpr[9] = inc;
    assert(web_run_linear(&cpu, pc, inc, 0, 8) == 3 && cpu.gpr[2] == 13);
    assert(g_debug_last_store_pc == pc + 4 && fetch_word(pc & 0x1fffff) == inc);
    block[1] = 0x8d490008;
    memcpy(code, block, sizeof block);
    assert(web_run_linear(&cpu, pc, inc, 0, 8) == 2 && cpu.gpr[9] == block[2]);
    g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    block[1] = 0xad490008;
    memcpy(code, block, sizeof block);
    CPUState ref = cpu;
    const uint32_t rejected[] = {pc + 1, 0x1f801800, 0x80030000};
    for (unsigned i = 0; i < 3; ++i) {
        cpu.gpr[10] = ref.gpr[10] = rejected[i];
        uint64_t cycles = psx_cycle_count;
        assert(!web_run_linear(&cpu, pc + 4, block[1], 0, 1));
        assert(psx_cycle_count == cycles && !memcmp(&cpu, &ref, sizeof cpu));
    }
    // A run may begin with SW or LW. Cache misses and pending writeback
    // must instead leave the first instruction for the single-step path.
    cpu = start;
    cpu.write_word = psx_write_word;
    cpu.gpr[10] = pc;
    cpu.gpr[9] = 55;
    ref = cpu;
    uint64_t cycles = psx_cycle_count;
    s_ld_pend_armed = 1;
    assert(!web_run_linear(&cpu, pc, block[1], 0, 1));
    s_ld_pend_armed = 0;
    g_psx_icache_active = 1;
    assert(!web_run_linear(&cpu, pc + 8, 0x8d490008, 0, 1));
    g_psx_icache_active = 0;
    assert(cycles == psx_cycle_count && !memcmp(&cpu, &ref, sizeof cpu));
    assert(web_run_linear(&cpu, pc, block[1], 0, 1) == 1);
    assert(fetch_word((pc & 0x1fffff) + 8) == 55);
    cpu.gpr[9] = 0;
    assert(web_run_linear(&cpu, pc, 0x8d490008, 0, 1) == 1);
    assert(cpu.gpr[9] == 55 && g_psx_cyc_batch > 0);
    puts("Linear run boundaries, timing and code replacement passed.");
}

static void check_pairs(void) {
    const uint32_t pc = 0x8007dfc0, target = 0x80082000;
    const uint32_t jal = 0x0c000000 | ((target >> 2) & 0x03ffffff);
    const uint32_t jr = 0x03e00008;
    const uint32_t branches[] = {jal, jal & ~(1u << 26), jr, 0x1043ffff,
                                 0x1443ffff, 0x1840ffff, 0x1c40ffff};
    const uint32_t slots[] = {0, 0x24420001, 0x03e07821, 0x0000f825, 0x03e21026,
                              0x33e2ffff, 0x34431234, 0x3862fc01, 0x00431024,
                              0x00031fc0, 0x001f1102, 0x00031fc3, 0x00431804,
                              0x00621006, 0x00431007, 0x00431827, 0x00431823, 0x3c02fedc};
    uint8_t *code = ram + (pc & 0x1fffff);
    uint8_t *callee = ram + (target & 0x1fffff);
    memcpy(callee, &jr, 4);
    g_psx_icache_active = 0;
    psx_next_service_cycle = 200;
    g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    for (unsigned i = 0; i < 10080; ++i) {
        unsigned which = i % 7;
        uint32_t branch = branches[which], slot = slots[(i / 7) % (sizeof slots / sizeof *slots)];
        memcpy(code + 4, &slot, 4);
        CPUState cpu = {0};
        cpu.gpr[31] = 0x80012340;
        cpu.gpr[2] = random_word();
        cpu.gpr[3] = (i & 1) ? cpu.gpr[2] : 0;
        cpu.ld_which_t = i % 33;
        cpu.ld_absorb = i % 6;
        for (int k = 0; k < 33; ++k) cpu.read_absorb[k] = random_word() >> 30;
        cpu.read_absorb_which = i % 32;
        CPUState ref = cpu;
        int transferred = 0;
        psx_cycle_count = 100;
        assert(web_run_block(&cpu, pc, branch, 0, 1, &transferred) == 1 && transferred);
        uint64_t cycles = psx_cycle_count;
        psx_cycle_count = 100;
        interp_cyc_step(&ref, psx_cyc_dep_res_mask(branch));
        switch (which) {
        case 0: ref.gpr[31] = pc + 8; ref.pc = target; break;
        case 1: ref.pc = target; break;
        case 2: ref.pc = ref.gpr[31]; break;
        case 3: ref.pc = ref.gpr[2] == ref.gpr[3] ? pc : pc + 8; break;
        case 4: ref.pc = ref.gpr[2] != ref.gpr[3] ? pc : pc + 8; break;
        case 5: ref.pc = (int32_t)ref.gpr[2] <= 0 ? pc : pc + 8; break;
        case 6: ref.pc = (int32_t)ref.gpr[2] > 0 ? pc : pc + 8; break;
        }
        assert(web_try_alu(&ref, pc + 4, slot));
        assert(psx_cycle_count == cycles && !memcmp(&ref, &cpu, sizeof cpu));
    }
    // A changed segment aliases the cache index. JAL derives the high nibble
    // from the current PC. A new target or slot must be observed immediately.
    CPUState cpu = {0};
    int transferred = 0;
    psx_cycle_count = 100;
    memset(code + 4, 0, 4);
    assert(web_run_block(&cpu, pc & 0x1fffff, jal, 0, 1, &transferred) == 1);
    assert(transferred && cpu.pc == (target & 0x1fffff));
    transferred = 0;
    assert(web_run_block(&cpu, pc, jal, 0, 1, &transferred) == 1);
    assert(transferred && cpu.pc == target);
    uint32_t sequence[] = {0x24420001, jal + 1, 0x24420001};
    memcpy(code, sequence, sizeof sequence);
    transferred = 0;
    assert(web_run_block(&cpu, pc, sequence[0], 0, 3, &transferred) == 2);
    assert(transferred && cpu.pc == target + 4 && cpu.gpr[2] == 2 && cpu.gpr[31] == pc + 12);
    // Before a partial execution, invalid target, store slot, overlay,
    // cache miss or deadline, hand the entire pair to the main decoder.
    // Make the store eligible in isolation so only JAL prevents fusion.
    cpu.write_word = psx_write_word;
    cpu.gpr[10] = 0x8007d800;
    cpu.gpr[9] = 0xacedface;
    CPUState before = cpu;
    uint64_t cycles = psx_cycle_count;
    transferred = 0;
    assert(!web_run_block(&cpu, pc, jal, 0, 1, &transferred)); // slot is another JAL
    uint32_t store = 0xad490008;
    memcpy(code + 4, &store, 4);
    assert(web_store_width(&cpu, pc + 4, 0x2b, cpu.gpr[10] + 8) == 4);
    assert(!web_run_block(&cpu, pc, jal, 0, 1, &transferred));
    memset(code + 4, 0, 4);
    overlay = 1;
    assert(!web_run_block(&cpu, pc, jal, 0, 1, &transferred));
    overlay = 0;
    memset(callee, 0xff, 4);
    assert(!web_run_block(&cpu, pc, jal, 0, 1, &transferred));
    memcpy(callee, &jr, 4);
    g_psx_icache_active = 1;
    g_psx_icache_tv[(pc >> 2) & 1023] = pc;
    g_psx_icache_tv[((pc >> 2) + 1) & 1023] = 0;
    assert(!web_run_block(&cpu, pc, jal, 0, 1, &transferred));
    g_psx_icache_active = 0;
    psx_next_service_cycle = cycles + 2;
    assert(!web_run_block(&cpu, pc, jal, 0, 1, &transferred));
    assert(!transferred && cycles == psx_cycle_count && !memcmp(&before, &cpu, sizeof cpu));
    puts("10,080 fused branch and call pairs, segment tags and fallbacks passed.");
}

// Compare every retired prefix to the old single-step Movie Assist cadence.
// Start after the dispatcher's first wait. The full decoder is responsible
// for the next rejected instruction, including its wait and any pending load.
static void check_movie(void) {
    const uint32_t pc = 0x8007d800;
    const uint32_t program[] = {0x8d4b0000, 0x258cffff, 0x016c5826, 0x1580fffc, 0x256b0001};
    uint8_t *code = ram + (pc & 0x1fffff);
    g_psx_icache_active = 0;
    unsigned pairs = 0, pending_rejects = 0;
    for (unsigned wait = 1; wait <= 8; ++wait)
    for (unsigned room = 1; room <= 64; ++room)
    for (unsigned mode = 0; mode < 5; ++mode)
    for (unsigned i = 0; i < 32; ++i) {
        uint32_t ops[5];
        memcpy(ops, program, sizeof ops);
        if (mode == 1) ops[1] = 0xffffffff; // unknown after pending load
        if (mode == 2) ops[4] = 0xad4b0000; // unsupported store slot
        if (mode == 3) ops[0] = 0x254a0004; // straight arithmetic
        if (mode == 4) ops[1] = 0x8d4b0004; // back-to-back loads
        memcpy(code, ops, sizeof ops);
        CPUState cpu = {0};
        cpu.gpr[10] = 0x80100000;
        cpu.gpr[12] = i & 1;
        cpu.ld_which_t = i;
        cpu.ld_absorb = i % 6;
        cpu.read_absorb_which = i;
        cpu.read_fudge = random_word();
        for (int k=0; k<33; ++k) cpu.read_absorb[k] = random_word() >> 30;
        CPUState ref = cpu;
        psx_cycle_count = 100;
        psx_next_service_cycle = 100 + room;
        g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
        int transfer = 0;
        const unsigned n = web_run_movie(&cpu, pc, ops[0], 0, 4, &transfer, wait);
        const uint64_t end = psx_cycle_count;
        const unsigned pending = g_psx_cyc_batch, limit = g_psx_cyc_batch_limit;
        assert(n <= 4 && transfer == (n == 4) && end < psx_next_service_cycle);
        if (mode == 1 && n == 1 && pending) ++pending_rejects;
        if (mode == 1) assert(n <= 1);
        if (mode == 2) assert(!transfer);
        if (room == 64 && mode != 1 && mode != 2) assert(transfer);
        psx_cycle_count = 100;
        g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
        for (unsigned k = 0; k < n; ++k) {
            if (k) psx_advance_cycles(wait);
            if (k < 3) {
                assert(web_run_linear(&ref, pc + 4*k, ops[k], 0, 1) == 1);
            } else {
                ++pairs;
                interp_cyc_step(&ref, psx_cyc_dep_res_mask(ops[k]));
                ref.pc = ref.gpr[12] ? pc : pc + 20;
                psx_advance_cycles(wait);
                assert(web_try_alu(&ref, pc + 16, ops[4]));
            }
        }
        assert(!memcmp(&ref, &cpu, sizeof cpu));
        assert(psx_cycle_count == end && g_psx_cyc_batch == pending &&
               g_psx_cyc_batch_limit == limit);
    }
    assert(pairs && pending_rejects);
    puts("81,920 Movie Assist prefixes, branch slots, pending loads and deadlines passed.");
}

static void check_narrow(void) {
    const uint32_t pc = 0x8007d800;
    CPUState cpu = {0};
    cpu.write_half = psx_write_half;
    cpu.write_byte = psx_write_byte;
    cpu.gpr[10] = pc + 10;
    cpu.gpr[9] = 0x2345ff80;
    uint8_t *data = ram + ((pc + 8) & 0x1fffff);
    memset(data, 0x77, 4);
    psx_cycle_count = 100;
    psx_next_service_cycle = 200;
    g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    assert(web_run_linear(&cpu, pc, 0xa549fffe, 0, 1)); // SH
    assert(data[0] == 0x80 && data[1] == 0xff && data[2] == 0x77);
    cpu.gpr[9] = 0x123456ab;
    assert(web_run_linear(&cpu, pc, 0xa149fffe, 0, 1)); // SB
    assert(data[0] == 0xab && data[1] == 0xff);
    assert(web_run_linear(&cpu, pc, 0x8549fffe, 0, 1)); // LH
    assert(cpu.gpr[9] == 0xffffffab && g_psx_cyc_batch);
    assert(web_run_linear(&cpu, pc, 0x9549fffe, 0, 1)); // LHU
    assert(cpu.gpr[9] == 0xffab && g_psx_cyc_batch);
    uint64_t cycles = psx_cycle_count + g_psx_cyc_batch;
    assert(web_run_linear(&cpu, pc, 0x8149ffff, 0, 1)); // LB
    assert(cpu.gpr[9] == UINT32_MAX && !g_psx_cyc_batch && psx_cycle_count == cycles + 6);
    assert(web_run_linear(&cpu, pc, 0x9149fffe, 0, 1)); // LBU
    assert(cpu.gpr[9] == 0xab && !g_psx_cyc_batch);
    cycles = psx_cycle_count;
    CPUState before = cpu;
    assert(!web_run_linear(&cpu, pc, 0x8549ffff, 0, 1));
    assert(!web_run_linear(&cpu, pc, 0xa549ffff, 0, 1));
    watch = 1;
    assert(!web_run_linear(&cpu, pc, 0x8149ffff, 0, 1));
    watch = 0;
    bias = 1;
    assert(!web_run_linear(&cpu, pc, 0xa549fffe, 0, 1));
    bias = 0;
    assert(cycles == psx_cycle_count && !memcmp(&before, &cpu, sizeof cpu));
    puts("Narrow RAM access timing, signedness and fallback checks passed.");
}

static void check_collision(void) {
    // Toggle bit 12 and the matching bit in the low word index.
    const uint32_t a = 0x80071000, b = a ^ 0x1004;
    web_profile_cpu = web_cache_mode = 1;
    WebBlock *one = web_lookup(a);
    one->valid = 1;
    WebBlock *two = web_lookup(b);
    assert(one != two);
    two->valid = 1;
    assert(web_lookup(a) == one && web_lookup(b) == two);
    assert(web_cache_lookups == 4 && web_cache_second == 1 && web_cache_misses == 2);
    // Turning the experiment off must never allow stale execution.
    web_cache_mode = 0;
    assert(web_lookup(b) == one && !one->valid);
    web_profile_cpu = 0;
}

static void check_scratch(void) {
    const uint32_t pc = 0x8007d800;
    const unsigned ops[] = {0x20, 0x21, 0x23, 0x24, 0x25};
    const uint32_t aliases[] = {0x1f800000, 0x9f800000, 0xbf800000};
    g_psx_icache_active = 0;
    for (unsigned i = 0; i < 8192; i++) {
        unsigned op = ops[i % 5], rt = (i >> 3) & 31;
        unsigned mask = op == 0x23 ? 3 : (op & 1);
        unsigned pos = (i & 4 ? 1023 : random_word() & 1023) & ~mask;
        uint32_t value = random_word();
        memcpy(scratch + pos, &value, mask + 1);
        CPUState cpu = {0};
        cpu.gpr[2] = aliases[i % 3] + pos;
        cpu.ld_which_t = i % 33;
        cpu.ld_absorb = i % 6;
        cpu.read_absorb_which = (i >> 2) % 32;
        for (int j = 0; j < 33; ++j) cpu.read_absorb[j] = random_word() >> 30;
        CPUState ref = cpu;
        uint32_t batch = i % 7;
        psx_cycle_count = 100;
        psx_next_service_cycle = 132;
        g_psx_cyc_batch = batch;
        g_psx_cyc_batch_limit = batch ? 32 : 0;
        assert(web_run_linear(&cpu, pc, op << 26 | 2 << 21 | rt << 16, 0, 1));
        unsigned pending = g_psx_cyc_batch, limit = g_psx_cyc_batch_limit;
        g_psx_cyc_batch = batch;
        g_psx_cyc_batch_limit = batch ? 32 : 0;
        // Reference sequence from psx_cyc_load_timing and psx_cyc_readmem.
        psx_cyc_base(&ref);
        psx_cyc_deps(&ref, 1 << 2);
        if (ref.ld_which_t == rt) ref.ld_which_t = 0;
        psx_cyc_lds(&ref);
        ref.read_absorb[ref.read_absorb_which] = 0;
        ref.read_absorb_which = ref.ld_absorb = 0;
        ref.ld_which_t = rt;
        if (op == 0x20) value = (uint32_t)(int8_t)value;
        if (op == 0x21) value = (uint32_t)(int16_t)value;
        if (op == 0x24) value &= 255;
        if (op == 0x25) value &= 65535;
        if (rt) ref.gpr[rt] = value;
        assert(!memcmp(&cpu, &ref, sizeof cpu) && psx_cycle_count == 100);
        assert(pending == g_psx_cyc_batch && limit == g_psx_cyc_batch_limit);
    }
    CPUState cpu = {0};
    g_psx_cyc_batch = 4;
    g_psx_cyc_batch_limit = 32;
    const uint32_t reject[] = {0x1f800400, 0x1f801000, 0x1f8003fe, 0xdf800000,
                               0x1f800000, 0x1f800000, 0x1f800000};
    for (unsigned i = 0; i < 7; i++) {
        cpu.gpr[2] = reject[i];
        CPUState before = cpu;
        watch = i == 4;
        psx_next_service_cycle = i == 5 ? 105 : 132;
        g_psx_cyc_batch_limit = i == 6 ? 5 : 32;
        assert(!web_run_linear(&cpu, pc, 0x8c430000, 0, 1));
        assert(!memcmp(&cpu, &before, sizeof cpu) && g_psx_cyc_batch == 4);
    }
    puts("8,192 scratchpad loads and fallback gates passed.");
}

// Use the same CPU operations as the original dispatcher, with controlled
// interrupt probes. test-edges.c covers the real quiet-edge predicate.
int g_psx_call_bail, g_rfe_escape_pending;
static unsigned quiet_left, quiet_count;
static int checked;
int psx_interrupts_checked_at_current_cycle(uint32_t pc) { return checked; }
int web_try_quiet_edge(CPUState *cpu, uint32_t pc) {
    assert(cpu->pc == pc);
    ++quiet_count;
    if (!quiet_left) return 0;
    --quiet_left;
    if (g_psx_cyc_batch) {
        assert(psx_cycle_count + g_psx_cyc_batch < psx_next_service_cycle);
        psx_cycle_count += g_psx_cyc_batch;
        g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    }
    return 1;
}

static void check_chains(void) {
    const uint32_t pc = 0x80071000, leaf = 0x80073000;
    const uint32_t jal = 0x0c000000u | ((leaf & 0x0fffffffu) >> 2);
    uint32_t program[] = {jal, 0x24420001, 0x1000fffd, 0x24630001};
    uint32_t callee[] = {0x03e00008, 0x24420002};
    memcpy(ram + (pc & 0x1fffff), program, sizeof program);
    memcpy(ram + (leaf & 0x1fffff), callee, sizeof callee);
    g_psx_icache_active = 0;
    g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    for (unsigned room = 1; room <= 40; ++room)
    for (unsigned budget = 1; budget <= 18; ++budget)
    for (unsigned gate = 0; gate < 10; ++gate) {
        CPUState cpu = {0};
        cpu.ld_which_t = 32;
        uint32_t stop = gate == 1 ? leaf : gate == 2 ? pc + 8 : 0;
        g_psx_call_bail = gate == 3;
        g_rfe_escape_pending = gate == 4;
        checked = gate == 5;
        quiet_count = 0;
        quiet_left = gate >= 6 ? gate-6 : 100;
        unsigned cap = gate == 1 || gate == 3 || gate == 4 ? 1 :
                       gate == 2 ? 2 : gate >= 6 ? gate-5 : 16;
        if (cap > budget) cap = budget;
        // Each transfer and its slot cost two cycles. A deadline exactly
        // at the second charge also forces a slow-path handoff.
        unsigned count = (room-1)/2;
        if (count > cap) count = cap;
        int transfer = 0;
        uint32_t next = 0;
        psx_cycle_count = 100;
        psx_next_service_cycle = 100 + room;
        g_dirty_ram_insns_run = s_last_dirty_irq_pump_insns = 1000;
        unsigned n = web_run_chain(&cpu, pc, jal, stop, budget, &transfer, &next);
        assert(n == count && transfer == (count == cap));
        assert(cpu.gpr[2] == 3*(count/3) + (count%3 == 1 ? 1 : count%3 == 2 ? 3 : 0));
        assert(cpu.gpr[3] == count/3 && cpu.gpr[31] == (count ? pc+8 : 0));
        assert(psx_cycle_count == 100 + count*2);
        assert(g_dirty_ram_insns_run == 1000 + count - transfer);
        assert(s_last_dirty_irq_pump_insns == 1000 + 2*(count-transfer));
        if (count) {
            assert(cpu.pc == (count%3 == 1 ? leaf : count%3 == 2 ? pc+8 : pc));
            if (!transfer) assert(next == cpu.pc);
        }
        if (checked || g_psx_call_bail || g_rfe_escape_pending) assert(!quiet_count);
    }
    g_psx_call_bail = g_rfe_escape_pending = checked = 0;
    // A call with a load in the delay slot crosses pages and resumes
    // halfway through a block. Compare every exit with individual blocks.
    const uint32_t load = 0x8d4b0000; // lw t3, 0(t2)
    const uint32_t body[] = {0x25620001, 0x25630002, 0x03e00008, 0x256b0001};
    memcpy(ram + (pc & 0x1fffff) + 4, &load, sizeof load);
    memcpy(ram + (leaf & 0x1fffff), body, sizeof body);
    for (unsigned room = 1; room <= 64; ++room)
    for (unsigned budget = 1; budget <= 20; ++budget) {
        CPUState cpu = {0};
        cpu.gpr[10] = 0x80100000;
        cpu.gpr[11] = 51;
        cpu.ld_which_t = 32;
        CPUState ref = cpu;
        quiet_left = 100;
        psx_cycle_count = 100;
        psx_next_service_cycle = 100 + room;
        g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
        int transfer = 0;
        uint32_t next = 0;
        unsigned n = web_run_chain(&cpu, pc, jal, 0, budget, &transfer, &next);
        uint64_t end = psx_cycle_count;
        unsigned batch = g_psx_cyc_batch, limit = g_psx_cyc_batch_limit;
        psx_cycle_count = 100;
        g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
        unsigned total = 0;
        uint32_t addr = pc;
        int jumped;
        do {
            jumped = 0;
            unsigned step = web_run_block(&ref, addr, fetch_word(addr & 0x1fffff),
                                          0, budget - total, &jumped);
            total += step;
            if (!jumped || total == budget) {
                if (total && !jumped) assert(next == addr + step*4);
                break;
            }
            addr = ref.pc;
            assert(web_try_quiet_edge(&ref, addr));
        } while (1);
        assert(n == total && transfer == jumped && !memcmp(&cpu, &ref, sizeof cpu));
        assert(end == psx_cycle_count && batch == g_psx_cyc_batch && limit == g_psx_cyc_batch_limit);
    }
    g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    puts("1,280 cross-page load and return prefixes matched individual blocks.");
    // Store a replacement instruction over the next target. The new word
    // must execute before the following unsupported instruction is handed off.
    uint32_t target = 0x8007d808;
    uint32_t jump = 0x08000000u | ((target & 0x0fffffffu) >> 2);
    uint32_t code[] = {jump, 0xad4b0000, 0x24420001, 0xffffffff};
    memcpy(ram + 0x7d800, code, sizeof code);
    for (unsigned i = 0; i < 4; ++i) {
        CPUState cpu = {0};
        cpu.write_word = psx_write_word;
        cpu.gpr[10] = target;
        cpu.gpr[11] = 0x24420005 + i;
        cpu.ld_which_t = 32;
        quiet_left = 20;
        psx_next_service_cycle = 10000;
        overlay = i == 3;
        int transfer = 0;
        uint32_t next;
        unsigned n = web_run_chain(&cpu, target-8, jump, 0, 10, &transfer, &next);
        assert(cpu.pc == target);
        if (overlay) assert(n == 1 && transfer && !cpu.gpr[2]);
        else assert(n == 2 && !transfer && next == target+4 && cpu.gpr[2] == 5+i);
    }
    overlay = 0;
    puts("7,200 chained branch timing and exit cases plus live target replacement passed.");

    // Warm the second branch's slot, then overwrite it from the first
    // branch's store slot. The next branch must see the new instruction.
    const uint32_t second = target - 4, exit_pc = target + 4;
    const uint32_t first_jump = 0x08000000u | ((second & 0x0fffffffu) >> 2);
    const uint32_t second_branch = 0x10000001u;
    const uint32_t original[] = {first_jump, 0xad4b0000, second_branch, 0x24420001};
    const uint32_t replacement[] = {0, 0x2442fffb, 0x00031080, 0x08000000};
    const uint32_t expected[] = {7, 2, 12, 7};
    for (unsigned i = 0; i < sizeof replacement / sizeof *replacement; ++i) {
        memcpy(ram + (target & 0x1fffffu) - 12, original, sizeof original);
        CPUState cpu = {0};
        cpu.ld_which_t = 32;
        psx_cycle_count = 100;
        psx_next_service_cycle = 200;
        int transfer = 0;
        assert(web_run_block(&cpu, second, second_branch, exit_pc, 1, &transfer) == 1 && transfer);
        assert(cpu.gpr[2] == 1 && cpu.pc == exit_pc);

        cpu.gpr[2] = 7;
        cpu.gpr[3] = 3;
        cpu.gpr[10] = target;
        cpu.gpr[11] = replacement[i];
        cpu.write_word = psx_write_word;
        psx_cycle_count = 100;
        quiet_left = 20;
        uint32_t next = 0;
        unsigned n = web_run_chain(&cpu, target - 12, first_jump, exit_pc, 3, &transfer, &next);
        assert(cpu.gpr[2] == expected[i]);
        if (i == 3) {
            assert(n == 1 && !transfer && next == second && cpu.pc == second);
            assert(psx_cycle_count == 102);
        } else {
            assert(n == 2 && transfer && cpu.pc == exit_pc);
            assert(psx_cycle_count == 104);
        }
    }
    puts("Warmed delay slots honor live replacement through chained stores.");
}

static void check_load_slots(void) {
    const uint32_t pc = 0x8007dfc0, target = 0x8007f000, jr = 0x03e00008;
    const uint32_t opcodes[] = {0x20, 0x21, 0x23, 0x24, 0x25};
    const uint32_t jal = 0x0c000000 | ((target & 0x0fffffffu) >> 2);
    const uint32_t branches[] = {0x1443ffff, jr, jal};
    uint8_t *code = ram + (pc & 0x1fffff);
    memcpy(ram + (target & 0x1fffff), &jr, 4);
    g_psx_icache_active = 0;
    for (unsigned i = 0; i < 17280; ++i) {
        unsigned op = opcodes[i % 5], kind = (i / 5) % 3;
        unsigned rt = (i / 15) % 32, wait = (i / 480) % 9;
        unsigned batch = i % 6, reject = i / 8640;
        uint32_t word = random_word(), branch = branches[kind];
        // Include overwriting the branch operands, return address and base.
        unsigned rs = kind == 2 ? 31 : 10;
        uint32_t slot = (op << 26) | (rs << 21) | (rt << 16) | 0xfff8;
        memcpy(code + 4, &slot, 4);
        uint32_t address = kind == 2 ? pc : 0xa027d808;
        memcpy(ram + (address & 0x1fffff), &word, 4);
        CPUState cpu = {0};
        cpu.gpr[10] = address + 8;
        cpu.gpr[31] = 0x80010004;
        cpu.gpr[2] = i & 1;
        cpu.ld_which_t = i % 33;
        cpu.ld_absorb = i % 6;
        cpu.read_fudge = random_word();
        cpu.read_absorb_which = i % 32;
        for (int j = 0; j < 33; ++j) cpu.read_absorb[j] = random_word() >> 30;
        CPUState ref = cpu;
        psx_cycle_count = 100;
        psx_next_service_cycle = 110 + batch + wait - reject;
        g_psx_cyc_batch = batch;
        g_psx_cyc_batch_limit = batch ? 64 : 0;
        int transfer = 0;
        unsigned n = web_run_movie(&cpu, pc, branch, 0, 1, &transfer, wait);
        if (reject) {
            assert(!n && !transfer && !memcmp(&cpu, &ref, sizeof cpu));
            assert(psx_cycle_count == 100 && g_psx_cyc_batch == batch);
            continue;
        }
        assert(n == 1 && transfer);
        uint64_t end = psx_cycle_count;
        unsigned pending = g_psx_cyc_batch, limit = g_psx_cyc_batch_limit;
        psx_cycle_count = 100;
        g_psx_cyc_batch = batch;
        g_psx_cyc_batch_limit = batch ? 64 : 0;
        interp_cyc_step(&ref, psx_cyc_dep_res_mask(branch));
        ref.pc = kind == 2 ? target : kind == 1 ? ref.gpr[31] : ref.gpr[2] ? pc : pc + 8;
        if (kind == 2) ref.gpr[31] = pc + 8;
        psx_cycle_count += wait;
        assert(web_run_linear(&ref, pc + 4, slot, 0, 1) == 1);
        assert(psx_cycle_count == end && g_psx_cyc_batch == pending &&
               g_psx_cyc_batch_limit == limit && !memcmp(&cpu, &ref, sizeof cpu));
    }
    const uint32_t bad[] = {0x1f801810, 0x1f800008, 0x00800000, 0xc0000040,
                            0x80100001, 0x80100002, 0x80100000};
    for (unsigned i = 0; i < 11; ++i) {
        uint32_t slot = i == 8 ? 0x91430000 : i == 9 ? 0x89430000 : 0x8d430000;
        memcpy(code + 4, &slot, 4);
        CPUState cpu = {0};
        cpu.gpr[10] = bad[i < 6 ? i : 6];
        CPUState before = cpu;
        int transfer = 0;
        bias = i == 6;
        g_psx_load_delay = i != 7;
        watch = i == 8;
        psx_cycle_count = 100;
        psx_next_service_cycle = 200;
        g_psx_cyc_batch = 1;
        g_psx_cyc_batch_limit = i == 10 ? 9 : 64;
        assert(!web_run_block(&cpu, pc, branches[0], 0, 1, &transfer));
        assert(!transfer && psx_cycle_count == 100 && g_psx_cyc_batch == 1);
        assert(!memcmp(&before, &cpu, sizeof cpu));
    }
    g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    puts("17,280 load slots, link forwarding, exceptions and deadlines passed.");
}

static void check_store_slots(void) {
    const uint32_t pc = 0x8007dfc0, branch = 0x1443ffff;
    const unsigned widths[] = {1, 2, 4};
    const uint32_t slots[] = {0xa1490008, 0xa5490008, 0xad490008};
    for (unsigned i = 0; i < 3456; ++i) {
        unsigned width = widths[i % 3], wait = (i / 3) % 9, batch = i % 5;
        uint32_t slot = slots[i % 3], value = random_word();
        memcpy(ram + (pc & 0x1fffff) + 4, &slot, 4);
        memset(ram + 0x7d808, 0xff, 4);
        CPUState cpu = {0};
        cpu.write_byte = psx_write_byte;
        cpu.write_half = psx_write_half;
        cpu.write_word = psx_write_word;
        cpu.gpr[10] = 0x8007d800;
        cpu.gpr[9] = value;
        cpu.gpr[2] = i & 1;
        cpu.ld_which_t = i % 33;
        cpu.ld_absorb = i % 6;
        cpu.read_absorb_which = i % 32;
        for (int j = 0; j < 33; ++j) cpu.read_absorb[j] = random_word() >> 30;
        CPUState ref = cpu;
        int transfer = 0;
        psx_cycle_count = 100;
        psx_next_service_cycle = 102 + batch + wait + ((i / 27) & 1);
        g_psx_cyc_batch = batch;
        g_psx_cyc_batch_limit = 64;
        unsigned n = web_run_movie(&cpu, pc, branch, 0, 1, &transfer, wait);
        uint32_t stored;
        memcpy(&stored, ram + 0x7d808, 4);
        if (!((i / 27) & 1)) {
            assert(!n && !transfer && stored == UINT32_MAX && !memcmp(&cpu, &ref, sizeof cpu));
            assert(psx_cycle_count == 100 && g_psx_cyc_batch == batch);
            continue;
        }
        uint32_t expected = UINT32_MAX;
        memcpy(&expected, &value, width);
        assert(n == 1 && transfer && stored == expected && g_debug_last_store_pc == pc + 4);
        uint64_t end = psx_cycle_count;
        uint32_t pending = g_psx_cyc_batch;
        psx_cycle_count = 100;
        g_psx_cyc_batch = batch;
        g_psx_cyc_batch_limit = 64;
        interp_cyc_step(&ref, psx_cyc_dep_res_mask(branch));
        psx_cycle_count += wait;
        interp_cyc_step(&ref, psx_cyc_dep_res_mask(slot));
        ref.pc = ref.gpr[2] ? pc : pc + 8;
        assert(psx_cycle_count == end && g_psx_cyc_batch == pending);
        assert(!memcmp(&cpu, &ref, sizeof cpu));
    }
    // Rejecting a slot must also leave the branch, cycle credits and the
    // preceding RAM load untouched. Exercise the same gates with a wait.
    for (unsigned i = 0; i < 5; ++i) {
        uint32_t slot = i == 0 ? slots[1] : slots[2];
        memcpy(ram + (pc & 0x1fffff) + 4, &slot, 4);
        memset(ram + 0x7d808, 0xff, 4);
        CPUState cpu = {0};
        cpu.write_half = psx_write_half;
        if (i != 1) cpu.write_word = psx_write_word;
        cpu.gpr[10] = i == 2 ? 0x1f801000 : 0x8007d800;
        cpu.gpr[2] = 1;
        cpu.read_absorb[2] = 2;
        cpu.ld_which_t = 9;
        CPUState before = cpu;
        bias = i == 0;
        g_ds_recording = i == 3;
        psx_in_device_service = i == 4;
        psx_cycle_count = 100;
        psx_next_service_cycle = 200;
        g_psx_cyc_batch = 4;
        g_psx_cyc_batch_limit = 64;
        g_debug_last_store_pc = 0;
        int transfer = 0;
        assert(!web_run_movie(&cpu, pc, branch, 0, 1, &transfer, 3));
        assert(!transfer && !g_debug_last_store_pc && !memcmp(&cpu, &before, sizeof cpu));
        assert(psx_cycle_count == 100 && g_psx_cyc_batch == 4 && g_psx_cyc_batch_limit == 64);
        assert(fetch_word(0x7d808) == UINT32_MAX);
        bias = g_ds_recording = psx_in_device_service = 0;
    }
    puts("3,456 store slots, movie waits, fallback and deadline checks passed.");
}

int main(void) {
    check_collision();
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
        int handled = web_try_load(&cpu, addr, rs, rt, 0x23);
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
        assert(!web_try_load(&cpu, 0x80100000, 1, 2, 0x23));
        *load_gates[k] = 0;
    }
    g_ds_recording = 1;
    assert(!web_try_load(&cpu, 0x80100000, 1, 2, 0x23));
    g_ds_recording = 0;
    g_psx_load_delay = 0;
    assert(!web_try_load(&cpu, 0x80100000, 1, 2, 0x23));
    g_psx_load_delay = 1;
    uint32_t local = 0;
    g_psx_cyc_local_acc = &local;
    assert(!web_try_load(&cpu, 0x80100000, 1, 2, 0x23));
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
    check_runs();
    check_pairs();
    check_load_slots();
    check_chains();
    check_narrow();
    check_movie();
    web_cache_mode = 1;
    check_runs();
    check_pairs();
    check_load_slots();
    check_chains();
    check_narrow();
    check_movie();
    check_scratch();
    check_store_slots();
    puts("86,016 integer operations, batch timing and fallback gates passed.");
}
