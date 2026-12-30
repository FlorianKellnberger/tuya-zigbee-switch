#include "hal/system.h"
#include "hal/zigbee.h"
#include "stub/machine_io.h"
#include <stdio.h>
#include <stdlib.h>

void hal_system_reset(void) {
    io_log("SYSTEM",
           "System reset requested - performing graceful stub shutdown");
    io_log("SYSTEM",
           "In real hardware, this would trigger a complete system reset");
    io_log("SYSTEM", "Stub application exiting with code 0");
    exit(0);
}

hal_reset_reason_t hal_system_get_reset_reason(void) {
    const char *reason = getenv("STUB_RESET_REASON");

    return reason ? (hal_reset_reason_t)atoi(reason) : HAL_RESET_REASON_UNKNOWN;
}

hal_hang_info_t hal_system_get_hang_info(void) {
    const char *    address = getenv("STUB_HANG_ADDRESS");
    const char *    caller  = getenv("STUB_HANG_CALLER");
    hal_hang_info_t info    = {
        .address = address ? (uint32_t)strtoul(address, NULL, 0) : 0,
        .caller  = caller ? (uint32_t)strtoul(caller,   NULL, 0) : 0,
    };

    return info;
}

void hal_factory_reset(void) {
    io_log("SYSTEM", "Factory reset requested - performing stub factory reset");
    io_log(
        "SYSTEM",
        "In real hardware, this would clear all non-volatile memory to defaults");

    hal_zigbee_leave_network();
}
