#include "hal/zigbee.h"

#include "app/framework/include/af.h"
#include "app/framework/plugin/ota-client/ota-client.h"
#include "hal/tasks.h"
#include "hal/timer.h"
#include "network-steering.h"
#include "scan-dispatch.h"
#include <stddef.h>
#include <string.h>

#define MAX_CLUSTERS    32
#define MAX_ATTRS       128

sl_zigbee_af_endpoint_type_t      endpoint_type_buffer[ZCL_FIXED_ENDPOINT_COUNT];
sl_zigbee_af_cluster_t            clusters_buffer[MAX_CLUSTERS];
sl_zigbee_af_attribute_metadata_t attributes_buffer[MAX_ATTRS];

hal_zigbee_endpoint *hal_endpoints;
uint8_t hal_endpoints_cnt;
static hal_zcl_activity_callback_t zcl_activity_callback = NULL;

static void notify_zcl_activity(void) {
    if (zcl_activity_callback != NULL) {
        zcl_activity_callback();
    }
}

hal_zigbee_cluster *find_hal_cluster(uint8_t endpoint,
                                     sl_zigbee_af_cluster_id_t clusterId) {
    return hal_zigbee_find_cluster(hal_endpoints, hal_endpoints_cnt, endpoint,
                                   clusterId);
}

hal_zigbee_attribute *find_hal_attr(uint8_t endpoint,
                                    sl_zigbee_af_cluster_id_t clusterId,
                                    sl_zigbee_af_attribute_id_t attributeId) {
    return hal_zigbee_find_attribute(hal_endpoints, hal_endpoints_cnt, endpoint,
                                     clusterId, attributeId);
}

static uint32_t on_command_callback(sl_service_opcode_t opcode,
                                    sl_service_function_context_t *context) {
    assert(opcode == SL_SERVICE_FUNCTION_TYPE_ZCL_COMMAND);

    sl_zigbee_af_cluster_command_t *cmd =
        (sl_zigbee_af_cluster_command_t *)context->data;
    hal_zigbee_cluster *hal_cluster = find_hal_cluster(
        cmd->apsFrame->destinationEndpoint, cmd->apsFrame->clusterId);
    if (hal_cluster == NULL || hal_cluster->cmd_callback == NULL)
        return SL_ZIGBEE_ZCL_STATUS_UNSUP_COMMAND;

    uint8_t *payload     = NULL;
    uint16_t payload_len = 0;
    if (cmd->bufLen > cmd->payloadStartIndex) {
        payload     = cmd->buffer + cmd->payloadStartIndex;
        payload_len = cmd->bufLen - cmd->payloadStartIndex;
    }

    hal_zigbee_cmd_result_t res = hal_cluster->cmd_callback(
        cmd->apsFrame->destinationEndpoint, cmd->apsFrame->clusterId,
        cmd->commandId, payload, payload_len);
    if (res == HAL_ZIGBEE_CMD_SKIPPED) {
        return SL_ZIGBEE_ZCL_STATUS_UNSUP_COMMAND;
    }
    sl_zigbee_af_status_t status = SL_ZIGBEE_ZCL_STATUS_SUCCESS;
    if (res == HAL_ZIGBEE_INVALID_VALUE) {
        status = SL_ZIGBEE_ZCL_STATUS_INVALID_VALUE;
    } else if (res == HAL_ZIGBEE_MALFORMED_COMMAND) {
        status = SL_ZIGBEE_ZCL_STATUS_MALFORMED_COMMAND;
    } else if (res == HAL_ZIGBEE_ACTION_DENIED) {
        status = SL_ZIGBEE_ZCL_STATUS_ACTION_DENIED;
    }
    sl_zigbee_af_send_immediate_default_response(status);
    return status;
}

static bool should_trigger_zcl_activity(const sl_zigbee_af_cluster_command_t *cmd) {
    if (cmd == NULL) {
        return false;
    }

    // Passive global Default Response (0x0B) should not re-arm fast polling
    if (!cmd->clusterSpecific &&
        cmd->commandId == ZCL_DEFAULT_RESPONSE_COMMAND_ID) {
        return false;
    }

    // Passive OTA Query Next Image Response with NO_IMAGE_AVAILABLE (0x98)
    // should not re-arm fast polling
    if (cmd->clusterSpecific &&
        cmd->apsFrame != NULL &&
        cmd->apsFrame->clusterId == ZCL_OTA_BOOTLOAD_CLUSTER_ID &&
        cmd->direction == ZCL_DIRECTION_SERVER_TO_CLIENT &&
        cmd->commandId == ZCL_QUERY_NEXT_IMAGE_RESPONSE_COMMAND_ID &&
        cmd->buffer != NULL &&
        cmd->bufLen > cmd->payloadStartIndex &&
        cmd->buffer[cmd->payloadStartIndex] == SL_ZIGBEE_ZCL_STATUS_NO_IMAGE_AVAILABLE) {
        return false;
    }

    return true;
}

bool sl_zigbee_af_pre_command_received_cb(sl_zigbee_af_cluster_command_t *cmd) {
    if (should_trigger_zcl_activity(cmd)) {
        notify_zcl_activity();
    }
    return false;
}

