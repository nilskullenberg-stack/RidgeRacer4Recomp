// Compile against the configured web runtime so the test exercises the
// actual branch and idle detector gates, including their private counters.
#include <assert.h>
#include "interrupts.c"
#include "psx_cycles.c"

uint32_t i_stat, i_mask;
uint64_t g_guest_store_count, g_mmio_access_count;
int g_psx_call_bail, g_ls_suppress_record, g_ls_replay_active, g_ls_mode, g_precise_mode;
int psx_netplay_active(void) { return 0; }
int psx_selfcheck_enabled(void) { return 0; }
static int pending;
int savestate_pending(void) { return pending; }

int main(void) {
    CPUState cpu = {0};
    uint32_t pc = 0x80010000;
    g_idle_skip_enabled = 1;
    psx_cycle_count = 100;
    assert(web_try_quiet_edge(&cpu, pc));
    assert(s_last_interrupt_check_pc == pc && s_last_interrupt_check_cycle == 100);
    assert(!web_try_quiet_edge(&cpu, pc));
    ++g_guest_store_count;
    assert(web_try_quiet_edge(&cpu, pc));
    ++g_mmio_access_count;
    assert(web_try_quiet_edge(&cpu, pc));
    assert(!web_try_quiet_edge(&cpu, 0));

    uint32_t next = pc + 4;
    i_stat = i_mask = 1;
    assert(!web_try_quiet_edge(&cpu, next));
    i_mask = 0;
    cpu.cop0[COP0_CAUSE] = cpu.cop0[COP0_SR] = 0x100;
    assert(!web_try_quiet_edge(&cpu, next));
    cpu.cop0[COP0_SR] = 0;
    g_psx_cyc_batch = 1;
    assert(!web_try_quiet_edge(&cpu, next));
    g_psx_cyc_batch = 0;
    g_psx_cyc_local_acc = &next;
    assert(!web_try_quiet_edge(&cpu, next));
    g_psx_cyc_local_acc = NULL;
    int *gate[] = { &in_exception, &s_defer_switch_pending, &g_ls_suppress_record,
                    &g_ls_mode, &g_precise_mode, &g_psx_call_bail };
    for (unsigned i = 0; i < sizeof gate / sizeof *gate; ++i) {
        *gate[i] = 1;
        assert(!web_try_quiet_edge(&cpu, next));
        *gate[i] = 0;
    }
    assert(s_idle_pc == pc && s_fast_maintenance == 3 && s_irq_path_entry == 3);
    for (unsigned i = 3; i < 63; ++i)
        assert(web_try_quiet_edge(&cpu, next + 4 * i));
    pending = 1;
    assert(!web_try_quiet_edge(&cpu, next));
    pending = 0;
    assert(s_fast_maintenance == 63 && s_irq_path_fast_none == 63);
    assert(psx_cycle_count == 100 && !g_idle_skip_cycles);
    // Multiples of 64 can have pending requests. The main handler must
    // also see the 16K periodic maintenance edge and counter rollover.
    s_fast_maintenance = 16383;
    assert(!web_try_quiet_edge(&cpu, next));
    s_fast_maintenance = UINT32_MAX;
    assert(!web_try_quiet_edge(&cpu, next));
    assert(s_fast_maintenance == UINT32_MAX);
    s_fast_maintenance = 0;
    g_idle_skip_enabled = -1;
    assert(!web_try_quiet_edge(&cpu, next));
    g_idle_skip_enabled = 0;
    uint32_t last = s_last_interrupt_check_pc;
    assert(web_try_quiet_edge(&cpu, next));
    assert(s_last_interrupt_check_pc == last && s_idle_pc == last);
    g_idle_skip_enabled = 1;
    g_ls_replay_active = 1;
    assert(web_try_quiet_edge(&cpu, next));
    assert(s_idle_pc == last && s_last_interrupt_check_pc == next);
    g_ls_replay_active = 0;
    // A new candidate must invalidate an old snapshot, even if the
    // detector was just about to skip a fixed-point loop.
    s_idle_streak = IDLE_STREAK_MIN - 1;
    s_idle_have_snap = 1;
    assert(web_try_quiet_edge(&cpu, next + 4));
    assert(!s_idle_have_snap && !web_try_quiet_edge(&cpu, next + 4));
    assert(!g_idle_skip_cycles && psx_cycle_count == 100);
    // Publish a deferred load batch at an ordinary quiet edge only when
    // its last cycle falls strictly before the device deadline.
    g_psx_cyc_batch = 6;
    g_psx_cyc_batch_limit = 64;
    psx_next_service_cycle = 106;
    assert(!web_try_quiet_edge(&cpu, next));
    assert(g_psx_cyc_batch == 6 && psx_cycle_count == 100);
    psx_next_service_cycle = 107;
    assert(web_try_quiet_edge(&cpu, next));
    assert(psx_cycle_count == 106 && !g_psx_cyc_batch && !g_psx_cyc_batch_limit);
    puts("Branch, IRQ, idle and maintenance gates passed.");
}
