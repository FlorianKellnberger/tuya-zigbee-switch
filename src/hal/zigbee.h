#ifndef _HAL_ZIGBEE_H_
#define _HAL_ZIGBEE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Zigbee attribute access permissions */
typedef enum {
    ATTR_READONLY,
    ATTR_WRITABLE,
} hal_attr_flags_t;

/** Command handler result (processed or delegate to default handler) */
typedef enum {
    HAL_ZIGBEE_CMD_PROCESSED,
    HAL_ZIGBEE_CMD_SKIPPED,
    HAL_ZIGBEE_INVALID_VALUE,
    HAL_ZIGBEE_MALFORMED_COMMAND,
    HAL_ZIGBEE_ACTION_DENIED,
} hal_zigbee_cmd_result_t;

/** Zigbee network connection state */
typedef enum {
    HAL_ZIGBEE_NETWORK_NOT_JOINED = 0,
    HAL_ZIGBEE_NETWORK_JOINED     = 1,
    HAL_ZIGBEE_NETWORK_JOINING    = 2,
} hal_zigbee_network_status_t;

/** Zigbee cluster attribute definition (readable/writable device properties) */
typedef struct {
    uint16_t         attribute_id;
    uint8_t          data_type_id;
    hal_attr_flags_t flag;
    uint8_t          size;
    uint8_t *        value;
} hal_zigbee_attribute;

/** Function called when cluster receives a command */
typedef hal_zigbee_cmd_result_t (*hal_zigbee_cmd_callback_t)(
    uint8_t endpoint, uint16_t cluster_id, uint8_t command_id,
    void *cmd_payload, uint16_t cmd_payload_len);

/** Zigbee cluster (group of related attributes and commands) */
typedef struct {
    uint16_t                  cluster_id;
    uint8_t                   is_server;
    uint8_t                   attribute_count;
    hal_zigbee_attribute *    attributes;
    hal_zigbee_cmd_callback_t cmd_callback;
} hal_zigbee_cluster;

/** Zigbee endpoint (logical device with multiple clusters) */
typedef struct {
    uint8_t             endpoint;
    uint16_t            profile_id;
    uint16_t            device_id;
    uint8_t             device_version;

    uint8_t             cluster_count;
    hal_zigbee_cluster *clusters;
} hal_zigbee_endpoint;

/**
 * Initialize Zigbee stack with device endpoints and clusters
 * @param endpoints Array of endpoint definitions
 * @param endpoints_cnt Number of endpoints
 */
void hal_zigbee_init(hal_zigbee_endpoint *endpoints, uint8_t endpoints_cnt);

// Network membership control

/**
 * Get current Zigbee network connection status
 * @return Network status (joined/joining/not joined)
 */
hal_zigbee_network_status_t hal_zigbee_get_network_status(void);

/** Function called when network status changes */
typedef void (*hal_network_status_change_callback_t)(
    hal_zigbee_network_status_t new_status);

/**
 * Register callback for network status changes
 * @param callback Function to call on status change
 */
void hal_register_on_network_status_change_callback(
    hal_network_status_change_callback_t callback);

/** Function called when an end device lost the connection to its parent */
typedef void (*hal_parent_lost_callback_t)(void);

/**
 * Register callback for parent loss. Called once per loss, not for a rejoin
 * requested with hal_zigbee_rejoin(). Never called on routers.
 */
void hal_zigbee_register_on_parent_lost_callback(
    hal_parent_lost_callback_t callback);

/** Function called when an end device moved to a better parent on its own */
typedef void (*hal_parent_switched_callback_t)(void);

/**
 * Register callback for moves to a better parent. Not called for a parent
 * loss or for a rejoin requested with hal_zigbee_rejoin().
 * Only called on Silabs end devices.
 */
void hal_zigbee_register_on_parent_switched_callback(
    hal_parent_switched_callback_t callback);