void hal_zigbee_init(hal_zigbee_endpoint *endpoints, uint8_t endpoints_cnt) {
    hal_endpoints     = endpoints;
    hal_endpoints_cnt = endpoints_cnt;

    // Disable all endpoints of the ZAP config first: the ones not set up below
    // must not show up without a model id
    for (int i = 0; i < ZCL_FIXED_ENDPOINT_COUNT; i++) {
        sl_zigbee_af_endpoint_enable_disable(sli_zigbee_af_endpoints[i].endpoint,
                                             false);
    }

    // Avoid settings more endpoints then device supports
    endpoints_cnt = endpoints_cnt <= ZCL_FIXED_ENDPOINT_COUNT
                      ? endpoints_cnt
                      : ZCL_FIXED_ENDPOINT_COUNT;

    sl_zigbee_af_endpoint_type_t *     endpoint_type_ptr = endpoint_type_buffer;
    sl_zigbee_af_cluster_t *           cluster_ptr       = clusters_buffer;
    sl_zigbee_af_attribute_metadata_t *attr_ptr          = attributes_buffer;

    for (int i = 0; i < endpoints_cnt; i++) {
        sli_zigbee_af_endpoints[i].endpoint      = endpoints[i].endpoint;
        sli_zigbee_af_endpoints[i].profileId     = endpoints[i].profile_id;
        sli_zigbee_af_endpoints[i].deviceId      = endpoints[i].device_id;
        sli_zigbee_af_endpoints[i].deviceVersion = endpoints[i].device_version;
        sli_zigbee_af_endpoints[i].endpointType  = endpoint_type_ptr;

        endpoint_type_ptr->clusterCount = endpoints[i].cluster_count;
        endpoint_type_ptr->cluster      = cluster_ptr;
        endpoint_type_ptr->endpointSize = 0;

        hal_zigbee_cluster *clusters = endpoints[i].clusters;
        bool full = false;

        for (int j = 0; j < endpoints[i].cluster_count; j++) {
            // Stop instead of writing past the buffers. Endpoint 1 starts with
            // Basic and OTA, so the device stays reachable to fix its config.
            if (cluster_ptr - clusters_buffer >= MAX_CLUSTERS ||
                (attr_ptr - attributes_buffer) + clusters[j].attribute_count >
                MAX_ATTRS) {
                printf("ZIGBEE: config too big, endpoint %d cut at cluster %d\r\n",
                       endpoints[i].endpoint, j);
                endpoint_type_ptr->clusterCount = j;
                full = true;
                break;
            }
            cluster_ptr->clusterId      = clusters[j].cluster_id;
            cluster_ptr->clusterSize    = 0;
            cluster_ptr->attributeCount = clusters[j].attribute_count;
            cluster_ptr->mask           =
                clusters[j].is_server ? CLUSTER_MASK_SERVER : CLUSTER_MASK_CLIENT;
            cluster_ptr->attributes = attr_ptr;

            hal_zigbee_attribute *attributes = clusters[j].attributes;

            for (int l = 0; l < clusters[j].attribute_count; l++) {
                attr_ptr->attributeId   = attributes[l].attribute_id;
                attr_ptr->attributeType = attributes[l].data_type_id;
                attr_ptr->size          = attributes[l].size;
                attr_ptr->mask          = ATTRIBUTE_MASK_EXTERNAL_STORAGE;
                if (attributes[l].flag == ATTR_WRITABLE) {
                    attr_ptr->mask |= ATTRIBUTE_MASK_WRITABLE;
                }
                attr_ptr++;
            }

            if (clusters[j].cmd_callback) {
                sl_zigbee_subscribe_to_zcl_commands(
                    clusters[j].cluster_id, 0xFFFF,
                    clusters[j].is_server ? ZCL_DIRECTION_CLIENT_TO_SERVER
                                  : ZCL_DIRECTION_SERVER_TO_CLIENT,
                    on_command_callback);
            }
            cluster_ptr++;
        }

        if (endpoint_type_ptr->clusterCount > 0) {
            sl_zigbee_af_endpoint_enable_disable(
                sli_zigbee_af_endpoints[i].endpoint, true);
        }
        endpoint_type_ptr++;
        if (full) {
            break;
        }
    }
}

void hal_zigbee_notify_attribute_changed(uint8_t endpoint, uint16_t cluster_id,
                                         uint16_t attribute_id) {
    hal_zigbee_cluster *  cluster = find_hal_cluster(endpoint, cluster_id);
    hal_zigbee_attribute *attr    =
        find_hal_attr(endpoint, cluster_id, attribute_id);

    if (attr == NULL) {
        return;
    }
    sl_zigbee_af_reporting_attribute_change_cb(
        endpoint, cluster_id, attribute_id,
        cluster->is_server ? CLUSTER_MASK_SERVER : CLUSTER_MASK_CLIENT, 0,
        attr->data_type_id, attr->value);
}

static hal_attribute_change_callback_t attribute_change_callback = NULL;

void hal_zigbee_register_on_attribute_change_callback(
    hal_attribute_change_callback_t callback) {
    attribute_change_callback = callback;
}

void hal_zigbee_register_on_zcl_activity_callback(
    hal_zcl_activity_callback_t callback) {
    zcl_activity_callback = callback;
}

sl_zigbee_af_status_t sl_zigbee_af_external_attribute_read_cb(
    uint8_t endpoint, sl_zigbee_af_cluster_id_t clusterId,
    sl_zigbee_af_attribute_metadata_t *attributeMetadata,
    uint16_t manufacturerCode, uint8_t *buffer, uint16_t maxReadLength) {
    hal_zigbee_attribute *attr =
        find_hal_attr(endpoint, clusterId, attributeMetadata->attributeId);

    if (attr == NULL) {
        return SL_ZIGBEE_ZCL_STATUS_UNSUPPORTED_ATTRIBUTE;
    }
    if (maxReadLength < attr->size) {
        return SL_ZIGBEE_ZCL_STATUS_INSUFFICIENT_SPACE;
    }

    memmove(buffer, attr->value, attr->size);

    return SL_ZIGBEE_ZCL_STATUS_SUCCESS;
}

sl_zigbee_af_status_t sl_zigbee_af_external_attribute_write_cb(
    uint8_t endpoint, sl_zigbee_af_cluster_id_t clusterId,
    sl_zigbee_af_attribute_metadata_t *attributeMetadata,
    uint16_t manufacturerCode, uint8_t *buffer) {
    hal_zigbee_attribute *attr =
        find_hal_attr(endpoint, clusterId, attributeMetadata->attributeId);

    if (attr == NULL) {
        return SL_ZIGBEE_ZCL_STATUS_UNSUPPORTED_ATTRIBUTE;
    }
    memmove(attr->value, buffer, attr->size);

    if (attribute_change_callback != NULL) {
        attribute_change_callback(endpoint, clusterId, attr->attribute_id);
    }

    return SL_ZIGBEE_ZCL_STATUS_SUCCESS;
}

static bool network_steering_in_progress = false;

static void steering_network_up(void);

#ifdef END_DEVICE
// Provided by the zigbee_end_device_support component (end-device-move.c)
bool sl_zigbee_af_start_move_cb(void);
bool sl_zigbee_af_move_in_progress_cb(void);

static void rejoin_kick_ensure(void);
static void rejoin_kick_reset(void);

#endif

hal_zigbee_network_status_t hal_zigbee_get_network_status() {
    sl_zigbee_network_status_t ns = sl_zigbee_af_network_state();

    if (ns == SL_ZIGBEE_JOINED_NETWORK) {
        return HAL_ZIGBEE_NETWORK_JOINED;
    } else if (ns == SL_ZIGBEE_JOINING_NETWORK || network_steering_in_progress) {
        return HAL_ZIGBEE_NETWORK_JOINING;

#ifdef END_DEVICE
    } else if (ns == SL_ZIGBEE_JOINED_NETWORK_NO_PARENT) {
        // Lost the parent, but still has the network: the SDK rejoins (moves)
        // and the rejoin kick restarts it after the SDK gave up. Network
        // steering must not start here, it would never complete.
        rejoin_kick_ensure();
        return HAL_ZIGBEE_NETWORK_JOINING;
#endif
    } else {
        return HAL_ZIGBEE_NETWORK_NOT_JOINED;
    }
}

