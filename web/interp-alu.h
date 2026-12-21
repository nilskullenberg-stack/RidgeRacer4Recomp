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

static inline int web_can_start_run(uint32_t pc) {
    if (s_ld_pend_armed || g_ls_replay_active || g_event_step_conservative ||
        g_precise_mode || (pc & 0x1fffffffu) < DIRTY_RAM_KERNEL_WINDOW_END ||
        g_psx_icache_active < 0 ||
        (g_psx_icache_active && g_psx_icache_tv[(pc & 0xffcu) >> 2] != pc) ||
        psx_cycle_count + 1 >= psx_next_service_cycle ||
        pgxp_enabled() || psx_ws_backdrop_preload()) return 0;
    return 1;
}

static inline __attribute__((always_inline)) int web_finish_alu(
        CPUState *cpu, uint32_t pc, unsigned op, unsigned rs, unsigned rt,
        unsigned rd, unsigned dst, unsigned value) {
    if (!web_can_start_run(pc)) return 0;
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
        CPUState *cpu, uint32_t pc, uint32_t insn) {
    unsigned op = op_field(insn);
    if (op && op != 9 && (op < 12 || op > 15)) return 0;
    unsigned rs = rs_field(insn), rt = rt_field(insn), rd = rd_field(insn);
    unsigned dst = op ? rt : rd;
    unsigned a = cpu->gpr[rs], b = cpu->gpr[rt], value;
    if (!op) {
        switch (funct_field(insn)) {
        case 0: value = b << shamt_field(insn); rs = 0; break;
        case 2: value = b >> shamt_field(insn); rs = 0; break;
        case 3: value = (uint32_t)((int32_t)b >> shamt_field(insn)); rs = 0; break;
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
            value = a + (uint32_t)simm16_field(insn);
            break;
        }
        case 12: value = a & imm16_field(insn); break;
        case 13: value = a | imm16_field(insn); break;
        case 14: value = a ^ imm16_field(insn); break;
        default: // LUI has no source register dependency.
            if (psx_ws_is_signed_x_bound_site(pc, insn)) return 0;
            rs = 0;
            value = (uint32_t)imm16_field(insn) << 16;
            break;
        }
    }
    return web_finish_alu(cpu, pc, op, rs, rt, rd, dst, value);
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

static inline int web_try_alu(CPUState *cpu, uint32_t pc, uint32_t insn) {
    return web_basic_alu(cpu, pc, insn) || web_compare_alu(cpu, pc, insn);
}

// Aligned RAM LW after the interpreter's address, feature and cache checks.
// A normal load charges at most eight cycles including the base and fudge.
// Reserve room for both charges before touching the interlock. At deadlines
// use the framework path so devices see each intermediate state.
static __attribute__((noinline)) int web_try_load(
        CPUState *cpu, uint32_t addr, unsigned rs, unsigned rt) {
    if (g_psx_load_delay <= 0 || g_ls_mode || g_ds_recording ||
        g_ls_replay_active || g_event_step_conservative || psx_in_device_service ||
        g_psx_cyc_local_acc || g_psx_cyc_bb_defer) return 0;

    uint32_t pending = g_psx_cyc_batch;
    uint32_t limit = g_psx_cyc_batch_limit;
    if (!pending) {
        if (psx_next_service_cycle <= psx_cycle_count) return 0;
        uint64_t room = psx_next_service_cycle - psx_cycle_count;
        limit = room < PSX_CYC_BATCH_SOFT ? (uint32_t)room : PSX_CYC_BATCH_SOFT;
    }
    if (pending >= limit || limit - pending <= 8) return 0;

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
    memcpy(&cpu->gpr[rt], g_psx_ram + (addr & 0x1fffffu), 4);
    cpu->gpr[0] = 0;
    return 1;
}

extern void psx_write_word(uint32_t, uint32_t);
extern int web_plain_store_allowed(uint32_t addr);
extern void web_plain_store(uint32_t addr, uint32_t value);

// Check each word access separately. The caller verified the run can start,
// and no successful instruction in a run can invoke device service.
static inline int web_linear_word(CPUState *cpu, uint32_t pc, uint32_t insn) {
    unsigned op = op_field(insn), rs = rs_field(insn), rt = rt_field(insn);
    uint32_t addr = cpu->gpr[rs] + (uint32_t)simm16_field(insn);
    if ((addr & 3u) || (addr & 0x1fffffffu) >= 0x00800000u ||
        (g_psx_icache_active && g_psx_icache_tv[(pc & 0xffcu) >> 2] != pc) ||
        psx_ws_is_cull_plane_nx_site(pc) || psx_ws_is_cull_xclip_load_site(pc)) return 0;
    if (op == 0x23) return web_try_load(cpu, addr, rs, rt);
    if (cpu->write_word != psx_write_word || g_ls_mode || g_ds_recording ||
        psx_in_device_service || g_psx_cyc_local_acc || g_psx_cyc_bb_defer ||
        psx_cycle_count + 1 >= psx_next_service_cycle ||
        !web_plain_store_allowed(addr) || !web_try_charge(cpu)) return 0;
    if (rs) cpu->read_absorb[rs] = 0;
    if (rt) cpu->read_absorb[rt] = 0;
    psx_cyc_lds(cpu);
    g_debug_last_store_pc = pc;
    web_plain_store(addr, cpu->gpr[rt]);
    return 1;
}

// Keep branch slots out of the large suspendable dispatcher.
static __attribute__((noinline)) int web_alu_slot(CPUState *cpu, uint32_t pc, uint32_t insn) {
    return web_try_alu(cpu, pc, insn);
}

// Stay outside Asyncify for straight-line operations. Each instruction still
// checks the cache and its own service deadline. No branches, device
// calls or deferred instruction fetches can be part of a successful run.
static __attribute__((noinline)) unsigned web_run_linear(
        CPUState *cpu, uint32_t pc, uint32_t insn, uint32_t stop, unsigned budget) {
    unsigned done = 0;
    while (done < budget) {
        // LW and SW differ only in opcode bit 3.
        if ((op_field(insn) & ~8u) == 0x23u) {
            if ((!done && !web_can_start_run(pc)) || !web_linear_word(cpu, pc, insn)) break;
        } else if (!web_try_alu(cpu, pc, insn)) break;
        ++done;
        pc += 4;
        // Let the dispatcher handle returns and dirty-page transitions.
        if (done == budget || pc == stop || (pc & 0xfffu) < 4u ||
            (pc & 0x1fffffffu) >= 0x200000u) break;
        // A preceding store may have rewritten this very instruction.
        insn = fetch_word(pc & 0x1fffffffu);
    }
    return done;
}
