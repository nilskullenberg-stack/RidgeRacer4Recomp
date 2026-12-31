/* Called from the normal interpreter loop and delay slots only. Common
 * ALU operations with a cache hit and no device deadline do not need the
 * large, suspendable decoder. Reject before mutating any state. */
#include "pgxp.h"
static inline int web_try_charge(CPUState *cpu) {
    // A preceding RAM load can leave a cycle batch pending. As in
    // interp_cyc_step, absorbed instructions leave that batch untouched.
    // For an actual charge, publish the batch only if service is not due.
    uint8_t *credit = &cpu->read_absorb[cpu->read_absorb_which];
    if (!*credit && g_psx_cyc_batch) {
        uint64_t next = psx_cycle_count + 1;
        if (next > g_psx_cycle_fast_limit) {
            if (g_psx_cyc_batch == UINT32_MAX ||
                g_psx_cyc_batch >= psx_next_service_cycle - next) return 0;
            psx_cycle_count += g_psx_cyc_batch;
            g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
        }
    }
    if (*credit) --*credit;
    else ++psx_cycle_count;
    return 1;
}

// Short blocks with an optional second way for colliding PCs. Only static decode results live
// here. The full PC tags the block (including segment for absolute jumps).
// Each slot is validated against the live word on every visit, just before
// use. This also catches writes from DMA, overlays, restores and earlier
// instructions in the same run, without depending on memory write hooks.
typedef struct {
    uint32_t word, arg;  // immediate, shift amount or direct branch target
    uint8_t op, rs, rt, dst;
} WebDecoded;
enum { WEB_BLOCK_SIZE = 16, WEB_BLOCK_COUNT = 1024 };
typedef struct {
    uint32_t pc, valid;
    WebDecoded ops[WEB_BLOCK_SIZE];
} WebBlock;

// Counters are optional. Keep word checks even on a tag hit since DMA,
// restores and writes inside the block can replace the next instruction.
unsigned web_cache_mode, web_profile_cpu;
unsigned web_cache_lookups, web_cache_conflicts, web_cache_second, web_cache_misses;
static inline WebBlock *web_lookup(uint32_t pc) {
    static WebBlock blocks[2][WEB_BLOCK_COUNT];
    static unsigned char older[WEB_BLOCK_COUNT];
    unsigned index = ((pc >> 2) ^ (pc >> 12)) & (WEB_BLOCK_COUNT - 1);
    WebBlock *first = &blocks[0][index];
    if (web_profile_cpu) web_cache_lookups++;
    if (first->pc == pc) {
        if (web_cache_mode) older[index] = 1;
        return first;
    }
    if (web_profile_cpu && first->valid) web_cache_conflicts++;
    WebBlock *choice = first;
    if (web_cache_mode) {
        WebBlock *second = &blocks[1][index];
        if (second->pc == pc) {
            if (web_profile_cpu) web_cache_second++;
            older[index] = 0;
            return second;
        }
        if (first->valid && (!second->valid || older[index])) choice = second;
        older[index] = choice == first;
    }
    if (web_profile_cpu) web_cache_misses++;
    choice->pc = pc;
    choice->valid = 0;
    return choice;
}

static __attribute__((noinline)) void web_decode(WebDecoded *d, uint32_t pc, uint32_t word) {
    unsigned op = op_field(word);
    d->word = word;
    d->op = op;
    d->rs = rs_field(word);
    d->rt = rt_field(word);
    d->dst = op ? d->rt : rd_field(word);
    if (!op) d->arg = shamt_field(word);
    else if (op == 2 || op == 3)
        d->arg = ((pc + 4) & 0xf0000000u) | (target26(word) << 2);
    else if (op >= 4 && op <= 7) d->arg = pc + 4 + ((uint32_t)simm16_field(word) << 2);
    else if (op >= 12 && op <= 15) d->arg = imm16_field(word);
    else d->arg = (uint32_t)simm16_field(word);
}

static inline int web_fetch_hit(uint32_t pc) {
    return !g_psx_icache_active || g_psx_icache_tv[(pc & 0xffcu) >> 2] == pc;
}