static hal_network_status_change_callback_t network_status_change_callback =
    NULL;

static void notify_network_status_change(void) {
    if (network_status_change_callback != NULL) {
        network_status_change_callback(hal_zigbee_get_network_status());
    }
}

void hal_register_on_network_status_change_callback(
    hal_network_status_change_callback_t callback) {
    network_status_change_callback = callback;
}

#ifdef END_DEVICE
static void parent_check_start(void);

#endif

// Same as the stock Tuya firmware (read from several flash dumps)
#define TX_POWER_DBM    11

void sl_zigbee_af_stack_status_cb(sl_status_t status) {
    if (status == SL_STATUS_NETWORK_UP) {
        // The stack restores the power stored when the device joined, which is
        // only 3 dBm (SDK default of network steering)
        if (sl_zigbee_get_radio_power() != TX_POWER_DBM) {
            sl_zigbee_set_radio_power(TX_POWER_DBM);
        }
        steering_network_up();
#ifdef END_DEVICE
        rejoin_kick_reset();
        parent_check_start();
    } else if (sl_zigbee_af_network_state() ==
               SL_ZIGBEE_JOINED_NETWORK_NO_PARENT) {
        // Parent lost: the SDK rejoins a few times, the kick takes over after
        rejoin_kick_ensure();
#endif
    }
    notify_network_status_change();
}

static hal_parent_lost_callback_t parent_lost_callback = NULL;

void hal_zigbee_register_on_parent_lost_callback(
    hal_parent_lost_callback_t callback) {
    parent_lost_callback = callback;
}

static hal_parent_switched_callback_t parent_switched_callback = NULL;

void hal_zigbee_register_on_parent_switched_callback(
    hal_parent_switched_callback_t callback) {
    parent_switched_callback = callback;
}

static hal_parent_check_callback_t parent_check_callback = NULL;

void hal_zigbee_register_on_parent_check_callback(
    hal_parent_check_callback_t callback) {
    parent_check_callback = callback;
}

static hal_poll_callback_t poll_callback = NULL;

void hal_zigbee_register_on_poll_callback(hal_poll_callback_t callback) {
    poll_callback = callback;
}

#ifdef END_DEVICE
static bool parent_lost = false;

#define POLLS_PER_CALLBACK               8

// Short poll interval while messages are pending, same as in main.c
#define SHORT_POLL_INTERVAL_MS           100
// Interval between polls while the parent does not answer
#define MISSED_POLL_RETRY_INTERVAL_MS    250

// Polls since the last call of missed_ack_take()
static uint32_t polls_sent   = 0;
static uint32_t polls_failed = 0;

// Too few transmissions give no useful share, e.g. right after a connect
#define MISSED_ACK_MIN_SENT    200

static bool missed_ack_reliable = false; // Of the last missed_ack_take()

// How well does the parent hear this device? The signal of the parent does not
// tell that, but every poll must be acknowledged. The radio repeats a poll a
// few times before it counts as failed, and the stack counts these repeats.
// Returns the share of transmissions without acknowledge and starts over.
static uint8_t missed_ack_take(void) {
    uint16_t counters[SL_ZIGBEE_COUNTER_TYPE_COUNT];

    sl_zigbee_read_and_clear_counters(counters, SL_ZIGBEE_COUNTER_TYPE_COUNT);
    uint32_t retries = counters[SL_ZIGBEE_COUNTER_MAC_TX_UNICAST_RETRY];
    uint32_t sent    = polls_sent + retries;
    uint32_t missed  = polls_failed + retries;

    polls_sent          = 0;
    polls_failed        = 0;
    missed_ack_reliable = sent >= MISSED_ACK_MIN_SENT;
    return sent == 0 ? HAL_NO_MISSED_ACK : (uint8_t)(missed * 100 / sent);
}

// Called by the SDK after every data poll, before it picks the next interval.
// After an unanswered poll the SDK retries at the short poll interval. That
// burns through the allowed misses within a fraction of a second, so a brief
// dropout ended in a full rejoin. Slow the retries down to bridge it.
void sl_zigbee_af_end_device_support_poll_completed_cb(sl_status_t status) {
    polls_sent++;
    if (status == SL_STATUS_MAC_NO_ACK_RECEIVED) {
        polls_failed++;
        sl_zigbee_af_set_short_poll_interval_ms_cb(MISSED_POLL_RETRY_INTERVAL_MS);
    } else if (status == SL_STATUS_OK || status == SL_STATUS_MAC_NO_DATA) {
        sl_zigbee_af_set_short_poll_interval_ms_cb(SHORT_POLL_INTERVAL_MS);
        parent_lost = false; // The parent answered
    }

    static uint8_t polls = 0;
    if (++polls >= POLLS_PER_CALLBACK) {
        polls = 0;
        if (poll_callback != NULL) {
            poll_callback();
        }
    }
}

// Called by the SDK before it starts looking for a new parent. It can repeat
// until a parent answers again, so only the first call counts as a loss.
bool sl_zigbee_af_end_device_support_lost_parent_connectivity_cb(void) {
    if (!parent_lost) {
        parent_lost = true;
        if (parent_lost_callback != NULL) {
            parent_lost_callback();
        }
    }
    return false; // Let the SDK rejoin
}

#endif

bool hal_zigbee_has_network_data(void) {
    // Also true in SL_ZIGBEE_JOINED_NETWORK_NO_PARENT, where the end device support rejoins
    return sl_zigbee_af_network_state() != SL_ZIGBEE_NO_NETWORK;
}

void hal_zigbee_leave_network() {
    sl_zigbee_leave_network(SL_ZIGBEE_LEAVE_NWK_WITH_NO_OPTION);
}

void hal_zigbee_rejoin() {
#ifdef END_DEVICE
    if (sl_zigbee_af_network_state() != SL_ZIGBEE_JOINED_NETWORK ||
        sl_zigbee_is_performing_rejoin() ||
        sl_zigbee_af_move_in_progress_cb()) {
        return;
    }
    // Secure rejoin on the current channel (mask 0): the stack scans for
    // beacons, picks the strongest parent it hears and keeps the network key,
    // bindings and settings. The parent check below corrects a bad pick. If
    // the rejoin fails, the device ends up without a parent and the usual
    // parent loss handling (move) takes over.
    sl_status_t st = sl_zigbee_find_and_rejoin_network(
        true, 0, SL_ZIGBEE_REJOIN_DUE_TO_APP_EVENT_1,
        SL_ZIGBEE_DEVICE_TYPE_UNCHANGED);
    if (st != SL_STATUS_OK) {
        sl_zigbee_af_start_move_cb();
    }
#endif
}

