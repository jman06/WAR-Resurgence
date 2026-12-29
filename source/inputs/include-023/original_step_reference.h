static inline void oracle_step_clock(uint32_t pc)
{
    ++machine.instructions;
    if (machine.profile && (machine.instructions & 0x3ffffu) == 0 &&
        machine.profile_count < sizeof machine.profile_pc / sizeof machine.profile_pc[0]) {
        machine.profile_pc[machine.profile_count++] = pc;
    }
    if (machine.instructions > machine.instruction_limit) {
        stop("instruction-budget", machine.instructions);
    }
    if ((machine.instructions & 0xffffu) == 0) {
#if WAR_GUEST_FIBERS
        if (machine.live_enabled && !war_live_pace(&machine.live_view,machine.instructions))
            stop("host-live-pacing-unavailable",machine.instructions);
#endif
        advance_devices();
    }
    if ((machine.instructions & 1) == 0) {
        r5000_timer_tick(&machine.timer);
    }
}


void oracle_step_unobserved(uint32_t pc, unsigned delay_slot)
{
    machine.pc=pc;
#if !WAR_IMAGE_IS_FIXTURE
    if (!delay_slot && !machine.exception_active && (machine.status & 7u) == 1u &&
        ((machine.cause & machine.status & 0x300u) ||
         pc == 0x80011050u || machine.instructions >= machine.next_irq_poll)) {
        machine.next_irq_poll = machine.instructions + 0x10000u;
        enter_interrupt(pc);
    }
#else
    (void)delay_slot;
#endif
    oracle_step_clock(pc);
}

