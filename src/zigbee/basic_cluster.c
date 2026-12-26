#include "basic_cluster.h"
#include "base_components/diagnostics.h"
#include "base_components/network_indicator.h"
#include "build_date.h"
#include "cluster_common.h"
#include "consts.h"
#include "device_config/config_nv.h"
#include "device_config/config_parser.h"
#include "device_config/device_params_nv.h"
#include "device_config/nvm_items.h"
#include "device_config/reset.h"
#include "hal/nvm.h"
#include "hal/tasks.h"
#include "hal/zigbee.h"
#include <stddef.h>

#ifdef HAL_SILABS
#include "silabs_config.h"
#endif

const uint8_t zclVersion   = 0x03;
const uint8_t appVersion   = 0x03;
const uint8_t stackVersion = 0x02;
const uint8_t hwVersion    = 0x00;

// Power source - set at runtime based on battery config
uint8_t powerSource = POWER_SOURCE_MAINS_1_PHASE; // 0x01 default

const uint16_t cluster_revision = 0x01;
DEF_STR(STRINGIFY_VALUE(VERSION_STR), swBuildId);
extern network_indicator_t network_indicator;

void basic_cluster_store_attrs_to_nv();
void basic_cluster_load_attrs_from_nv();

// Writing any non-zero value makes the device rejoin the network and pick the
// best parent again, e.g. after a new router was added. It always reads 0.
static uint8_t    force_rejoin = 0;
static hal_task_t force_rejoin_task;

// Give the stack time to send the write attribute response first
#define FORCE_REJOIN_DELAY_MS    1000

static void force_rejoin_handler(void *arg) {
    (void)arg;
    hal_zigbee_rejoin();
}

void basic_cluster_callback_attr_write_trampoline(uint16_t attribute_id) {
    basic_cluster_store_attrs_to_nv();
    if (attribute_id == ZCL_ATTR_BASIC_DEVICE_CONFIG) {
        device_config_str.data[device_config_str.size] =
            0;              // NULL terminate the string
        device_config_write_to_nv();
        schedule_reboot(0); // Use default delay
    }
    if (attribute_id == ZCL_ATTR_BASIC_STATUS_LED_STATE) {
        network_indicator_from_manual_state(&network_indicator);
    }
    if (attribute_id == ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT) {
        device_params_set_multi_press_reset_count(g_multi_press_reset_count);
    }
    if (attribute_id == ZCL_ATTR_BASIC_HOLD_RESET_TIME) {
        device_params_set_hold_reset_time(g_hold_reset_time_s);
        apply_hold_reset_time();
    }
    if (attribute_id == ZCL_ATTR_BASIC_FORCE_REJOIN) {
        if (force_rejoin != 0) {
            force_rejoin = 0;
            hal_tasks_schedule(&force_rejoin_task, FORCE_REJOIN_DELAY_MS);
        }
    }
}