#ifdef END_DEVICE
// Parent check: the stack picks its parent from a single beacon request. If
// the answer of the best router gets lost, the device ends up on a worse one
// and stays there, even if the signal of its parent gets weaker later on.
// So listen a few more times after each (re)connect, then once every few
// minutes, and rejoin if another router is clearly stronger than the parent.
//
// A strong parent can still be a bad one: it may hardly hear this device. Then
// many transmissions are not acknowledged, no matter how strong its signal is.
// If that lasts for an hour, remember the parent as bad for some hours (a day if
// it happens again) and try the strongest other router that is not known as bad.
// So every router gets one try, also one that is new in the network. If all of
// them are bad, go back to the best of them. The stack would pick the strongest
// router again, so beacons of the bad ones are dropped during the rejoin.
#define PARENT_CHECK_DELAY_MS               10000
#define PARENT_CHECK_JITTER_MS              5000 // Not all devices at the same time
#define PARENT_CHECK_INTERVAL_MS            (5UL * 60 * 1000)
#define PARENT_CHECK_BATTERY_INTERVAL_MS    (60UL * 60 * 1000)
#define PARENT_CHECK_BATTERY_POLL_MS        10000 // Polls slower: on battery
#define PARENT_CHECK_SCAN_GAP_MS            500
#define PARENT_CHECK_SCANS                  4     // Needed for a decision to move
#define PARENT_CHECK_SCAN_DURATION          3     // 138 ms, same as the stack's rejoin
#define PARENT_CHECK_MAX_SCAN_MS            1000
#define PARENT_CHECK_MIN_GAIN_DB            10
#define PARENT_CHECK_MAX_REJOINS            3                      // Then keep the parent, whatever it is
#define PARENT_CHECK_PAUSE_MS               (6UL * 60 * 60 * 1000) // ... for this long
#define NO_RSSI                             HAL_NO_RSSI
#define NO_SENDER                           0xFFFF
#define MISSED_ACK_LIMIT                    15    // %, average of ...
#define MISSED_ACK_CHECKS                   12    // ... this many checks (1 h)
#define MISSED_ACK_TRY_CHECKS               3     // Enough after find_new_parent
#define MISSED_ACK_CALM                     10    // %, a check below is a good one
#define MISSED_ACK_MAX_CALM_CHECKS          2     // More: the parent itself is good
#define MISSED_ACK_MIN_RSSI                 (-75) // Of the router to move to
#define MISSED_ACK_MIN_GAIN                 5     // %, to go back to a bad router
#define MISSED_ACK_MAX_RETURNS              2     // To a bad router, per period
#define MISSED_ACK_PERIOD_MS                (24UL * 60 * 60 * 1000)
#define MISSED_ACK_RETRY_MS                 (3UL * 60 * 60 * 1000)
#define MISSED_ACK_REJOIN_MS                3000 // Longer than the rejoin scan
#define MAX_BAD_ROUTERS                     6

// Routers that hardly heard this device when they were its parent
typedef struct {
    uint16_t id;
    uint8_t  missed_ack; // %
    int8_t   rssi;       // In the last parent check
    bool     confirmed;  // Not only once: left out for the whole period
    uint32_t since_ms;
} bad_router_t;

static hal_task_t   parent_check_task;
static uint8_t      parent_check_scans_left  = 0;
static uint8_t      parent_check_scans_done  = 0;
static uint8_t      parent_check_rejoins     = 0;
static bool         parent_check_scanning    = false;
static uint16_t     parent_check_sender      = NO_SENDER;
static int8_t       parent_check_parent_rssi = NO_RSSI;
static int8_t       parent_check_best_rssi   = NO_RSSI; // Best other router
static uint16_t     parent_check_best_id     = NO_SENDER;
static uint16_t     parent_check_count       = 0;
static uint32_t     parent_check_scan_ms     = 0;
static bool         parent_check_moving      = false;
static uint16_t     parent_check_old_parent  = 0;
static uint8_t      missed_ack_values[MISSED_ACK_CHECKS]; // Of the last checks
static uint8_t      missed_ack_count     = 0;
static uint8_t      missed_ack_returns   = 0;             // In the current period
static uint32_t     missed_ack_period_ms = 0;             // Start of the period
static uint16_t     move_target          = NO_SENDER;     // Set during a move
static uint32_t     move_ms = 0;
static bad_router_t bad_routers[MAX_BAD_ROUTERS];
static uint8_t      bad_routers_cnt       = 0;
static bool         find_parent_requested = false; // By the user
static bool         find_parent_trying    = false; // New parent not judged yet

static bad_router_t *find_bad_router(uint16_t id) {
    for (int i = 0; i < bad_routers_cnt; i++) {
        if (bad_routers[i].id == id) {
            return &bad_routers[i];
        }
    }
    return NULL;
}

// Heavy traffic (e.g. updates of other devices) makes every router look bad. So
// a router that was bad once is only left out for some hours, then the signal
// decides again. If it is bad again, it is left out for the whole period.
static bool is_left_out(const bad_router_t *router) {
    return router != NULL &&
           (router->confirmed ||
            hal_millis() - router->since_ms < MISSED_ACK_RETRY_MS);
}

static void forget_bad_router(bad_router_t *router) {
    *router = bad_routers[--bad_routers_cnt]; // The order does not matter
}

// Called by the SDK before deep sleep (EM2). Keep the receiver on during a scan.
bool sl_zigbee_af_idle_sleep_ok_to_sleep_cb(uint32_t duration_ms) {
    (void)duration_ms;
    // Never block sleep for longer than a scan can take
    return !parent_check_scanning ||
           hal_millis() - parent_check_scan_ms > PARENT_CHECK_MAX_SCAN_MS;
}

// Called by the SDK for every received packet (weak, replaced here like the
// SDK component zigbee_packet_handoff does). The scan result does not tell who
// sent a beacon, so remember it here: this runs right before the scan result.
sl_zigbee_packet_action_t sli_zigbee_dispatch_packet_handoff_incoming_callback(
    sl_zigbee_zigbee_packet_type_t packet_type,
    sli_buffer_manager_buffer_t packet, uint8_t index, void *data,
    uint8_t data_len) {
    (void)packet;
    (void)index;
    (void)data_len;
    if (packet_type == SL_ZIGBEE_ZIGBEE_PACKET_TYPE_BEACON && data != NULL) {
        parent_check_sender = ((sl_zigbee_beacon_data_t *)data)->sender;
        // Only for a short time: if no other router takes this device, the
        // next attempt of the stack must be able to use the bad ones again
        if (move_target != NO_SENDER &&
            parent_check_sender != move_target &&
            is_left_out(find_bad_router(parent_check_sender)) &&
            hal_millis() - move_ms < MISSED_ACK_REJOIN_MS) {
            return SL_ZIGBEE_DROP_PACKET;
        }
    }
    return SL_ZIGBEE_ACCEPT_PACKET;
}

