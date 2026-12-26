#include "diagnostics.h"
#include "base_components/battery.h"
#include "base_components/relay.h"
#include "device_config/nvm_items.h"
#include "hal/adc.h"
#include "hal/nvm.h"
#include "hal/system.h"
#include "hal/tasks.h"
#include "hal/timer.h"
#include "hal/zigbee.h"
#include <stdbool.h>
#include <stddef.h>

#define TICK_INTERVAL_MS            10000
// Battery devices should sleep as long as possible
#define TICK_INTERVAL_BATTERY_MS    600000
// Write the relay state to flash after the relay pulse, not during it
#define SAVE_RELAY_DELAY_MS         200
#define MS_PER_MINUTE               60000

extern relay_t   relays[];
extern uint8_t   relays_cnt;
extern battery_t battery;

diagnostics_t diagnostics;

static bool       initialized      = false;
static bool       supply_supported = true;
static hal_task_t tick_task;
static hal_task_t save_relay_task;

static uint8_t  any_on         = 0; // Current state
static uint8_t  saved_relay_on = 0; // State in flash
static uint32_t last_ms        = 0;
static uint32_t uptime_rest_ms = 0;
static uint32_t on_rest_ms     = 0;

static bool is_battery_device(void) {
    return battery.pin != HAL_INVALID_PIN;
}

static uint8_t any_relay_on(void) {
    for (int i = 0; i < relays_cnt; i++) {
        if (relays[i].on) {
            return 1;
        }
    }
    return 0;
}

static void increment(uint16_t *counter) {
    if (*counter < UINT16_MAX) {
        (*counter)++;
    }
}

static void update_times(void) {
    uint32_t now     = hal_millis();
    uint32_t elapsed = now - last_ms;

    last_ms = now;

    uptime_rest_ms         += elapsed;
    diagnostics.uptime_min += uptime_rest_ms / MS_PER_MINUTE;
    uptime_rest_ms         %= MS_PER_MINUTE;

    if (any_on) {
        on_rest_ms += elapsed;
        diagnostics.relay_on_min += on_rest_ms / MS_PER_MINUTE;
        on_rest_ms %= MS_PER_MINUTE;
    }
}

void diagnostics_sample_supply(void) {
    // Battery devices already report their voltage
    if (!initialized || !supply_supported || is_battery_device()) {
        return;
    }

    uint16_t mv = hal_adc_read_supply_mv();
    if (mv == 0) {
        supply_supported = false; // A failed measurement is slow, don't repeat it
        return;
    }

    uint16_t *min = any_on ? &diagnostics.supply_min_relay_on_mv
                             : &diagnostics.supply_min_relay_off_mv;
    if (*min == 0 || mv < *min) {
        *min = mv;
    }
    diagnostics.supply_mv = mv;
}

static void on_parent_lost(void) {
    increment(&diagnostics.parent_loss_count);
    if (any_on) {
        increment(&diagnostics.parent_loss_count_relay_on);
    }
    diagnostics_sample_supply();
}

static void on_parent_switched(void) {
    increment(&diagnostics.parent_switch_count);
}

static void on_parent_check(const hal_parent_check_result_t *result) {
    diagnostics.parent_check_count = result->count;
    diagnostics.parent_rssi        = result->parent_rssi;
    diagnostics.best_router_rssi   = result->best_rssi;
    diagnostics.best_router        = result->best_router;
    diagnostics.tx_power           = result->tx_power;
    diagnostics.missed_ack         = result->missed_ack;
}

static void tick(void *arg) {
    (void)arg;
    update_times();
    diagnostics_sample_supply();
    hal_tasks_schedule(&tick_task, is_battery_device() ? TICK_INTERVAL_BATTERY_MS
                                                       : TICK_INTERVAL_MS);
}

static void save_relay(void *arg) {
    (void)arg;
    if (any_on == saved_relay_on) {
        return;
    }
    if (hal_nvm_write(NV_ITEM_RELAY_WAS_ON, sizeof(any_on), &any_on) ==
        HAL_NVM_SUCCESS) {
        saved_relay_on = any_on;
    }
}

void diagnostics_on_relay_change(void) {
    if (!initialized) {
        return;
    }
    update_times();
    any_on = any_relay_on();
    hal_tasks_unschedule(&save_relay_task);
    if (any_on != saved_relay_on) {
        hal_tasks_schedule(&save_relay_task, SAVE_RELAY_DELAY_MS);
    }
}

static uint16_t load_counter(uint8_t item) {
    uint16_t value = 0;

    if (hal_nvm_read(item, sizeof(value), (uint8_t *)&value) != HAL_NVM_SUCCESS) {
        return 0;
    }
    return value;
}

static void increment_saved(uint8_t item, uint16_t *counter) {
    increment(counter);
    hal_nvm_write(item, sizeof(*counter), (uint8_t *)counter);
}

void diagnostics_init(void) {
    hal_hang_info_t hang = hal_system_get_hang_info();

    diagnostics.reset_reason          = hal_system_get_reset_reason();
    diagnostics.hang_address          = hang.address;
    diagnostics.hang_caller           = hang.caller;
    diagnostics.reboot_count          = load_counter(NV_ITEM_REBOOT_COUNT);
    diagnostics.reboot_count_relay_on =
        load_counter(NV_ITEM_REBOOT_COUNT_RELAY_ON);

    if (hal_nvm_read(NV_ITEM_RELAY_WAS_ON, sizeof(saved_relay_on),
                     &saved_relay_on) != HAL_NVM_SUCCESS) {
        saved_relay_on = 0;
    }

    increment_saved(NV_ITEM_REBOOT_COUNT, &diagnostics.reboot_count);
    if (saved_relay_on) {
        increment_saved(NV_ITEM_REBOOT_COUNT_RELAY_ON,
                        &diagnostics.reboot_count_relay_on);
    }

    diagnostics.parent_rssi      = HAL_NO_RSSI;
    diagnostics.best_router_rssi = HAL_NO_RSSI;
    diagnostics.best_router      = 0xffff;
    diagnostics.tx_power         = HAL_NO_RSSI;
    diagnostics.missed_ack       = HAL_NO_MISSED_ACK;

    tick_task.handler       = tick;
    save_relay_task.handler = save_relay;
    hal_tasks_init(&tick_task);
    hal_tasks_init(&save_relay_task);

    last_ms     = hal_millis();
    initialized = true;

    hal_zigbee_register_on_parent_lost_callback(on_parent_lost);
    hal_zigbee_register_on_parent_switched_callback(on_parent_switched);
    hal_zigbee_register_on_parent_check_callback(on_parent_check);
    hal_zigbee_register_on_poll_callback(diagnostics_sample_supply);
    diagnostics_on_relay_change();
    diagnostics_sample_supply();
    hal_tasks_schedule(&tick_task, is_battery_device() ? TICK_INTERVAL_BATTERY_MS
                                                       : TICK_INTERVAL_MS);
}
