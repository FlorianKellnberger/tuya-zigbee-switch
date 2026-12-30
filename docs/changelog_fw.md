_Open the **Outline** (table of contents) from the top right._

# Firmware Changelog

<!------------------------------------------------------

Please describe what you are working on, under ## Upcoming

------------------------------------------------------->

## Upcoming

### Features

- Configurable hold-to-reset time (`hold_reset_time`, Basic cluster attribute 0xff03, seconds).
  Holding any button for that long triggers a factory reset. 0 (default) disables it.
  Switches in toggle mode are ignored, so a rocker resting in one position never resets the device.
  Together with `multi_press_reset_count = 0` this gives a reset that kids cannot trigger by clicking around.
- Force rejoin (`rejoin`, Basic cluster attribute 0xff04, write any non-zero value). The device rejoins the
  network without leaving it and attaches to the parent with the best signal, e.g. after a new router was added.
  Network, bindings and settings are kept. Shown as a button in the Z2M converter.
  Silabs end devices on mains power use the parent check (see below) instead: they forget which routers were bad and try the strongest other router with at least -75 dBm, even if its signal is weaker than that of the parent.
  After ~15 min they compare `missed_ack` and go back if the previous parent was at least 5 points better. Another press before that tries the next router. If no other router is strong enough, they do the plain rejoin.
- Silabs end devices: parent check. The SDK picks the parent from a single beacon request, so one lost answer could leave the device on a much weaker router, and it never looked again.
  Now the device measures its parent and all other routers in range 4 times ~10 s after each (re)connect, then once every 5 min (battery devices: every hour), and moves if another router is at least 10 dB stronger.
  A better router found by the regular check is confirmed with 3 more measurements first. If 3 moves in a row do not reach it, the device keeps its parent for 6 h.
- Silabs end devices: leave a parent that hardly hears the device, even if its signal is the strongest. If the average `missed_ack` of the last 12 checks (~1 h) is 15 % or more, and at most 2 of them were below 10 %, the device tries the best other router with at least -75 dBm.
  Every router gets one try, also one that was added later. A router that turned out bad is left out for 3 h, and for 24 h if it is bad again after that. Heavy traffic, e.g. updates of other devices, makes good routers look bad for a while. If all of them are bad, the device goes back to the best one, at most twice in 24 h.
- Silabs: transmit with 11 dBm like the stock Tuya firmware instead of 3 dBm (SDK default). Routers now hear the device about 8 dB better. Devices that are already joined use it after the update, without pairing again.
- Silabs EFR32MG21: tune the 38.4 MHz crystal (CTUNE) to 160 like the stock Tuya firmware instead of 140 (SDK default), so the radio is closer to its nominal frequency. Modules with a factory calibration keep their own value.
- End devices: a button press while the device is out of reach of its network makes it try to rejoin at once instead of waiting for the next regular attempt
- Diagnostics, read only on the Basic cluster (0xff05-0xff17), to tell a power problem from a radio problem. Only sent when read, never reported:
  - `reset_reason` (Silabs only), `reboot_count`, `reboot_count_relay_on`
  - `hang_address`, `hang_caller` (Silabs only): after a watchdog restart, the program address where the firmware hung and where that code was called from
  - `parent_loss_count`, `parent_loss_count_relay_on`, `uptime`, `relay_on_time` (since the last start)
  - `parent_switch_count` (Silabs end devices only, since the last start): moves to another router by the parent check or the `rejoin` button
  - `parent_check_count`, `parent_rssi`, `best_router_rssi`, `best_router`, `tx_power` (Silabs end devices only): what the last parent check measured, so it shows why a device stays or moves
  - `missed_ack` (Silabs end devices only): share of transmissions in % that the parent did not acknowledge since the previous parent check, i.e. how well the parent hears the device
  - `supply_voltage`, `supply_min_relay_off`, `supply_min_relay_on` (Silabs only, not on battery devices)
- Silabs: hardware watchdog (~8 s). A hung device now restarts on its own instead of staying dead until power cycled.
  It runs from the 32768 Hz LFRCO on every part, and the SDK's own feed calls (stack, OTA) count too, not only the main loop.
