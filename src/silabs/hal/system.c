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

#define RESET_CAUSE_BROWNOUT                                                \
        (EMU_RSTCAUSE_DVDDBOD | EMU_RSTCAUSE_DVDDLEBOD | EMU_RSTCAUSE_DECBOD | \
         EMU_RSTCAUSE_AVDDBOD | EMU_RSTCAUSE_IOVDD0BOD)

void silabs_save_reset_cause(void) {
    reset_cause = EMU->RSTCAUSE;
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

void hal_system_reset(void) {
    halReboot();
}

void hal_factory_reset(void) {
    hal_zigbee_leave_network();
    sl_zigbee_clear_binding_table();
}
