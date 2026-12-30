#include "hal/system.h"
#include "app/framework/include/af.h"
#include "em_device.h"
#include "hal.h"
#include "hal/zigbee.h"
#include "micro-common.h"
#include <stdbool.h>
#include <stdint.h>

// Raw reset cause register, saved before the SDK clears it
static uint32_t reset_cause = 0;

#define RESET_CAUSE_BROWNOUT                                                   \
        (EMU_RSTCAUSE_DVDDBOD | EMU_RSTCAUSE_DVDDLEBOD | EMU_RSTCAUSE_DECBOD | \
         EMU_RSTCAUSE_AVDDBOD | EMU_RSTCAUSE_IOVDD0BOD)

// Where the firmware hung. Written by the watchdog warning interrupt ~2 s before
// the reset. Not cleared at startup, so it survives the reset. The memory holds
// random values after a power loss, hence the check value.
#define HANG_RECORD_MAGIC    0x48414E47UL

static __attribute__((noinit)) volatile struct {
    uint32_t address;
    uint32_t caller;
    uint32_t check;
} hang_record;

static hal_hang_info_t hang_info;

void silabs_save_reset_cause(void) {
    reset_cause = EMU->RSTCAUSE;

    uint32_t address = hang_record.address;
    uint32_t caller  = hang_record.caller;

    if (hang_record.check == (address ^ caller ^ HANG_RECORD_MAGIC)) {
        hang_info.address = address;
        hang_info.caller  = caller;
    }
    hang_record.check = ~(address ^ caller ^ HANG_RECORD_MAGIC); // Use it once
}

// Only for the interrupt below. frame = registers saved by the CPU on interrupt
// entry: r0, r1, r2, r3, r12, lr, pc, xpsr.
__attribute__((used)) void silabs_watchdog_warning(const uint32_t *frame) {
    WDOG0->IF_CLR       = WDOG_IF_WARN;
    hang_record.address = frame[6];
    hang_record.caller  = frame[5];
    hang_record.check   = frame[6] ^ frame[5] ^ HANG_RECORD_MAGIC;
}

// Naked: a normal function would move the stack pointer before we can read it
__attribute__((naked)) void WDOG0_IRQHandler(void) {
    __asm volatile (
        "tst lr, #4                \n"
        "ite eq                    \n"
        "mrseq r0, msp             \n"
        "mrsne r0, psp             \n"
        "b silabs_watchdog_warning \n");
}

hal_reset_reason_t hal_system_get_reset_reason(void) {
    // The order matters: after a power-on reset the other bits are not valid
    if (reset_cause & EMU_RSTCAUSE_POR) {
        return HAL_RESET_REASON_POWER_ON;
    }
    if (reset_cause & RESET_CAUSE_BROWNOUT) {
        return HAL_RESET_REASON_BROWNOUT;
    }
    if (reset_cause & (EMU_RSTCAUSE_WDOG0 | EMU_RSTCAUSE_WDOG1)) {
        return HAL_RESET_REASON_WATCHDOG;
    }
    if (reset_cause & EMU_RSTCAUSE_LOCKUP) {
        return HAL_RESET_REASON_CRASH;
    }
    if (reset_cause & EMU_RSTCAUSE_SYSREQ) {
        // The SDK also resets this way after an assert or fault
        switch (halGetResetInfo()) {
        case RESET_CRASH:
        case RESET_FLASH:
        case RESET_FATAL:
        case RESET_FAULT:
            return HAL_RESET_REASON_CRASH;

        default:
            return HAL_RESET_REASON_SOFTWARE;
        }
    }
    if (reset_cause & EMU_RSTCAUSE_PIN) {
        return HAL_RESET_REASON_PIN;
    }
    return HAL_RESET_REASON_UNKNOWN;
}

hal_hang_info_t hal_system_get_hang_info(void) {
    // The record is also written if a slow step recovers before the reset
    if (hal_system_get_reset_reason() != HAL_RESET_REASON_WATCHDOG) {
        return (hal_hang_info_t){ 0 };
    }
    return hang_info;
}

void hal_system_reset(void) {
    halReboot();
}

void hal_factory_reset(void) {
    hal_zigbee_leave_network();
    sl_zigbee_clear_binding_table();
}