static void parent_check_schedule(uint8_t scans, uint32_t delay_ms) {
    parent_check_scans_left  = scans;
    parent_check_scans_done  = 0;
    parent_check_parent_rssi = NO_RSSI;
    parent_check_best_rssi   = NO_RSSI;
    parent_check_best_id     = NO_SENDER;
    for (int i = 0; i < bad_routers_cnt; i++) {
        bad_routers[i].rssi = NO_RSSI;
    }
    hal_tasks_schedule(&parent_check_task,
                       delay_ms + sl_zigbee_get_pseudo_random_number() %
                       PARENT_CHECK_JITTER_MS);
}

static bool parent_check_on_battery(void) {
    return sl_zigbee_af_get_long_poll_interval_ms_cb() >
           PARENT_CHECK_BATTERY_POLL_MS;
}

static void parent_check_schedule_next(void) {
    // Every scan costs battery, so battery devices listen less often
    parent_check_schedule(1, parent_check_on_battery()
                              ? PARENT_CHECK_BATTERY_INTERVAL_MS
                              : PARENT_CHECK_INTERVAL_MS);
}

static void parent_check_scan_handler(
    sl_zigbee_af_plugin_scan_dispatch_scan_results_t *results) {
    if (!sl_zigbee_af_scan_dispatch_scan_results_are_complete(results)) {
        uint8_t       own_pan_id[EXTENDED_PAN_ID_SIZE];
        uint16_t      sender = parent_check_sender;
        bad_router_t *bad_router;

        parent_check_sender = NO_SENDER;
        sl_zigbee_get_extended_pan_id(own_pan_id);
        if (results->network == NULL ||
            memcmp(results->network->extendedPanId, own_pan_id,
                   EXTENDED_PAN_ID_SIZE) != 0) {
            return;
        }
        if (sender == sl_zigbee_get_parent_id()) {
            if (results->rssi > parent_check_parent_rssi) {
                parent_check_parent_rssi = results->rssi;
            }
        } else if (is_left_out(bad_router = find_bad_router(sender))) {
            if (results->rssi > bad_router->rssi) {
                bad_router->rssi = results->rssi;
            }
        } else if (results->rssi > parent_check_best_rssi) {
            parent_check_best_rssi = results->rssi;
            parent_check_best_id   = sender;
        }
        return;
    }
    // A failed channel is reported separately, the scan only ends with OK
    if (results->status != SL_STATUS_OK &&
        !sl_zigbee_af_scan_dispatch_scan_results_are_failure(results)) {
        return;
    }
    parent_check_scanning = false;
    parent_check_scans_done++;
    if (parent_check_scans_left > 0) {
        parent_check_scans_left--;
    }
    hal_tasks_schedule(&parent_check_task, PARENT_CHECK_SCAN_GAP_MS);
}

static bool parent_check_found_better(void) {
    int8_t parent_rssi = parent_check_parent_rssi;

    if (parent_rssi == NO_RSSI) {
        // The parent did not answer. Use the running average over its data
        // packets, which can be old (0 = none yet).
        parent_rssi = sl_zigbee_get_avg_parent_rssi();
        if (parent_rssi == 0) {
            return false;
        }
    }
    return parent_check_best_rssi != NO_RSSI &&
           parent_check_best_rssi - parent_rssi >= PARENT_CHECK_MIN_GAIN_DB;
}

static void parent_check_move(uint16_t target) {
    move_target             = target;
    move_ms                 = hal_millis();
    parent_check_moving     = true;
    parent_check_old_parent = sl_zigbee_get_parent_id();
    hal_zigbee_rejoin(); // Checked again once connected
}

// Remembers the parent as bad. Returns false if there is no room for it.
static bool remember_bad_parent(uint8_t missed_ack, bool confirmed) {
    uint16_t      parent = sl_zigbee_get_parent_id();
    bad_router_t *router = find_bad_router(parent);

    if (router == NULL) {
        if (bad_routers_cnt >= MAX_BAD_ROUTERS) {
            return false;
        }
        router            = &bad_routers[bad_routers_cnt++];
        router->id        = parent;
        router->rssi      = NO_RSSI;
        router->confirmed = confirmed;
    } else if (confirmed ||
               hal_millis() - router->since_ms >= MISSED_ACK_RETRY_MS) {
        router->confirmed = true; // Bad again hours later
    }
    router->missed_ack = missed_ack;
    router->since_ms   = hal_millis();
    return true;
}

// The bad router to go back to, NO_SENDER if none was clearly better
static uint16_t best_bad_router(uint8_t missed_ack) {
    uint16_t parent = sl_zigbee_get_parent_id();
    uint16_t id     = NO_SENDER;
    uint8_t  best   = 0;

    for (int i = 0; i < bad_routers_cnt; i++) {
        bad_router_t *router = &bad_routers[i];
        if (router->id != parent && router->rssi >= MISSED_ACK_MIN_RSSI &&
            router->missed_ack + MISSED_ACK_MIN_GAIN <= missed_ack) {
            if (id == NO_SENDER || router->missed_ack < best) {
                id   = router->id;
                best = router->missed_ack;
            }
        }
    }
    return id;
}

static void missed_ack_add(uint8_t missed_ack) {
    missed_ack_values[missed_ack_count++ % MISSED_ACK_CHECKS] = missed_ack;
    if (missed_ack_count == 2 * MISSED_ACK_CHECKS) {
        missed_ack_count = MISSED_ACK_CHECKS; // Same place, but no overflow
    }
}

// Of the last checks with this parent, HAL_NO_MISSED_ACK if there was none
static uint8_t missed_ack_average(void) {
    uint8_t count = missed_ack_count < MISSED_ACK_CHECKS ? missed_ack_count
                                                          : MISSED_ACK_CHECKS;
    uint16_t sum = 0;

    if (count == 0) {
        return HAL_NO_MISSED_ACK;
    }
    for (int i = 0; i < count; i++) {
        sum += missed_ack_values[i];
    }
    return sum / count;
}

// Heavy traffic for a while also raises the average. A bad parent is bad in
// nearly every check.
static bool missed_ack_often_calm(void) {
    int calm = 0;

    for (int i = 0; i < MISSED_ACK_CHECKS; i++) {
        if (missed_ack_values[i] < MISSED_ACK_CALM) {
            calm++;
        }
    }
    return calm > MISSED_ACK_MAX_CALM_CHECKS;
}