- Battery devices: the "not connected" LED blinks 30 times instead of forever, so a missing coordinator does not keep the device awake.
- Battery devices wake up less: the battery is measured once per hour instead of every 5 min, Telink asks for updates every 12 h instead of every 15 min, and plain confirmations from the coordinator no longer start 10 s of fast polling (upstream #613)
- Latching relays: the relay state is written to flash after the relay pulse, not during it, and only if it changed. The pulse is no longer stretched, and the flash and the coil no longer draw current at the same time (upstream #618)

### Bugs

- **Fixed**
  - Silabs end devices did not rejoin by themselves after the coordinator/parent was offline for more than ~40 s (only a button press brought them back). The rejoin attempt limit was 4, and the following network steering got stuck in the "no parent" state.
    Now the SDK tries 4 times as usual, then the rejoin restarts with a pause that doubles every time, up to 2 min on mains and 15 min on battery devices (instead of every 10 s forever, which drained coin cells)
  - Silabs: network steering started again right away after it found no network (e.g. no permit join), now it waits 10 s, doubled up to 60 s. A steering that never reports back is stopped after 4 min instead of blocking all further attempts
  - Too long device configs wrote past the internal arrays. Entries without room are now skipped and endpoints that do not fit are left out; endpoint 1 always keeps Basic and OTA, so the config can be fixed over Zigbee
  - Latching relay on, but state and LED off after a restart (e.g. an update), if no relay setting was ever changed: the startup mode was not applied. Now the relay is really switched off, or set `power_on_behavior` to `previous` to keep it on
  - Silabs end devices gave up on their parent after only 3 unanswered polls (~0.3 s) and rejoined. Now 8 polls, 250 ms apart (~2 s), like the Tuya stock firmware
  - Silabs timing (button long press, poll control, ...) broke after ~36 h uptime, when the 32-bit sleeptimer tick wrapped
  - Telink: the time jumped back to 0 every ~268 s. A button press at that moment could be detected as a long press or trigger the hold-to-reset, and `uptime` was far too high
  - Very short button presses were ignored: a press now counts after 30 ms instead of 50 ms (`D<N>` in the device config still overrides it)
  - Telink mains end devices: read the buttons after every wake-up, a press during sleep could be missed if the chip lost the interrupt
  - A missed button release turned a short press into a long press and swallowed the next press. The pin is now read again while the button is held (upstream #549)
  - Telink: the button interrupt changed the timer list while the main loop could be using it, and a press right before falling asleep could be missed (upstream #617)
  - Telink: a device that lost its parent started network steering and thereby opened the whole network for joining for 180 s. Now only a device without a network does that (from upstream #555)
  - Silabs: a device config with more clusters/attributes than the endpoint buffers hold overwrote memory, it is now refused

## 1.1.3

### Features

- **Cover cluster** (window covering) for controlling the motor of curtains, blinds, and shutters.
  Supports open, close, stop, and position control commands with configurable opening/closing
  travel times and deadzone configuration for precise calibration.
- **Cover switch cluster** for handling user input from window covering switches.
  Supports toggle/momentary switches, stop-on-repeat, stop button, local control, and remote device binding.
- Relays now respond to *MoveToLevelWithOnOff*
  - Level = 0 -> Turn off relay
  - Level > 0 -> Turn on  relay
- Configurable multi-press factory reset count (set 1-255 or 0 to disable)
- **Indicator LED press confirmation**:  LEDs briefly flash on button press/release as visual feedback.
- **Push-button without relay** support for battery-powered scene switches
  - Switches auto-detect absence of relays and default to detached mode
  - New device: Moes 4-gang scene switch (`REMOTE_MOES_SWITCH_TS0044`)
- **Battery measurement & reporting** (Zigbee `genPowerCfg` cluster) for Telink devices
- **Deep retention sleep** for Telink end devices
- **Configurable pulse duration** for latching relays

### Changes

- Add `D<N>` config option to customize button debounce delay in milliseconds
- **Bi-stable (latching) relays** have been reworked
  - They now use proper pulses instead of continuously driving the coil
  - Pressing multiple buttons will toggle the relays with small delays in-between (safe)
  - Add `SLP;` to the config string for simultaneous toggles (risky, might damage the device)
- **Power management for battery end devices**
  - Reduced TX power (~3 dBm instead of ~10 dBm) to save battery
  - Poll rate controller: fast polling + slow polling support
  - PowerCfg cluster for battery level monitoring
  - PollCtrl cluster to allow settings poll rate via ZCL
  - Add `BT<pin>` config option to enable battery mode

### Bugs

- **Fixed**
  - Latching relays not working with off_pin A0
  - Silabs version updates not working
  - Telink End_device unreachable from Z2M after a while ([#217](https://github.com/romasku/tuya-zigbee-switch/issues/217))
  - AC noise affecting Telink GPIO
  - Changing device type breaks Silabs NVM data
  - Reset needed 11 presses instead of 10
  - ZHA quirk silently failed to apply on relay-less devices with LED indicators (scene remotes), leaving firmware attributes unreachable from the UI
  - Silabs device dead after flashing when its SPI flash chip's JEDEC id was not in the bootloader's table (e.g. a ZBMINIL2 hardware variant with a different flash). The spiflash bootloader now falls back to a generic profile for any standard JEDEC SPI-NOR flash instead of failing storage init, so unknown-but-standard chips no longer need a per-chip bootloader build ([#422](https://github.com/romasku/tuya-zigbee-switch/issues/422))
  - Silabs: bindings to Zigbee groups ignored when emitting commands
- **New**
  - SONOFF ZBMINIL2 version updates broken?

## v1.1.2

_Bug-fix update_

### Bugs

- **Fixed**
  - Setting 'long press duration' to 0ms crashes device
  - Can't change device imageType in config string
  - Option 'Relay indicator - manual on' is not kept after reboot
  - Relay indicators sometimes go out-of-sync ([#38](https://github.com/romasku/tuya-zigbee-switch/issues/38))

## v1.1.1

_Critical bug-fix update for previous version_

### Changes

- Added a **hardware watchdog** on Telink devices that automatically reboots the device when it's stuck

### Bugs

- **Fixed:** Floating pin (or other device conditions) freezes the device

## v1.1.0

_Contains **substantial restructuring** of the firmware architecture, but doesn't bring new features_

### Changes

- Updated **Telink SDK** to v3.7.2.0 for **stability**
- Added support for **Silabs chips** by introducing **HAL middleware**
- Replaced GPIO polling with GPIO interrupts for **power efficiency**
- Improve **versioning** to include commit hash
- Many more technical improvements

### Bugs

- **Fixed**
  - Old SDK freezes device in some network conditions
- **New**
  - Floating pin (or other device conditions) **freezes device**
  - Setting 'long press duration' to 0ms **crashes device**
  - Can't change device imageType in config string
  - Option 'Relay indicator - manual on' is not kept after reboot
  - Relay indicators sometimes go out-of-sync ([#38](https://github.com/romasku/tuya-zigbee-switch/issues/38))
  - Telink End_device unreachable from Z2M after a while ([#217](https://github.com/romasku/tuya-zigbee-switch/issues/217))
  - Switch randomly toggles on TLSR8253 512KB devices ([#289](https://github.com/romasku/tuya-zigbee-switch/issues/289))
    (HOBEIAN and Zbeacon)
  - _Power-on behavior_ doesn't fully work on some devices
  - _momentary_nc_ not working after power loss.  
    (Apply the setting again)

## v1.0.21

### Changes

- Keep device configuration (user settings) when it is removed from the network

### New features

- Add support for Zigbee commands:
  - **off_with_effect** (0x40)
  - **on_with_recall_global_scene** (0x41)
- Add support for **normally-closed momentary buttons**
- Add **action states for toggle buttons**: position_on and position_off

## v1.0.20

### Changes

- (technical) Updated memory map: moved NV items from ZCL to APP.  
  **Due to this change, device configuration (user settings) may reset after OTA update.**

### Bugs

- **Fixed**
  - Canging config string crashed 3-4 gang devices
  - Detached mode didn't work for Toggle switches

## v1.0.19

### New features

- Add support for the **levelCtrl** cluster
  - This enables brightness control of compatible Zigbee bulbs via Zigbee binding.
  - The feature works only for momentary switches using long press: once a long press is detected, brightness will begin to slowly change. Each subsequent long press reverses the direction (increase/decrease).
  - Requires manual update of converters and reconfiguration.

### Changes

- Increase the number of **presses required to reset the device to 10.**
- Update manufacturer names to match the stock firmware.  
  (requires interview; but it's not mandatory, as backwards compatibility is kept)

### Bugs

- New bug: detached mode doesn't work for Toggle switches

## v1.0.18

- Partly fix an issue where setting the config string could brick the device.
- Technical: introduce a method to update data stored in NVRAM in new releases.

## v1.0.17

- Fix once again power on behavior = OFF not working if toggle in pressed state during boot.

## v1.0.16

- Add new toggle modes: TOGGLE_SMART_SYNC/TOGGLE_SMART_OPPOSITE (requires re-download of `switch_custom.js`).

## v1.0.15

- Add support for Zigbee groups. Read [doc](/docs/usage/endpoints.md) for details about endpoints.

## v1.0.14

- Improve code logic for Indicator LED on for switches.

## v1.0.13

- Fix power on behavior = OFF not working if toggle in pressed state during boot.
- Add way to control network state led state (requires re-download of `switch_custom.js`).

## v1.0.12

- Fix led indicator state in manual mode not preserved after reboot.
- Add forced device announcement after boot to make sure device is seen as "available" as soon as it boots.
- Restored device pictures in z2m (requires re-download of `switch_custom.js`).
- Cleaned-up z2m converter (fix typos, inconsistent names, etc.). **Warning!** This may break your automations as it changes .
  property names (requires re-download of `switch_custom.js`).

## v1.0.11

- Improve join behaviour by decreasing timeout between tries to join.
- Fix leave network: now device will send LeaveNetwork command properly.
- Display firmware version in a human-readable form.

## v1.0.10

- Add support for bi-stable relays controlled by 2 pins.
- Fix Led indicator mode not preserved after reboot.

## v1.0.9

- Fix reporting of indicator led status.

## v1.0.8

- Add support for indicator leds.
- Add way to force momentary mode as default via config.

## v1.0.7

- Add SUSPEND-based sleep to EndDevice firmware to decrease power usage ~10x.

## v1.0.6

- Add way to change device pinout on the fly, to allow easier porting of firmware .

## v1.0.5

- Keep status LED on when device is connected.
- Add separate firmwares for End Device/Router.
- Improve device boot time significantly by removing unnecessary logs .

## v1.0.4

- Fix bug that caused report to be sent every second.

## v1.0.3

- Add support of startup behaviour: ON, OFF, TOGGLE, PREVIOUS.
- Add support of button actions: 'released', 'press', 'long_press'. This is only useful for momentary (doorbell-like) switches.

## v1.0.2

- Add way to reset the device by pressing any switch button 5 times in a row .
- Fix support for ON_OFF, OFF_ON actions.
