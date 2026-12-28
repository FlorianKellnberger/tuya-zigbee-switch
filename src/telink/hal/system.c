#include "hal/system.h"
#pragma pack(push, 1)
#include "tl_common.h"
#include "zb_api.h"
#pragma pack(pop)
#include <stdbool.h>
#include <stdint.h>

void hal_system_reset(void) {
    // Telink 8258 system reset
    mcu_reset();
}

hal_reset_reason_t hal_system_get_reset_reason(void) {
    return HAL_RESET_REASON_UNKNOWN; // Not implemented for Telink
}

hal_hang_info_t hal_system_get_hang_info(void) {
    return (hal_hang_info_t){ 0 }; // Not implemented for Telink
}

void hal_factory_reset(void) {
    zb_factoryReset();
}