// Returns true if the device leaves a parent that hardly hears it
static bool missed_ack_check(uint8_t missed_ack) {
    uint32_t now = hal_millis();

    for (int i = bad_routers_cnt - 1; i >= 0; i--) {
        if (now - bad_routers[i].since_ms >= MISSED_ACK_PERIOD_MS) {
            forget_bad_router(&bad_routers[i]); // Things may have changed
        }
    }
    if (now - missed_ack_period_ms >= MISSED_ACK_PERIOD_MS) {
        missed_ack_period_ms = now;
        missed_ack_returns   = 0;
    }
    if (!missed_ack_reliable) {
        return false;
    }

    // A single check says little, the values go up and down
    missed_ack_add(missed_ack);
    if (missed_ack_count <
        (find_parent_trying ? MISSED_ACK_TRY_CHECKS : MISSED_ACK_CHECKS)) {
        return false;
    }
    uint8_t average = missed_ack_average();

    if (average < MISSED_ACK_LIMIT) {
        if (find_parent_trying) {
            // Good, but the parent before the user's search may be better
            uint16_t better = best_bad_router(average);
            find_parent_trying = false;
            if (better != NO_SENDER && remember_bad_parent(average, true)) {
                printf("Previous parent was better, moving\r\n");
                parent_check_move(better);
                return true;
            }
        }
        bad_router_t *parent = find_bad_router(sl_zigbee_get_parent_id());
        if (parent != NULL) {
            forget_bad_router(parent);
        }
        return false;
    }
    if (!find_parent_trying && missed_ack_often_calm()) {
        return false;
    }
    if (!remember_bad_parent(average, find_parent_trying)) {
        find_parent_trying = false;
        return false;
    }

    uint16_t target = NO_SENDER;
    if (parent_check_best_rssi >= MISSED_ACK_MIN_RSSI) {
        target = parent_check_best_id;
    } else if (missed_ack_returns < MISSED_ACK_MAX_RETURNS) {
        target = best_bad_router(average);
        if (target != NO_SENDER) {
            missed_ack_returns++;
        }
    }
    if (target == NO_SENDER) {
        find_parent_trying = false;
        return false;
    }
    printf("Parent misses %d %%, moving\r\n", average);
    parent_check_move(target);
    return true;
}

// Diagnostics: show what the decision to stay or to move is based on.
// Returns the share of missed acknowledges.
static uint8_t parent_check_publish(void) {
    uint8_t missed_ack = missed_ack_take();

    if (parent_check_count < UINT16_MAX) {
        parent_check_count++;
    }
    if (parent_check_callback != NULL) {
        hal_parent_check_result_t result = {
            .count       = parent_check_count,
            .parent_rssi = parent_check_parent_rssi,
            .best_rssi   = parent_check_best_rssi,
            .best_router = parent_check_best_id,
            .tx_power    = sl_zigbee_get_radio_power(),
            .missed_ack  = missed_ack,
        };
        parent_check_callback(&result);
    }
    return missed_ack;
}

// The user asked for another parent: try the strongest other router, even if
// the parent is good. missed_ack_check() goes back if it turns out worse.
static void find_parent_move(uint8_t missed_ack) {
    if (missed_ack_reliable) {
        missed_ack_add(missed_ack);
    }
    uint8_t       average = missed_ack_average();
    bad_router_t *parent  = find_bad_router(sl_zigbee_get_parent_id());

    // Keep the known value if the current one is not known yet
    if (average != HAL_NO_MISSED_ACK || parent == NULL) {
        if (!remember_bad_parent(average, true)) {
            bad_routers_cnt = 0; // All places used, start again
            (void)remember_bad_parent(average, true);
        }
    }

    uint16_t target = parent_check_best_rssi >= MISSED_ACK_MIN_RSSI
                      ? parent_check_best_id
                      : best_bad_router(HAL_NO_MISSED_ACK);
    if (target != NO_SENDER) {
        find_parent_trying = true;
        parent_check_move(target);
    } else {
        // No other router is strong enough, let the stack choose
        find_parent_trying = false;
        bad_routers_cnt    = 0;
        hal_zigbee_rejoin();
    }
}

static void parent_check_handler(void *arg) {
    (void)arg;

    // Parent lost in the meantime: the next connect starts a new check
    if (sl_zigbee_af_network_state() != SL_ZIGBEE_JOINED_NETWORK ||
        sl_zigbee_is_performing_rejoin() || parent_check_scanning) {
        return;
    }

    if (parent_check_scans_left > 0) {
        sl_zigbee_af_plugin_scan_dispatch_scan_data_t scan = {
            .scanType    = SL_ZIGBEE_ACTIVE_SCAN,
            .channelMask =                          0, // Current channel
            .duration    = PARENT_CHECK_SCAN_DURATION,
            .handler     = parent_check_scan_handler,
        };
        parent_check_scan_ms  = hal_millis();
        parent_check_scanning =
            sl_zigbee_af_scan_dispatch_schedule_scan(&scan) == SL_STATUS_OK;
        if (!parent_check_scanning) {
            if (find_parent_requested) {
                find_parent_requested = false;
                hal_zigbee_rejoin();
            } else {
                parent_check_schedule_next();
            }
        }
        return;
    }

    if (find_parent_requested) {
        find_parent_requested = false;
        find_parent_move(parent_check_publish());
        return;
    }
    if (!parent_check_found_better()) {
        uint8_t missed_ack = parent_check_publish();

        parent_check_rejoins = 0;
        if (!missed_ack_check(missed_ack)) {
            parent_check_schedule_next();
        }
        return;
    }
    if (parent_check_scans_done < PARENT_CHECK_SCANS) {
        // A single scan can miss a beacon or catch a fade, so confirm it
        parent_check_scans_left = PARENT_CHECK_SCANS - parent_check_scans_done;
        hal_tasks_schedule(&parent_check_task, PARENT_CHECK_SCAN_GAP_MS);
        return;
    }
    (void)parent_check_publish();
    if (parent_check_rejoins >= PARENT_CHECK_MAX_REJOINS) {
        // The stronger router does not take this device
        parent_check_rejoins = 0;
        parent_check_schedule(1, PARENT_CHECK_PAUSE_MS);
        return;
    }
    parent_check_rejoins++;
    printf("Better parent: %d dBm, current: %d dBm\r\n",
           parent_check_best_rssi, parent_check_parent_rssi);
    parent_check_move(parent_check_best_id);
}

static void parent_check_start(void) {
    static bool initialized = false;

    if (!initialized) {
        initialized = true;
        parent_check_task.handler = parent_check_handler;
        hal_tasks_init(&parent_check_task);
    }
    // The rejoin can also end up on the same parent again
    if (parent_check_moving) {
        parent_check_moving = false;
        if (sl_zigbee_get_parent_id() != parent_check_old_parent &&
            parent_switched_callback != NULL) {
            parent_switched_callback();
        }
    }
    move_target           = NO_SENDER;
    missed_ack_count      = 0;
    find_parent_requested = false; // This is a new connection already
    (void)missed_ack_take();       // Only count the new parent
    parent_check_schedule(PARENT_CHECK_SCANS, PARENT_CHECK_DELAY_MS);
}