void basic_cluster_add_to_endpoint(zigbee_basic_cluster *cluster,
                                   hal_zigbee_endpoint *endpoint) {
    // Set power source based on runtime battery configuration
    if (battery.pin != HAL_INVALID_PIN) {
        powerSource = POWER_SOURCE_BATTERY;
    }

    force_rejoin_task.handler = force_rejoin_handler;
    hal_tasks_init(&force_rejoin_task);

    diagnostics_init();

    // Initialize build date buffer
    zb_build_date_init(ZB_BUILD_DATE_YYYYMMDD);

    // Fill Attrs

    SETUP_ATTR(0, ZCL_ATTR_BASIC_ZCL_VER, ZCL_DATA_TYPE_UINT8, ATTR_READONLY,
               zclVersion);

    SETUP_ATTR(1, ZCL_ATTR_BASIC_APP_VER, ZCL_DATA_TYPE_UINT8, ATTR_READONLY,
               appVersion);
    SETUP_ATTR(2, ZCL_ATTR_BASIC_STACK_VER, ZCL_DATA_TYPE_UINT8, ATTR_READONLY,
               stackVersion);
    SETUP_ATTR(3, ZCL_ATTR_BASIC_HW_VER, ZCL_DATA_TYPE_UINT8, ATTR_READONLY,
               hwVersion);
    SETUP_ATTR(4, ZCL_ATTR_BASIC_MFR_NAME, ZCL_DATA_TYPE_CHAR_STR, ATTR_READONLY,
               cluster->manuName);
    SETUP_ATTR(5, ZCL_ATTR_BASIC_MODEL_ID, ZCL_DATA_TYPE_CHAR_STR, ATTR_READONLY,
               cluster->modelId);
    SETUP_ATTR(6, ZCL_ATTR_BASIC_POWER_SOURCE, ZCL_DATA_TYPE_ENUM8, ATTR_READONLY,
               powerSource);
    SETUP_ATTR(7, ZCL_ATTR_BASIC_DEV_ENABLED, ZCL_DATA_TYPE_BOOLEAN,
               ATTR_WRITABLE, cluster->deviceEnable);
    SETUP_ATTR(8, ZCL_ATTR_BASIC_SW_BUILD_ID, ZCL_DATA_TYPE_CHAR_STR,
               ATTR_READONLY, swBuildId);
    SETUP_ATTR(9, ZCL_ATTR_BASIC_DATE_CODE, ZCL_DATA_TYPE_CHAR_STR, ATTR_READONLY,
               ZB_BUILD_DATE_YYYYMMDD);
    SETUP_ATTR(10, ZCL_ATTR_GLOBAL_CLUSTER_REVISION, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, cluster_revision);
    SETUP_ATTR(11, ZCL_ATTR_BASIC_DEVICE_CONFIG, ZCL_DATA_TYPE_LONG_CHAR_STR,
               ATTR_WRITABLE, device_config_str);
    SETUP_ATTR(12, ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT, ZCL_DATA_TYPE_UINT8,
               ATTR_WRITABLE, g_multi_press_reset_count);
    SETUP_ATTR(13, ZCL_ATTR_BASIC_HOLD_RESET_TIME, ZCL_DATA_TYPE_UINT8,
               ATTR_WRITABLE, g_hold_reset_time_s);
    SETUP_ATTR(14, ZCL_ATTR_BASIC_FORCE_REJOIN, ZCL_DATA_TYPE_UINT8,
               ATTR_WRITABLE, force_rejoin);
    SETUP_ATTR(15, ZCL_ATTR_BASIC_RESET_REASON, ZCL_DATA_TYPE_ENUM8,
               ATTR_READONLY, diagnostics.reset_reason);
    SETUP_ATTR(16, ZCL_ATTR_BASIC_REBOOT_COUNT, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.reboot_count);
    SETUP_ATTR(17, ZCL_ATTR_BASIC_PARENT_LOSS_COUNT, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.parent_loss_count);
    SETUP_ATTR(18, ZCL_ATTR_BASIC_REBOOT_COUNT_RELAY_ON, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.reboot_count_relay_on);
    SETUP_ATTR(19, ZCL_ATTR_BASIC_PARENT_LOSS_COUNT_RELAY_ON, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.parent_loss_count_relay_on);
    SETUP_ATTR(20, ZCL_ATTR_BASIC_UPTIME, ZCL_DATA_TYPE_UINT32,
               ATTR_READONLY, diagnostics.uptime_min);
    SETUP_ATTR(21, ZCL_ATTR_BASIC_RELAY_ON_TIME, ZCL_DATA_TYPE_UINT32,
               ATTR_READONLY, diagnostics.relay_on_min);
    SETUP_ATTR(22, ZCL_ATTR_BASIC_SUPPLY_VOLTAGE, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.supply_mv);
    SETUP_ATTR(23, ZCL_ATTR_BASIC_SUPPLY_MIN_RELAY_OFF, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.supply_min_relay_off_mv);
    SETUP_ATTR(24, ZCL_ATTR_BASIC_SUPPLY_MIN_RELAY_ON, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.supply_min_relay_on_mv);
    SETUP_ATTR(25, ZCL_ATTR_BASIC_PARENT_SWITCH_COUNT, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.parent_switch_count);
    SETUP_ATTR(26, ZCL_ATTR_BASIC_PARENT_CHECK_COUNT, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.parent_check_count);
    SETUP_ATTR(27, ZCL_ATTR_BASIC_PARENT_RSSI, ZCL_DATA_TYPE_INT8,
               ATTR_READONLY, diagnostics.parent_rssi);
    SETUP_ATTR(28, ZCL_ATTR_BASIC_BEST_ROUTER_RSSI, ZCL_DATA_TYPE_INT8,
               ATTR_READONLY, diagnostics.best_router_rssi);
    SETUP_ATTR(29, ZCL_ATTR_BASIC_BEST_ROUTER, ZCL_DATA_TYPE_UINT16,
               ATTR_READONLY, diagnostics.best_router);
    SETUP_ATTR(30, ZCL_ATTR_BASIC_TX_POWER, ZCL_DATA_TYPE_INT8,
               ATTR_READONLY, diagnostics.tx_power);
    SETUP_ATTR(31, ZCL_ATTR_BASIC_MISSED_ACK, ZCL_DATA_TYPE_UINT8,
               ATTR_READONLY, diagnostics.missed_ack);
    SETUP_ATTR(32, ZCL_ATTR_BASIC_HANG_ADDRESS, ZCL_DATA_TYPE_UINT32,
               ATTR_READONLY, diagnostics.hang_address);
    SETUP_ATTR(33, ZCL_ATTR_BASIC_HANG_CALLER, ZCL_DATA_TYPE_UINT32,
               ATTR_READONLY, diagnostics.hang_caller);
    if (network_indicator.has_dedicated_led) {
        SETUP_ATTR(34, ZCL_ATTR_BASIC_STATUS_LED_STATE, ZCL_DATA_TYPE_BOOLEAN,
                   ATTR_WRITABLE, network_indicator.manual_state_when_connected);
    }

    endpoint->clusters[endpoint->cluster_count].cluster_id      = ZCL_CLUSTER_BASIC;
    endpoint->clusters[endpoint->cluster_count].attribute_count =
        network_indicator.has_dedicated_led ? 35 : 34;
    endpoint->clusters[endpoint->cluster_count].attributes = cluster->attr_infos;
    endpoint->clusters[endpoint->cluster_count].is_server  = 1;
    endpoint->cluster_count++;

    device_params_load_from_nv();
    basic_cluster_load_attrs_from_nv();
    if (hal_zigbee_get_network_status() == HAL_ZIGBEE_NETWORK_JOINED &&
        network_indicator.has_dedicated_led) {
        network_indicator_from_manual_state(&network_indicator);
    }
}

typedef struct {
    uint8_t network_led_on;
} zigbee_basic_cluster_config;

static zigbee_basic_cluster_config nv_config_buffer;

void basic_cluster_store_attrs_to_nv() {
    nv_config_buffer.network_led_on =
        network_indicator.manual_state_when_connected;

    hal_nvm_write(NV_ITEM_BASIC_CLUSTER_DATA, sizeof(zigbee_basic_cluster_config),
                  (uint8_t *)&nv_config_buffer);
}

void basic_cluster_load_attrs_from_nv() {
    hal_nvm_status_t st = hal_nvm_read(NV_ITEM_BASIC_CLUSTER_DATA,
                                       sizeof(zigbee_basic_cluster_config),
                                       (uint8_t *)&nv_config_buffer);

    if (st != HAL_NVM_SUCCESS) {
        return;
    }
    network_indicator.manual_state_when_connected =
        nv_config_buffer.network_led_on;
}
