#ifndef _DIAGNOSTICS_H_
#define _DIAGNOSTICS_H_

#include <stdint.h>

/**
 * Values that tell a power problem from a radio problem. All of them are read
 * only and never reported, so they cost no radio traffic.
 * "Relay on" always means: at least one relay of the device is on.
 */
typedef struct {
    uint8_t  reset_reason;               // hal_reset_reason_t
    uint32_t hang_address;               // hal_hang_info_t, 0 = no hang
    uint32_t hang_caller;                // hal_hang_info_t, 0 = no hang
    uint16_t reboot_count;               // Kept over restarts
    uint16_t reboot_count_relay_on;      // Kept over restarts
    uint16_t parent_loss_count;          // Since the last start
    uint16_t parent_loss_count_relay_on; // Since the last start
    uint16_t parent_switch_count;        // Since the last start, see hal/zigbee.h
    uint16_t parent_check_count;         // Since the last start, see hal/zigbee.h
    int8_t   parent_rssi;                // Last parent check in dBm, -128 = no answer
    int8_t   best_router_rssi;           // Best other router in dBm, -128 = none
    uint16_t best_router;                // Its short address, 0xffff = none
    int8_t   tx_power;                   // At the last parent check in dBm, -128 = none yet
    uint8_t  missed_ack;                 // % before the last parent check, 255 = none yet
    uint32_t uptime_min;                 // Minutes since the last start
    uint32_t relay_on_min;               // Minutes with a relay on since then
    uint16_t supply_mv;                  // Last measurement, 0 = not measured
    uint16_t supply_min_relay_off_mv;    // Since the last start, 0 = not measured
    uint16_t supply_min_relay_on_mv;     // Since the last start, 0 = not measured
} diagnostics_t;

extern diagnostics_t diagnostics;

/** Must run before the relays get their startup state */
void diagnostics_init(void);

/** Call after a relay was switched */
void diagnostics_on_relay_change(void);

/** Measure the supply voltage. Does nothing if the platform can't do it. */
void diagnostics_sample_supply(void);

#endif