void hal_zigbee_find_parent(void) {
    bool scan_stuck = parent_check_scanning &&
                      hal_millis() - parent_check_scan_ms > PARENT_CHECK_MAX_SCAN_MS;

    // Battery devices send too little to compare two parents
    if (sl_zigbee_af_network_state() != SL_ZIGBEE_JOINED_NETWORK ||
        sl_zigbee_is_performing_rejoin() || parent_check_on_battery() ||
        scan_stuck) {
        hal_zigbee_rejoin();
        return;
    }
    if (!find_parent_trying) {
        bad_routers_cnt = 0; // Every router gets a new chance
    } // else: called again before the new parent was judged, so try the next one
    missed_ack_returns    = 0;
    parent_check_rejoins  = 0;
    find_parent_requested = true;
    parent_check_schedule(PARENT_CHECK_SCANS, 0);
    hal_tasks_schedule(&parent_check_task, PARENT_CHECK_SCAN_GAP_MS); // Now
}

// Rejoin kick: the SDK gives up rejoining after SL_ZIGBEE_AF_REJOIN_ATTEMPTS_MAX
// attempts 10 s apart (SDK default 4, about 40 s). Restart it after a pause
// that doubles every time, so a long outage of the parent (e.g. the
// coordinator) does not mean a full channel scan every 10 s. Mains devices
// try at least every 2 min, battery devices every 15 min.
#define REJOIN_KICK_MIN_MS            (60UL * 1000) // The SDK is done by then
#define REJOIN_KICK_MAX_MS            (2UL * 60 * 1000)
#define REJOIN_KICK_BATTERY_MAX_MS    (15UL * 60 * 1000)

static hal_task_t rejoin_kick_task;
static bool       rejoin_kick_scheduled = false;
static uint32_t   rejoin_kick_delay_ms  = REJOIN_KICK_MIN_MS;

static void rejoin_kick_handler(void *arg) {
    (void)arg;
    rejoin_kick_scheduled = false;
    if (sl_zigbee_af_network_state() != SL_ZIGBEE_JOINED_NETWORK_NO_PARENT) {
        return;
    }
    if (!sl_zigbee_is_performing_rejoin() &&
        !sl_zigbee_af_move_in_progress_cb()) {
        printf("Still no parent, rejoining again\r\n");
        sl_zigbee_af_start_move_cb();
    }
    uint32_t max_ms = parent_check_on_battery() ? REJOIN_KICK_BATTERY_MAX_MS
                                                : REJOIN_KICK_MAX_MS;
    rejoin_kick_delay_ms = rejoin_kick_delay_ms * 2 > max_ms
                             ? max_ms : rejoin_kick_delay_ms * 2;
    rejoin_kick_ensure();
}

static void rejoin_kick_ensure(void) {
    static bool initialized = false;

    if (!initialized) {
        initialized = true;
        rejoin_kick_task.handler = rejoin_kick_handler;
        rejoin_kick_task.arg     = NULL;
        hal_tasks_init(&rejoin_kick_task);
    }
    if (!rejoin_kick_scheduled) {
        rejoin_kick_scheduled = true;
        hal_tasks_schedule(&rejoin_kick_task, rejoin_kick_delay_ms);
    }
}

void hal_zigbee_retry_rejoin(void) {
    if (sl_zigbee_af_network_state() != SL_ZIGBEE_JOINED_NETWORK_NO_PARENT ||
        sl_zigbee_is_performing_rejoin() ||
        sl_zigbee_af_move_in_progress_cb()) { // Next attempt within 10 s
        return;
    }
    // The kick keeps its schedule and its pause, so pressing a button during a
    // long outage does not make the device scan more often afterwards
    sl_zigbee_af_start_move_cb();
}

static void rejoin_kick_reset(void) {
    if (rejoin_kick_scheduled) {
        rejoin_kick_scheduled = false;
        hal_tasks_unschedule(&rejoin_kick_task);
    }
    rejoin_kick_delay_ms = REJOIN_KICK_MIN_MS;
}

#else
void hal_zigbee_find_parent(void) {
    hal_zigbee_rejoin();
}

void hal_zigbee_retry_rejoin(void) {
    // Routers have no parent
}

#endif

// Network steering normally ends with sl_zigbee_af_network_steering_complete_cb(),
// but not on every error path of the SDK. Without a timeout the flag would block
// every further attempt.
#define STEERING_TIMEOUT_MS      (240UL * 1000)
// Pause after steering found no network or could not start, doubled after
// every failed attempt
#define STEERING_RETRY_MIN_MS    (10UL * 1000)
#define STEERING_RETRY_MAX_MS    (60UL * 1000)

static hal_task_t steering_timeout_task;
static hal_task_t steering_retry_task;
static bool       steering_retry_wait = false;
static uint32_t   steering_retry_ms   = STEERING_RETRY_MIN_MS;

static void steering_timeout_handler(void *arg);
static void steering_retry_handler(void *arg);

static void steering_init(void) {
    static bool initialized = false;

    if (!initialized) {
        initialized = true;
        steering_timeout_task.handler = steering_timeout_handler;
        steering_timeout_task.arg     = NULL;
        hal_tasks_init(&steering_timeout_task);
        steering_retry_task.handler = steering_retry_handler;
        steering_retry_task.arg     = NULL;
        hal_tasks_init(&steering_retry_task);
    }
}

static void steering_retry_handler(void *arg) {
    (void)arg;
    steering_retry_wait = false;
}

static void steering_failed(void) {
    steering_retry_wait = true;
    hal_tasks_schedule(&steering_retry_task, steering_retry_ms);
    steering_retry_ms = steering_retry_ms * 2 > STEERING_RETRY_MAX_MS
                          ? STEERING_RETRY_MAX_MS : steering_retry_ms * 2;
}

static void steering_timeout_handler(void *arg) {
    (void)arg;
    if (!network_steering_in_progress) {
        return;
    }
    printf("Network steering timed out\r\n");
    // Ends with the complete callback, unless the plugin itself thinks that
    // steering is not running anymore
    if (sl_zigbee_af_network_steering_stop() != SL_STATUS_OK &&
        network_steering_in_progress) {
        network_steering_in_progress = false;
        steering_failed();
        notify_network_status_change();
    }
}

