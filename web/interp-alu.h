/* Called from the normal interpreter loop and delay slots only. Common
 * ALU operations with a cache hit and no device deadline do not need the
 * large, suspendable decoder. Reject before mutating any state. */
#include "pgxp.h"
static inline __attribute__((always_inline)) int web_try_alu(
        CPUState *cpu, uint32_t pc, uint32_t insn) {
    unsigned op = op_field(insn);
    if (op && op != 9 && (op < 12 || op > 14)) return 0;
    unsigned rs = rs_field(insn), rt = rt_field(insn), rd = rd_field(insn);
    unsigned dst = op ? rt : rd;
    unsigned a = cpu->gpr[rs], b = cpu->gpr[rt], value;
    if (!op) {
        switch (funct_field(insn)) {
        case 0: value = b << shamt_field(insn); rs = 0; break;
        case 2: value = b >> shamt_field(insn); rs = 0; break;
        case 3: value = (uint32_t)((int32_t)b >> shamt_field(insn)); rs = 0; break;
        case 0x21: value = a + b; break;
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
        default: value = a ^ imm16_field(insn); break;
        }
    }
    if (s_ld_pend_armed || g_ls_replay_active || g_event_step_conservative ||
        g_precise_mode || (pc & 0x1fffffffu) < DIRTY_RAM_KERNEL_WINDOW_END ||
        g_psx_icache_active < 0 ||
        (g_psx_icache_active && g_psx_icache_tv[(pc & 0xffcu) >> 2] != pc) ||
        // Match psx_advance_cycles. A pending batch must flush first, and
        // equality means service is due on this very instruction.
        g_psx_cyc_batch || psx_cycle_count + 1 >= psx_next_service_cycle ||
        pgxp_enabled() || psx_ws_backdrop_preload()) return 0;

    exec_pc_table_record(pc);
    /* Same order as interp_cyc_step. The fixed register roles replace
     * a variable bit-mask walk. Never clear the credit in slot zero. */
    uint8_t *credit = &cpu->read_absorb[cpu->read_absorb_which];
    if (*credit) --*credit;
    else ++psx_cycle_count;
    if (rs) cpu->read_absorb[rs] = 0;
    if (rt) cpu->read_absorb[rt] = 0;
    if (!op && rd) cpu->read_absorb[rd] = 0;
    psx_cyc_lds(cpu);
    cpu->gpr[dst] = value;
    cpu->gpr[0] = 0;
    return 1;
}