static inline int web_can_start_run(uint32_t pc) {
    uint32_t phys = pc & 0x1fffffffu;
    return !s_ld_pend_armed && !g_ls_replay_active && !g_event_step_conservative &&
        !g_precise_mode && !(pc & 3) && phys >= DIRTY_RAM_KERNEL_WINDOW_END &&
        phys < 0x200000u && g_psx_icache_active >= 0 &&
        !pgxp_enabled() && !psx_ws_backdrop_preload();
}

static inline __attribute__((always_inline)) int web_finish_alu(
        CPUState *cpu, uint32_t pc, unsigned op, unsigned rs, unsigned rt,
        unsigned rd, unsigned dst, unsigned value) {
    if (!web_try_charge(cpu)) return 0;
    exec_pc_table_record(pc);
    /* Same order as interp_cyc_step. The fixed register roles replace
     * a variable bit-mask walk. Never clear the credit in slot zero. */
    if (rs) cpu->read_absorb[rs] = 0;
    if (rt) cpu->read_absorb[rt] = 0;
    if (!op && rd) cpu->read_absorb[rd] = 0;
    psx_cyc_lds(cpu);
    cpu->gpr[dst] = value;
    cpu->gpr[0] = 0;
    return 1;
}

static inline __attribute__((always_inline)) int web_basic_alu(
        CPUState *cpu, uint32_t pc, const WebDecoded *d) {
    unsigned op = d->op, rs = d->rs, rt = d->rt, dst = d->dst;
    uint32_t insn = d->word;
    unsigned a = cpu->gpr[rs], b = cpu->gpr[rt], value;
    if (!op) {
        switch (funct_field(insn)) {
        case 0: value = b << d->arg; rs = 0; break;
        case 2: value = b >> d->arg; rs = 0; break;
        case 3: value = (uint32_t)((int32_t)b >> d->arg); rs = 0; break;
        case 4: value = b << (a & 31); break;
        case 6: value = b >> (a & 31); break;
        case 7: value = (uint32_t)((int32_t)b >> (a & 31)); break;
        case 0x21: value = a + b; break;
        case 0x23:
            if (!rs && psx_ws_is_cull_negsub_site(pc)) return 0;
            value = a - b;
            break;
        case 0x24: value = a & b; break;
        case 0x25: value = a | b; break;
        case 0x26: value = a ^ b; break;
        case 0x27: value = ~(a | b); break;
        default: return 0;
        }
    } else {
        switch (op) {
        case 9: {
            uint32_t widened;
            if (psx_ws_angle_site(pc, insn, &widened) || psx_ws_is_cull_bias_site(pc)) return 0;
            value = a + d->arg;
            break;
        }
        case 12: value = a & d->arg; break;
        case 13: value = a | d->arg; break;
        case 14: value = a ^ d->arg; break;
        case 15: // LUI has no source register dependency.
            if (psx_ws_is_signed_x_bound_site(pc, insn)) return 0;
            rs = 0;
            value = d->arg << 16;
            break;
        default: return 0;
        }
    }
    return web_finish_alu(cpu, pc, op, rs, rt, dst, dst, value);
}

// Keep extra widescreen probes out of the common arithmetic path.
static __attribute__((noinline)) int web_compare_alu(
        CPUState *cpu, uint32_t pc, uint32_t insn) {
    unsigned op = op_field(insn);
    unsigned rs = rs_field(insn), rt = rt_field(insn), rd = rd_field(insn);
    uint32_t a = cpu->gpr[rs], b = cpu->gpr[rt], value;
    if (!op) {
        switch (funct_field(insn)) {
        case 0x2a:
            value = (int32_t)a < (int32_t)b;
            if (psx_ws_aspect_cone_site(cpu, pc, insn, value, NULL) ||
                psx_ws_cull_keep_site(pc, insn, value, NULL)) return 0;
            break;
        case 0x2b:
            value = a < b;
            if (psx_ws_cull_keep_site(pc, insn, value, NULL)) return 0;
            break;
        default: return 0;
        }
    } else {
        switch (op) {
        // Probe only. Let the decoder apply any configured culling overrides.
        case 10:
        case 11: {
            int32_t imm = simm16_field(insn);
            if (op == 10) {
                value = (int32_t)a < imm;
                if (psx_ws_aspect_cone_site(cpu, pc, insn, value, NULL) ||
                    psx_ws_is_cull_slti_lower_site(pc) || psx_ws_is_cull_slti_site(pc)) return 0;
            } else {
                value = a < (uint32_t)imm; // SLTIU also sign-extends its immediate.
                if (psx_ws_is_cull_vxrange_site(pc) || psx_ws_is_cull_range_site(pc)) return 0;
            }
            if (psx_ws_cull_keep_site(pc, insn, value, NULL) ||
                psx_ws_is_cull_depth_site(pc) || psx_ws_auto_cull_on()) return 0;
            break;
        }
        default: return 0;
        }
    }
    return web_finish_alu(cpu, pc, op, rs, rt, rd, op ? rt : rd, value);
}