// Joined by any path (steering, rejoin, restart with a stored network)
static void steering_network_up(void) {
    steering_init();
    network_steering_in_progress = false;
    hal_tasks_unschedule(&steering_timeout_task);
    hal_tasks_unschedule(&steering_retry_task);
    steering_retry_wait = false;
    steering_retry_ms   = STEERING_RETRY_MIN_MS;
}

void hal_zigbee_start_network_steering() {
    if (network_steering_in_progress || steering_retry_wait) {
        return;
    }

#ifdef END_DEVICE
    // Lost the parent but still commissioned: steering would only broadcast a
    // permit join here and never complete. The rejoin kick handles it.
    if (sl_zigbee_af_network_state() == SL_ZIGBEE_JOINED_NETWORK_NO_PARENT) {
        rejoin_kick_ensure();
        return;
    }
#endif

    if (sl_zigbee_af_network_state() != SL_ZIGBEE_NO_NETWORK) {
        return;
    }

    steering_init();
    sl_status_t st = sl_zigbee_af_network_steering_start();
    // Only wait for the complete callback if steering really started
    network_steering_in_progress = (st == SL_STATUS_OK);
    if (network_steering_in_progress) {
        hal_tasks_schedule(&steering_timeout_task, STEERING_TIMEOUT_MS);
    } else {
        steering_failed();
    }
}

// Network steering complete callback
void sl_zigbee_af_network_steering_complete_cb(sl_status_t status,
                                               uint8_t totalBeacons,
                                               uint8_t joinAttempts,
                                               uint8_t finalState) {
    (void)totalBeacons;
    (void)joinAttempts;
    (void)finalState;
    steering_init();
    network_steering_in_progress = false;
    hal_tasks_unschedule(&steering_timeout_task);
    if (status != SL_STATUS_OK) {
        // E.g. no beacons: do not scan all channels again right away
        steering_failed();
    }

    notify_network_status_change();
}

static uint8_t make_frame_control(const hal_zigbee_cmd *c) {
    uint8_t fc = 0;

    if (c->cluster_specific)
        fc |= ZCL_CLUSTER_SPECIFIC_COMMAND;
    if (c->direction == HAL_ZIGBEE_DIR_SERVER_TO_CLIENT)
        fc |= ZCL_FRAME_CONTROL_SERVER_TO_CLIENT;
    if (c->disable_default_rsp)
        fc |= ZCL_DISABLE_DEFAULT_RESPONSE_MASK;
    if (c->manufacturer_code)
        fc |= ZCL_MANUFACTURER_SPECIFIC_MASK;
    return fc;
}

static void fill_cmd(const hal_zigbee_cmd *c) {
    sl_zigbee_set_manufacturer_code(c->manufacturer_code);
    uint8_t fc = make_frame_control(c);

    if (c->payload_len == 0 || c->payload == NULL) {
        sl_zigbee_af_fill_external_buffer(fc, c->cluster_id, c->command_id, "");
    } else {
        sl_zigbee_af_fill_external_buffer(fc, c->cluster_id, c->command_id, "b",
                                          c->payload, c->payload_len);
    }
}

hal_zigbee_status_t hal_zigbee_send_cmd_to_bindings(const hal_zigbee_cmd *cmd) {
    if (!cmd)
        return HAL_ZIGBEE_ERR_BAD_ARG;

    if (sl_zigbee_af_network_state() != SL_ZIGBEE_JOINED_NETWORK)
        return HAL_ZIGBEE_ERR_NOT_JOINED;

    fill_cmd(cmd);

    sl_zigbee_af_set_command_endpoints(cmd->endpoint, cmd->endpoint);
    sl_status_t st_unicast   = sl_zigbee_af_send_command_unicast_to_bindings();
    sl_status_t st_multicast = sl_zigbee_af_send_command_multicast_to_bindings();

    return (st_unicast == SL_STATUS_OK || st_multicast == SL_STATUS_OK)
           ? HAL_ZIGBEE_OK : HAL_ZIGBEE_ERR_SEND_FAILED;
}

hal_zigbee_status_t
hal_zigbee_send_report_attr(uint8_t endpoint, uint16_t cluster_id,
                            uint16_t attr_id, uint8_t zcl_type_id,
                            const void *value, uint8_t value_len) {
    if (sl_zigbee_af_network_state() != SL_ZIGBEE_JOINED_NETWORK)
        return HAL_ZIGBEE_ERR_NOT_JOINED;

    uint8_t buf[2 + 1 + 8]; /* attrId(2) + type(1) + value */
    if (value_len > 8)
        return HAL_ZIGBEE_ERR_BAD_ARG;

    buf[0] = (uint8_t)(attr_id & 0xFF);
    buf[1] = (uint8_t)(attr_id >> 8);
    buf[2] = zcl_type_id;
    if (value_len)
        memmove(&buf[3], value, value_len);

    sl_status_t st =
        sl_zigbee_af_fill_command_global_server_to_client_report_attributes(
            cluster_id, buf, 3 + value_len);
    if (st != SL_STATUS_OK)
        return HAL_ZIGBEE_ERR_SEND_FAILED;

    sl_zigbee_af_set_command_endpoints(endpoint, endpoint);
    st = sl_zigbee_af_send_command_unicast_to_bindings();
    return (st == SL_STATUS_OK) ? HAL_ZIGBEE_OK : HAL_ZIGBEE_ERR_SEND_FAILED;
}

hal_zigbee_status_t hal_zigbee_send_announce(void) {
    if (sl_zigbee_send_device_announcement() != SL_STATUS_OK) {
        return HAL_ZIGBEE_ERR_SEND_FAILED;
    }
    return HAL_ZIGBEE_OK;
}

static bool hal_zigbee_poll_rate_supported(void) {
    sl_zigbee_node_type_t node_type = SL_ZIGBEE_UNKNOWN_DEVICE;

    if (sl_zigbee_af_get_node_type(&node_type) != SL_STATUS_OK) {
        return false;
    }

    return node_type == SL_ZIGBEE_END_DEVICE ||
           node_type == SL_ZIGBEE_SLEEPY_END_DEVICE ||
           node_type == SL_ZIGBEE_S2S_INITIATOR_DEVICE ||
           node_type == SL_ZIGBEE_S2S_TARGET_DEVICE;
}

void hal_zigbee_set_poll_rate_ms(uint32_t poll_rate_ms) {
    if (!hal_zigbee_poll_rate_supported()) {
        return;
    }
    // Only set the long poll interval, keep short poll managed by
    // SDK itself for Silabs
    sl_zigbee_af_set_long_poll_interval_ms_cb(poll_rate_ms);
}

uint32_t hal_zigbee_get_poll_rate_ms(void) {
    if (!hal_zigbee_poll_rate_supported()) {
        return 0;
    }

    return sl_zigbee_af_get_long_poll_interval_ms_cb();
}

void hal_zigbee_init_ota() {
}
