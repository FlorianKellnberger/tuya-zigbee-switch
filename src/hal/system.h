#ifndef _HAL_SYSTEM_H_
#define _HAL_SYSTEM_H_

/** Why the microcontroller started. Values are exposed via Zigbee, keep them. */
typedef enum {
    HAL_RESET_REASON_UNKNOWN  = 0, // Not known or not supported by the platform
    HAL_RESET_REASON_POWER_ON = 1, // Supply was gone completely
    HAL_RESET_REASON_BROWNOUT = 2, // Supply dropped below the minimum voltage
    HAL_RESET_REASON_WATCHDOG = 3, // Firmware hung
    HAL_RESET_REASON_SOFTWARE = 4, // Requested by firmware: OTA, config change
    HAL_RESET_REASON_PIN      = 5, // Reset pin, e.g. programmer
    HAL_RESET_REASON_CRASH    = 6, // Assert, fault or CPU lockup
} hal_reset_reason_t;

/** Get the reason of the last start */
hal_reset_reason_t hal_system_get_reset_reason(void);

/**
 * Reset the system/microcontroller
 */
void __attribute__((noreturn)) hal_system_reset(void);

void hal_factory_reset(void);

#endif /* _HAL_SYSTEM_H_ */