static inline int web_read_value(CPUState *cpu, unsigned rt, unsigned op, const uint8_t *src) {
    if (op == 0x23) memcpy(&cpu->gpr[rt], src, 4);
    else if (op == 0x20 || op == 0x24)
        cpu->gpr[rt] = op == 0x20 ? (uint32_t)(int8_t)*src : *src;
    else {
        uint16_t v;
        memcpy(&v, src, 2);
        cpu->gpr[rt] = op == 0x21 ? (uint32_t)(int16_t)v : v;
    }
    cpu->gpr[0] = 0;
    return 1;
}

// Aligned main RAM only. Reserve both charges before touching the
// interlock. Byte reads use psx_advance_cycles in memory.c, which publishes
// pending charges immediately, unlike the inline word and halfword paths.
extern int web_plain_byte_allowed(void);
static inline int web_load_enabled(unsigned op) {
    return g_psx_load_delay > 0 && !g_ls_mode && !g_ds_recording &&
        !g_ls_replay_active && !g_event_step_conservative && !psx_in_device_service &&
        !g_psx_cyc_local_acc && !g_psx_cyc_bb_defer &&
        ((op != 0x20 && op != 0x24) || web_plain_byte_allowed());
}

// Reserve the base charge and the maximum RAM delay. A preceding branch
// can publish the batch or consume one credit. Allow for a full charge
// and require room in both the existing batch and the device schedule.
static inline int web_load_room(unsigned lead) {
    uint32_t pending = g_psx_cyc_batch;
    if (pending && (pending >= g_psx_cyc_batch_limit ||
                    g_psx_cyc_batch_limit - pending <= 8)) return 0;
    return psx_next_service_cycle > psx_cycle_count &&
           psx_next_service_cycle - psx_cycle_count > (uint64_t)pending + lead + 8;
}

static inline __attribute__((always_inline)) int web_retire_load(
        CPUState *cpu, uint32_t addr, unsigned rs, unsigned rt, unsigned op) {
    uint32_t pending = g_psx_cyc_batch;
    uint32_t limit = g_psx_cyc_batch_limit;
    if (!pending) {
        uint64_t room = psx_next_service_cycle - psx_cycle_count;
        limit = room < PSX_CYC_BATCH_SOFT ? (uint32_t)room : PSX_CYC_BATCH_SOFT;
    }
    int byte = op == 0x20 || op == 0x24;
    uint8_t *credit = &cpu->read_absorb[cpu->read_absorb_which];
    if (*credit) --*credit;
    else ++pending;
    if (rs) cpu->read_absorb[rs] = 0;
    if (cpu->ld_which_t == rt) cpu->ld_which_t = 0;
    psx_cyc_lds(cpu);
    cpu->read_absorb[cpu->read_absorb_which] = 0;
    cpu->read_absorb_which = 0;
    cpu->ld_absorb = 5;
    g_psx_cyc_batch_limit = limit;
    g_psx_cyc_batch = pending + 5 + ((cpu->read_fudge >> 4) & 2u);
    cpu->ld_which_t = (uint8_t)rt;
    const uint8_t *src = g_psx_ram + (addr & 0x1fffffu);
    if (byte) {
        psx_cycle_count += g_psx_cyc_batch;
        g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
    }
    return web_read_value(cpu, rt, op, src);
}

static inline __attribute__((always_inline)) int web_try_load(
        CPUState *cpu, uint32_t addr, unsigned rs, unsigned rt, unsigned op) {
    return web_load_enabled(op) && web_load_room(0) &&
           web_retire_load(cpu, addr, rs, rt, op);
}