/** Result of the last parent check, as heard by this device */
typedef struct {
    uint16_t count;       // Finished checks since the last start
    int8_t   parent_rssi; // dBm, HAL_NO_RSSI = parent did not answer
    int8_t   best_rssi;   // Best other router in dBm, HAL_NO_RSSI = none heard
    uint16_t best_router; // Its short address, 0xffff = none heard
    int8_t   tx_power;    // Transmit power of this device in dBm
    uint8_t  missed_ack;  // % of transmissions the parent did not acknowledge
} hal_parent_check_result_t;

#define HAL_NO_RSSI          INT8_MIN
#define HAL_NO_MISSED_ACK    UINT8_MAX // Nothing sent since the previous check

/** Function called when a parent check is done */
typedef void (*hal_parent_check_callback_t)(
    const hal_parent_check_result_t *result);

/**
 * Register callback for finished parent checks, whether the device moves
 * afterwards or not. Only called on Silabs end devices.
 */
void hal_zigbee_register_on_parent_check_callback(
    hal_parent_check_callback_t callback);

/** Function called from time to time right after radio activity */
typedef void (*hal_poll_callback_t)(void);

/**
 * Register callback that runs right after a data poll, at most every ~2 s.
 * Only called on Silabs end devices.
 */
void hal_zigbee_register_on_poll_callback(hal_poll_callback_t callback);

/**
 * Whether the device holds the data of a network it has joined
 * @return true while it is joined and while it is rejoining or out of reach of its parent;
 *         false for a factory new device and after it left the network
 */
bool hal_zigbee_has_network_data(void);

/** Leave current Zigbee network */
void hal_zigbee_leave_network(void);

/**
 * Rejoin the current network without leaving it: scan for the best parent
 * and attach to it. Network key, bindings and settings are kept.
 * Does nothing if the device is not joined.
 */
void hal_zigbee_rejoin(void);

/**
 * Try to rejoin right now if the device lost its parent and is waiting for its
 * next attempt. Does nothing while it is connected or an attempt is running.
 * The regular attempts go on as before.
 */
void hal_zigbee_retry_rejoin(void);

/**
 * Search for a better parent on request of the user. Silabs end devices on mains
 * power try the strongest other router and go back if it turns out worse. All
 * others only do hal_zigbee_rejoin(). Does nothing if the device is not joined.
 */
void hal_zigbee_find_parent(void);

/** Start searching for and joining Zigbee networks (pairing mode) */
void hal_zigbee_start_network_steering(void);

/** Set Zigbee OTA image type */
void hal_zigbee_set_image_type(uint16_t image_type);

// Attributes

/**
 * Notify SDK that attribute value changed (for example, trigger reporting)
 * @param endpoint Endpoint number
 * @param cluster_id Cluster ID
 * @param attribute_id Attribute ID that changed
 */
void hal_zigbee_notify_attribute_changed(uint8_t endpoint, uint16_t cluster_id,
                                         uint16_t attribute_id);

/** Function called when attribute is written via Zigbee */
typedef void (*hal_attribute_change_callback_t)(uint8_t endpoint,
                                                uint16_t cluster_id,
                                                uint16_t attribute_id);

/**
 * Register callback for attribute changes from network
 * @param callback Function to call when attributes are written
 */
void hal_zigbee_register_on_attribute_change_callback(
    hal_attribute_change_callback_t callback);

/** Zigbee command direction (client sends commands, server responds) */
typedef enum {
    HAL_ZIGBEE_DIR_CLIENT_TO_SERVER = 0,
    HAL_ZIGBEE_DIR_SERVER_TO_CLIENT = 1,
} hal_zigbee_direction_t;

typedef struct {
    uint8_t                endpoint;            // source endpoint
    uint16_t               profile_id;          // e.g., 0x0104 (HA)
    uint16_t               cluster_id;          // e.g., 0x0006 (On/Off)
    uint8_t                command_id;          // ZCL command id
    uint8_t                cluster_specific;    // 1 = cluster-specific, 0 = global
    hal_zigbee_direction_t direction;
    uint8_t                disable_default_rsp; // 1 = set “disable default response”
    uint16_t               manufacturer_code;   // 0 if not manufacturer-specific
    const uint8_t *        payload;             // raw payload (little-endian encoded)
    uint8_t                payload_len;
} hal_zigbee_cmd;

