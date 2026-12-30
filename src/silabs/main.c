#ifdef SL_COMPONENT_CATALOG_PRESENT
#include "sl_component_catalog.h"
#endif
#include "sl_system_init.h"
#if defined(SL_CATALOG_POWER_MANAGER_PRESENT)
#include "sl_power_manager.h"
#endif
#if defined(SL_CATALOG_KERNEL_PRESENT)
#include "sl_system_kernel.h"
#else
#include "sl_system_process_action.h"
#endif // SL_CATALOG_KERNEL_PRESENT

#include "app/framework/include/af.h"
#include "em_cmu.h"
#include "em_gpio.h"
#include "em_wdog.h"

#include "app.h"
#include "base_components/button.h"
#include "base_components/led.h"
#include "base_components/network_indicator.h"
#include "base_components/relay.h"
#include "device_config/config_nv.h"
#include "device_config/config_parser.h"
#include "hal/gpio.h"
#include "hal/timer.h"
#include "hal/zigbee.h"
#include "zigbee/basic_cluster.h"
#include "zigbee/consts.h"
#include "zigbee/general_commands.h"
#include "zigbee/relay_cluster.h"
#include "zigbee/switch_cluster.h"

// TODO: make configurable via ZCL
#define POLLING_INTERVAL_MS    100

// Hardware watchdog: resets the device if the main loop hangs.
// Period 256k cycles of the 32768 Hz LFRCO = ~8 s, fed in the main loop and by
// the SDK's halResetWatchdog() calls (stack, OTA), see zigbee*.slcp. The SDK
// already arms it at start (halInit); this sets it up for the application.
// Not running in EM2: the loop (where the dog is fed) only runs when the
// MCU wakes up, and sleeping longer than the period (e.g. battery devices
// with a long poll interval) would reset the device in a loop. A real hang
// happens while the CPU is awake, which the watchdog still catches.
static void init_watchdog(void) {
    CMU_ClockEnable(cmuClock_WDOG0, true);

    // Series 2 has no clock field in WDOG_Init_TypeDef: pick the clock here, so
    // the period does not depend on the default of the part (ULFRCO would make
    // it 32 times longer). The clock can only change while the dog is off.
    WDOGn_Enable(WDOG0, false);
    CMU_ClockSelectSet(cmuClock_WDOG0, cmuSelect_LFRCO);

    WDOG_Init_TypeDef init = WDOG_INIT_DEFAULT;
    init.perSel   = wdogPeriod_256k;
    init.enable   = true;
    init.em2Run   = false;
    init.debugRun = false;
    init.warnSel  = wdogWarnTime75pct;

    WDOGn_Init(WDOG0, &init);

    // Interrupt after ~6 s without feeding: saves where the firmware hangs, see
    // hal/system.c. Highest priority, to get through a hang in another interrupt.
    WDOGn_IntClear(WDOG0, WDOG_IF_WARN);
    WDOGn_IntEnable(WDOG0, WDOG_IEN_WARN);
    NVIC_ClearPendingIRQ(WDOG0_IRQn);
    NVIC_SetPriority(WDOG0_IRQn, 0);
    NVIC_EnableIRQ(WDOG0_IRQn);
}

void drop_old_ota_image_if_any() {
    // Drop old OTA image if any exists
    // Allows to re-download FORCE image multiple times
    uint32_t currentOffset =
        sl_zigbee_af_ota_storage_driver_retrieve_last_stored_offset_cb();

    if (currentOffset > 0) {
        printf("Dropping old OTA image, current offset: %lu\n", currentOffset);
        sl_zigbee_af_ota_storage_clear_temp_data_cb();
    }
}

// Defined in hal/system.c
void silabs_save_reset_cause(void);

int main(void) {
    // Must be first, the SDK init clears the register
    silabs_save_reset_cause();

    // Initialize Silicon Labs device, system, service(s) and protocol stack(s).
    // Note that if the kernel is present, processing task(s) will be created by
    // this call.
    sl_system_init();

    app_init();

    drop_old_ota_image_if_any();

    init_watchdog();

    // Switch should never "long poll", as it should always be somewhat reactive
    // to ZCL commands.
    sl_zigbee_af_set_short_poll_interval_ms_cb(POLLING_INTERVAL_MS);
    sl_zigbee_af_set_long_poll_interval_ms_cb(POLLING_INTERVAL_MS);

#if defined(SL_CATALOG_KERNEL_PRESENT)
    // Start the kernel. Task(s) created in app_init() will start running.
    sl_system_kernel_start();
#else // SL_CATALOG_KERNEL_PRESENT
    while (1) {
        // Do not remove this call: Silicon Labs components process action routine
        // must be called from the super loop.
        sl_system_process_action();

        // Application process.
        app_task();

        WDOGn_Feed(WDOG0);

        // Let the CPU go to sleep if the system allow it.
#if defined(SL_CATALOG_POWER_MANAGER_PRESENT)
        sl_power_manager_sleep();
#endif // SL_CATALOG_POWER_MANAGER_PRESENT
    }
#endif // SL_CATALOG_KERNEL_PRESENT

    return 0;
}