extern void psx_write_word(uint32_t, uint32_t);
extern void psx_write_half(uint32_t, uint16_t);
extern void psx_write_byte(uint32_t, uint8_t);
extern int web_plain_store_allowed(uint32_t addr);
extern void web_plain_store(uint32_t addr, uint32_t value, unsigned width);

extern uint8_t *memory_get_scratchpad_ptr(void);

// The 1 KiB scratchpad has no RAM completion delay or give-back. Preserve
// the base charge and the pending load's dependencies just as memory.c does.
// Only aligned accesses wholly inside the scratchpad can reach this helper.
static __attribute__((noinline)) int web_scratch_load(
        CPUState *cpu, uint32_t offset, unsigned rs, unsigned rt, unsigned op) {
    if (g_psx_load_delay <= 0 || g_ls_mode || g_ds_recording ||
        g_ls_replay_active || g_event_step_conservative || psx_in_device_service ||
        g_psx_cyc_local_acc || g_psx_cyc_bb_defer || !web_plain_byte_allowed()) return 0;
    uint32_t pending = g_psx_cyc_batch;
    if (psx_next_service_cycle <= psx_cycle_count ||
        psx_next_service_cycle - psx_cycle_count <= (uint64_t)pending + 1 ||
        (pending && (uint64_t)pending + 1 >= g_psx_cyc_batch_limit)) return 0;
    // Mirror psx_cyc_base without entering the suspendable service path.
    uint8_t *credit = &cpu->read_absorb[cpu->read_absorb_which];
    if (*credit) --*credit;
    else {
        if (!pending) {
            uint64_t room = psx_next_service_cycle - psx_cycle_count;
            g_psx_cyc_batch_limit = room < PSX_CYC_BATCH_SOFT ? (uint32_t)room : PSX_CYC_BATCH_SOFT;
        }
        g_psx_cyc_batch = pending + 1;
    }
    if (rs) cpu->read_absorb[rs] = 0;
    if (cpu->ld_which_t == rt) cpu->ld_which_t = 0;
    psx_cyc_lds(cpu);
    cpu->read_absorb[cpu->read_absorb_which] = 0;
    cpu->read_absorb_which = cpu->ld_absorb = 0;
    cpu->ld_which_t = (uint8_t)rt;
    const uint8_t *src = memory_get_scratchpad_ptr() + offset;
    return web_read_value(cpu, rt, op, src);
}

// Check every rejection condition before retiring a branch with a store
// slot. Reuse the ordinary store checks, write barrier and cycle accounting.
static inline unsigned web_store_width(CPUState *cpu, uint32_t pc, unsigned op, uint32_t addr) {
    unsigned width;
    switch (op) {
    case 0x28:
        if (cpu->write_byte != psx_write_byte) return 0;
        width = 1;
        break;
    case 0x29:
        if ((addr & 1) || cpu->write_half != psx_write_half || psx_ws_is_backdrop_site(pc))
            return 0;
        width = 2;
        break;
    case 0x2b:
        if ((addr & 3) || cpu->write_word != psx_write_word) return 0;
        width = 4;
        break;
    default: return 0;
    }
    if (g_ls_mode || g_ds_recording || psx_in_device_service ||
        g_psx_cyc_local_acc || g_psx_cyc_bb_defer || !web_plain_store_allowed(addr)) return 0;
    return width;
}

static inline int web_retire_store(CPUState *cpu, uint32_t pc, unsigned rs, unsigned rt,
                                   uint32_t addr, unsigned width) {
    if (!web_try_charge(cpu)) return 0;
    if (rs) cpu->read_absorb[rs] = 0;
    if (rt) cpu->read_absorb[rt] = 0;
    psx_cyc_lds(cpu);
    g_debug_last_store_pc = pc;
    web_plain_store(addr, cpu->gpr[rt], width);
    return 1;
}