/** Zigbee operation result codes (success or failure reasons) */
typedef enum {
    HAL_ZIGBEE_OK = 0,
    HAL_ZIGBEE_ERR_NOT_JOINED,
    HAL_ZIGBEE_ERR_BAD_ARG,
    HAL_ZIGBEE_ERR_SEND_FAILED,
} hal_zigbee_status_t;

/**
 * Send command to bound devices (switches controlling lights)
 * @param cmd Command structure to send
 * @return HAL_ZIGBEE_OK on success, error code otherwise
 */
hal_zigbee_status_t hal_zigbee_send_cmd_to_bindings(const hal_zigbee_cmd *cmd);

/**
 * Send attribute report to bound devices (notify of state changes)
 * @param endpoint Source endpoint
 * @param cluster_id Cluster containing the attribute
 * @param attr_id Attribute ID to report
 * @param zcl_type_id ZCL data type of the value
 * @param value Pointer to attribute value
 * @param value_len Size of value in bytes
 * @return HAL_ZIGBEE_OK on success, error code otherwise
 */
hal_zigbee_status_t
hal_zigbee_send_report_attr(uint8_t endpoint, uint16_t cluster_id,
                            uint16_t attr_id, uint8_t zcl_type_id,
                            const void *value, uint8_t value_len);

/** Send Zigbee "announce" command to notify other devices of our presence
 * @return HAL_ZIGBEE_OK on success, error code otherwise
 */
hal_zigbee_status_t hal_zigbee_send_announce(void);


/** Function called when any ZCL command is received, both generic and cluster-specific */
typedef void (*hal_zcl_activity_callback_t)();

/**
 * Register callback for ZCL activity from network
 * @param callback Function to call when ZCL commands are received
 *
 * Idea is to use this for battery device to control polling rate after incoming messages.
 */
void hal_zigbee_register_on_zcl_activity_callback(
    hal_zcl_activity_callback_t callback);


/** Set end device poll rate in milliseconds
 *
 * No-op for routers.
 */
void hal_zigbee_set_poll_rate_ms(uint32_t poll_rate_ms);

/** Get current end device poll rate in milliseconds
 *
 * Returns 0 for routers.
 */
uint32_t hal_zigbee_get_poll_rate_ms(void);

/** Find cluster definition by endpoint and cluster ID */
static inline hal_zigbee_cluster *
hal_zigbee_find_cluster(hal_zigbee_endpoint *endpoints, uint8_t endpoints_count,
                        uint8_t endpoint, uint16_t cluster_id) {
    if (!endpoints) {
        return NULL;
    }

    for (int i = 0; i < endpoints_count; i++) {
        if (endpoints[i].endpoint == endpoint) {
            for (int j = 0; j < endpoints[i].cluster_count; j++) {
                if (endpoints[i].clusters[j].cluster_id == cluster_id) {
                    return &endpoints[i].clusters[j];
                }
            }
        }
    }
    return NULL;
}

/** Find attribute definition within a specific cluster */
static inline hal_zigbee_attribute *
hal_zigbee_find_attribute(hal_zigbee_endpoint *endpoints,
                          uint8_t endpoints_count, uint8_t endpoint,
                          uint16_t cluster_id, uint16_t attribute_id) {
    hal_zigbee_cluster *cluster =
        hal_zigbee_find_cluster(endpoints, endpoints_count, endpoint, cluster_id);

    if (!cluster) {
        return NULL;
    }

    for (int i = 0; i < cluster->attribute_count; i++) {
        if (cluster->attributes[i].attribute_id == attribute_id) {
            return &cluster->attributes[i];
        }
    }
    return NULL;
}

#endif