// Keep LW and SW separate so the compiler can fold the width, alignment
// and extension checks on the common path. Use the same timing and store
// guards as narrower accesses.
static inline int web_memory(CPUState *cpu, uint32_t pc, const WebDecoded *d) {
    unsigned rs = d->rs, rt = d->rt, op = d->op;
    uint32_t addr = cpu->gpr[rs] + d->arg;
    if (op == 0x23) {
        if (addr >= 0xc0000000u || (addr & 3) || psx_ws_is_cull_plane_nx_site(pc) ||
            psx_ws_is_cull_xclip_load_site(pc)) return 0;
        uint32_t phys = addr & 0x1fffffffu;
        if (phys < 0x00800000u) return web_try_load(cpu, addr, rs, rt, 0x23);
        if (phys - 0x1f800000u < 1024)
            return web_scratch_load(cpu, phys - 0x1f800000u, rs, rt, 0x23);
        return 0;
    }
    if (op == 0x2b) {
        if (!web_store_width(cpu, pc, 0x2b, addr)) return 0;
        return web_retire_store(cpu, pc, rs, rt, addr, 4);
    }
    if (op >= 0x28) {
        unsigned width = web_store_width(cpu, pc, op, addr);
        return width && web_retire_store(cpu, pc, rs, rt, addr, width);
    }
    if (addr >= 0xc0000000u) return 0;
    switch (op) {
    case 0x21: case 0x25: if (addr & 1) return 0; break;
    case 0x20: case 0x24: break;
    default: return 0;
    }
    uint32_t phys = addr & 0x1fffffffu;
    if (phys < 0x00800000u) return web_try_load(cpu, addr, rs, rt, op);
    if (phys - 0x1f800000u < 1024)
        return web_scratch_load(cpu, phys - 0x1f800000u, rs, rt, op);
    return 0;
}

// Fuse a branch and a common ALU or plain RAM slot. Both fetches and
// charges must be safe before committing either instruction. Keep JAL with
// a store in the ordinary decoder because the store can change the callee.
static inline int web_branch_pair(CPUState *cpu, uint32_t pc, const WebDecoded *d,
                                  unsigned slot_wait) {
    if ((pc & 0x1fffffffu) >= 0x1ffffcu || !web_fetch_hit(pc + 4) ||
        psx_next_service_cycle - psx_cycle_count <= (uint64_t)g_psx_cyc_batch + 2 + slot_wait)
        return 0;
    uint32_t target = d->arg;
    unsigned rs = d->rs, rt = d->rt;
    switch (d->op) {
    case 0:
        if (d->word != 0x03e00008u || (cpu->gpr[31] & 3)) return 0;
        target = cpu->gpr[31];
        break;
    case 2:
        rs = rt = 0;
        break;
    case 3: {
        // Never cache the decision to enter an interpreted callee.
        extern int overlay_loader_is_candidate(uint32_t);
        uint32_t phys = target & 0x1fffffffu;
        if (!is_local_dirty_target(target) || overlay_loader_is_candidate(phys) ||
            !dirty_ram_word_looks_decodable(fetch_word(phys))) return 0;
        rs = 31;
        rt = 0;
        break;
    }
    case 4: case 5:
        if ((cpu->gpr[rs] != cpu->gpr[rt]) ^ (d->op & 1u)) target = pc + 8;
        break;
    case 6: case 7:
        if (((int32_t)cpu->gpr[rs] > 0) ^ (d->op & 1u)) target = pc + 8;
        rt = 0;
        break;
    default: return 0;
    }
    uint32_t slot = fetch_word((pc + 4) & 0x1fffffffu);
    unsigned op = op_field(slot), a = rs_field(slot), b = rt_field(slot);
    unsigned dst = op ? b : rd_field(slot);
    // The slot sees the new link, even if it immediately overwrites it.
    uint32_t x = d->op == 3 && a == 31 ? pc + 8 : cpu->gpr[a];
    uint32_t y = d->op == 3 && b == 31 ? pc + 8 : cpu->gpr[b];
    uint32_t value = 0, address = 0;
    unsigned width = 0;
    if (!slot) value = 0;
    else if (op == 9) {
        uint32_t widened;
        if (psx_ws_angle_site(pc + 4, slot, &widened) ||
            psx_ws_is_cull_bias_site(pc + 4)) return 0;
        value = x + (uint32_t)simm16_field(slot);
    } else if (op == 0 && funct_field(slot) == 0x21) value = x + y;
    else if (op == 0 && funct_field(slot) == 0x25) value = x | y;
    else if (op == 0 && funct_field(slot) == 0x26) value = x ^ y;
    // Bitstream loops often shift the next word or mask a field in the
    // slot. Keep the same operand roles and link visibility as web_basic_alu.
    else if (op == 12) value = x & imm16_field(slot);
    else if (op == 13) value = x | imm16_field(slot);
    else if (op == 14) value = x ^ imm16_field(slot);
    else if (op == 0 && funct_field(slot) == 0x24) value = x & y;
    else if (op == 0 && !a && funct_field(slot) == 0) value = y << shamt_field(slot);
    else if (op == 0 && !a && funct_field(slot) == 2) value = y >> shamt_field(slot);
    else if (op == 0 && !a && funct_field(slot) == 3)
        value = (uint32_t)((int32_t)y >> shamt_field(slot));
    else if (op == 0 && funct_field(slot) == 4) value = y << (x & 31);
    else if (op == 0 && funct_field(slot) == 6) value = y >> (x & 31);
    else if (op == 0 && funct_field(slot) == 7) value = (uint32_t)((int32_t)y >> (x & 31));
    else if (op == 0 && funct_field(slot) == 0x27) value = ~(x | y);
    else if (op == 0 && funct_field(slot) == 0x23) {
        if (!a && psx_ws_is_cull_negsub_site(pc + 4)) return 0;
        value = x - y;
    } else if (op == 15 && !a) {
        if (psx_ws_is_signed_x_bound_site(pc + 4, slot)) return 0;
        value = (uint32_t)imm16_field(slot) << 16;
    } else if (op >= 0x20 && op <= 0x25 && op != 0x22) {
        // Resolve the base after forwarding JAL's link. Restrict this to
        // plain RAM, just like web_memory. MMIO and alignment exceptions
        // must see the ordinary branch and slot together.
        address = x + (uint32_t)simm16_field(slot);
        if (address >= 0xc0000000u || (address & 0x1fffffffu) >= 0x00800000u ||
            ((op & 1) && (address & 1)) ||
            (op == 0x23 && ((address & 3) || psx_ws_is_cull_plane_nx_site(pc + 4) ||
                            psx_ws_is_cull_xclip_load_site(pc + 4))) ||
            !web_load_enabled(op) || !web_load_room(slot_wait + 1)) return 0;
    } else if (op >= 0x28 && d->op != 3) {
        address = x + (uint32_t)simm16_field(slot);
        width = web_store_width(cpu, pc + 4, op, address);
        if (!width) return 0;
    } else return 0;

    // The reservation above includes any pending batch. Neither charge
    // can fail or reach a device deadline, even if both credits are zero.
    web_try_charge(cpu);
    if (rs) cpu->read_absorb[rs] = 0;
    if (rt) cpu->read_absorb[rt] = 0;
    psx_cyc_lds(cpu);
    if (d->op == 3) cpu->gpr[31] = pc + 8;
    // Movie Assist also charges the delay slot. Its branch wait already
    // published the pending batch and the reservation covers both charges.
    psx_cycle_count += slot_wait;
    if (width) web_retire_store(cpu, pc + 4, a, b, address, width);
    else if (op >= 0x20) web_retire_load(cpu, address, a, b, op);
    else web_finish_alu(cpu, pc + 4, op, a, b, dst, dst, value);
    cpu->pc = target;
    return 1;
}

// The result counts outer-loop instructions. A fused delay slot is counted
// separately by the dispatcher, as in exec_delay_slot. Passing NULL forbids
// transfers when the caller itself is executing a delay slot. Specialize
// the zero-wait loop so ordinary gameplay has no movie bookkeeping.
static inline __attribute__((always_inline)) unsigned web_run_timed(
        CPUState *cpu, uint32_t pc, uint32_t insn, uint32_t stop,
        unsigned budget, int *transfer, unsigned wait) {
    if (!budget || !web_can_start_run(pc)) return 0;
    WebBlock *block = web_lookup(pc);
    // No successful operation can suspend or change feature flags. Check
    // page/stop distances once. Guest tag and deadline checks stay per op.
    unsigned left = (4096 - (pc & 4095)) >> 2;
    if (budget > left) budget = left;
    if (budget > WEB_BLOCK_SIZE) budget = WEB_BLOCK_SIZE;
    if (stop > pc && !(stop & 3) && (stop - pc) / 4 < budget) budget = (stop - pc) / 4;
    unsigned done = 0;
    for (;;) {
        if (!web_fetch_hit(pc) || psx_cycle_count + 1 >= psx_next_service_cycle) break;
        WebDecoded *d = &block->ops[done];
        if (done >= block->valid || d->word != insn) {
            web_decode(d, pc, insn);
            block->valid = done + 1;
        }
        // web_step charged the first wait through the device scheduler.
        // Subsequent waits publish any RAM load batch as psx_advance_cycles
        // would. Leave the entire next operation to web_step at a deadline.
        const uint64_t before = psx_cycle_count;
        const uint32_t pending = g_psx_cyc_batch, limit = g_psx_cyc_batch_limit;
        if (wait && done) {
            const uint64_t delta = (uint64_t)pending + wait;
            if (delta + 1 >= psx_next_service_cycle - before) break;
            psx_cycle_count += delta;
            if (pending) g_psx_cyc_batch = g_psx_cyc_batch_limit = 0;
        }
        int retired;
        if (d->op >= 0x20) {
            retired = web_memory(cpu, pc, d);
        } else if (d->op == 10 || d->op == 11 ||
                   (!d->op && (funct_field(insn) & ~1u) == 0x2a)) {
            retired = web_compare_alu(cpu, pc, insn);
        } else if ((d->op >= 2 && d->op <= 7) || insn == 0x03e00008u) {
            if (transfer && web_branch_pair(cpu, pc, d, wait)) {
                *transfer = 1;
                return done + 1;
            }
            retired = 0;
        } else retired = web_basic_alu(cpu, pc, d);
        if (!retired) {
            // A rejected fast path has no side effects. Undo only our wait
            // so the full decoder charges it exactly once on re-entry.
            if (wait && done) {
                psx_cycle_count = before;
                g_psx_cyc_batch = pending;
                g_psx_cyc_batch_limit = limit;
            }
            break;
        }
        if (++done == budget) break;
        pc += 4;
        insn = fetch_word(pc & 0x1fffffffu);
    }
    return done;
}

static __attribute__((noinline)) unsigned web_run_block(
        CPUState *cpu, uint32_t pc, uint32_t insn, uint32_t stop,
        unsigned budget, int *transfer) {
    return web_run_timed(cpu, pc, insn, stop, budget, transfer, 0);
}

static __attribute__((noinline)) unsigned web_run_movie(
        CPUState *cpu, uint32_t pc, uint32_t insn, uint32_t stop,
        unsigned budget, int *transfer, unsigned wait) {
    return web_run_timed(cpu, pc, insn, stop, budget, transfer, wait);
}

#if !defined(PSX_HAS_GAME_DISPATCH) && !defined(PSX_HAS_RECOMP_NET)
// Stay outside the suspendable dispatch loop across short local branches.
// Stop before any edge needing the full interrupt pump. A continuation
// fetches the live target word again, including after delay-slot stores.
// As in web_step, budget counts branch instructions but not their slots.
static __attribute__((noinline)) unsigned web_run_chain(
        CPUState *cpu, uint32_t pc, uint32_t insn, uint32_t stop,
        unsigned budget, int *transfer, uint32_t *next) {
    extern int web_try_quiet_edge(CPUState *, uint32_t);
    extern int overlay_loader_is_candidate(uint32_t);
    unsigned total = 0;
    for (unsigned edges = 0; ; ++edges) {
        int jumped = 0;
        unsigned n = web_run_block(cpu, pc, insn, stop, budget - total, &jumped);
        total += n;
        if (total) *next = pc + 4*n;
        *transfer = jumped;
        // A zero-length block after a completed edge leaves next at the
        // first untouched PC. The dispatcher handles its slow path there.
        if (!jumped || total == budget || edges == 15 ||
            g_psx_call_bail || g_rfe_escape_pending) return total;
        uint32_t target = cpu->pc, phys = target & 0x1fffffffu;
        if (target == stop || !target || (target & 3) || phys >= 0x200000u ||
            !is_local_dirty_target(target) || overlay_loader_is_candidate(phys))
            return total;
        if (!psx_interrupts_checked_at_current_cycle(target) &&
            !web_try_quiet_edge(cpu, target)) return total;
        // The caller accounts for total at exit and the final slot if
        // jumped. Only internal branch slots need a separate charge here.
        ++g_dirty_ram_insns_run;
        s_last_dirty_irq_pump_insns = g_dirty_ram_insns_run + total;
        pc = target;
        insn = fetch_word(phys);
    }
}
#endif
