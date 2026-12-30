# About this fork

Fork of [romasku/tuya-zigbee-switch](https://github.com/romasku/tuya-zigbee-switch). It stays close to upstream and only
adds a few fixes and build helpers. The general documentation is in [readme.md](./readme.md) and [docs/](./docs/), this
page only covers what is different here and the commands needed day to day.

**Work on the branch `upstream-plus-fixes`.** The OTA index of this fork points to it. `main` is not used for the devices.

## What is different

- Silabs: rejoins by itself after the parent or Coordinator was away (after the first ~40 s at least every 2 min,
  battery devices every 15 min, all end devices also right after a button press), timers survive more than 36 hours of uptime, hardware watchdog
- `hold_reset_time`: hold a button for this many seconds for a factory reset (0 = off)
- Silabs: checks regularly whether another router would be better and moves there by itself, see
  [Parent check](#parent-check)
- `find_parent`: button (`find_new_parent`) in Zigbee2MQTT that makes a device look for another router right away
- Diagnostic values in Zigbee2MQTT: restarts, lost connections, signal, supply voltage, see [Diagnostics](#diagnostics)
- Silabs: transmit power 11 dBm and crystal tuning like the original Tuya firmware
- Telink: the time no longer jumps back to 0 every 268 seconds, which could trigger a false long press or reset
- Button presses count from 30 ms on (before: 50 ms)
- 20 ms relay pulse (`LP20`) on the switches below
- OTA version goes up with every commit, `make_scripts/make_single.sh` builds one device
- `bin/dongle-e-router/`: firmware file of a separate router project, served through the same OTA index

Details are in [changelog_fw.md](./docs/changelog_fw.md) under "Upcoming".

## Devices used here

| Board name | Device | Chip | First flash |
| --- | --- | --- | --- |
| `SWITCH_ZEMISMART_2_TS0011` | Zemismart 1-gang (`_TZ3000_ilauzyjm`) | Silabs | by wire |
| `SWITCH_ZEMISMART_2_TS0012` | Zemismart 2-gang (`_TZ3000_rbl8c85w`) | Silabs | by wire |
| `SWITCH_YC34_TS0011` | YC-34 1-gang (`_TZ3000_9bzxjmjp`) | Telink | OTA or by wire |
| `SWITCH_YC34_TS0012` | YC-34 2-gang (`_TZ3000_axmpdjjk`) | Telink | OTA or by wire |
| `REMOTE_MOES_SWITCH_A_TS0041` | Moes 1-gang scene switch, battery (`_TZ3000_axpdxqgu`) | Silabs | by wire |

The four wall switches have no neutral. All five run as End Devices.

## Most important commands

Run everything in the project folder, on Debian or Ubuntu.

| Task | Command |
| --- | --- |
| Install the tools (once) | `make_scripts/make_install.sh` |
| Activate the Python environment (every new terminal) | `source .venv/bin/activate` |
| Build one device | `make_scripts/make_single.sh SWITCH_ZEMISMART_2_TS0012` |
| Build all devices | `make_scripts/make_all.sh` (empties the OTA index first, see below) |
| Build with debug output on the UART | `make_scripts/make_debug_single.sh SWITCH_ZEMISMART_2_TS0012`, asks for a free TX pin and tells where to connect it. Do not commit the debug files in `bin/` |
| Run the tests (no hardware needed) | `make tests` |
| Simulate a device interactively | `make stub/run` |
| Show all make commands | `make help` |

## Release a new version over the air

1. Commit the code changes **before** building. The version number and the file name come from the commit.
2. Build every device that should get the update:

   ```bash
   for board in SWITCH_ZEMISMART_2_TS0011 SWITCH_ZEMISMART_2_TS0012 SWITCH_YC34_TS0011 SWITCH_YC34_TS0012 \
                REMOTE_MOES_SWITCH_A_TS0041; do
     make_scripts/make_single.sh $board || break
   done
   ```

3. Commit and push the generated files:

   ```bash
   git add -A bin zigbee2mqtt zha homed docs/supported_devices.md
   git commit -m "Build" && git push
   ```

4. In Zigbee2MQTT: OTA page → check for updates → update. Battery buttons sleep, so press the button to wake it up.
5. If the converter changed, install it again, see below.

The version consists of `VERSION` plus the number of commits since `VERSION` was last changed. The counter stops at 255,
so raise `VERSION` before that. It needs the full Git history, not a shallow clone.

`make_all.sh` starts the OTA index from scratch. The Dongle-E router entry is then missing and has to be published again
from its own project (`make publish`).

### OTA index for Zigbee2MQTT

```yaml
ota:
  zigbee_ota_override_index_location: https://github.com/FlorianKellnberger/tuya-zigbee-switch/raw/refs/heads/upstream-plus-fixes/zigbee2mqtt/ota/index_end_device.json
```

`index_end_device-FORCE.json` offers the same firmware again even if the version is not higher. Use it only temporarily.

## Install the Zigbee2MQTT converter

[`zigbee2mqtt/converters/switch_custom.js`](./zigbee2mqtt/converters/switch_custom.js) is the original, the file in
`external_converters/` of Zigbee2MQTT only a copy. On the Zigbee2MQTT machine (adjust the path to your data folder):

```bash
curl -fsSL -o /tmp/switch_custom.js https://raw.githubusercontent.com/FlorianKellnberger/tuya-zigbee-switch/upstream-plus-fixes/zigbee2mqtt/converters/switch_custom.js \
&& cp /tmp/switch_custom.js /opt/zigbee2mqtt/data/external_converters/ \
&& systemctl restart zigbee2mqtt
```

If a new setting does not show up, run "Interview" and "Reconfigure" on the device.

## Flash by wire

Disconnect the switch from mains first. Wiring: [silabs.md](./docs/flashing/silabs.md), [telink.md](./docs/flashing/telink.md).

Silabs, with a J-Link:

```bash
CMD=silabs_tools/commander/commander-cli
MCU=EFR32MG21A020F768IM32
BOARD=SWITCH_ZEMISMART_2_TS0012

$CMD device info --device $MCU                                                       # is the connection OK?
$CMD readmem --device $MCU --region @mainflash --outfile stock_dump.bin              # back up the original firmware
$CMD device masserase --device $MCU                                                  # deletes everything
$CMD flash --device $MCU bin/efr32mg21_bootloader_generic.s37
$CMD flash --device $MCU bin/end_device/${BOARD}_END_DEVICE/tlc_switch-*.s37
```

If the chip does not answer, it is asleep: keep pressing a button on the switch while the command runs.

Telink, with a USB serial adapter:

```bash
BOARD=SWITCH_YC34_TS0012
make telink/flasher TLSRPGM_TTY=/dev/ttyUSB0 \
  ARGS="-t25 -a 20 --mrst we 0 $(realpath bin/end_device/${BOARD}_END_DEVICE/tlc_switch-*.bin)"
```

## Diagnostics

| Symptom | What to check |
| --- | --- |
| Which firmware is running? | Zigbee2MQTT → device → firmware ID, for example `1.1.6-69c1a15b` (version and commit) |
| No update is offered | Is the new index pushed? Is the installed version already the same? Does the index have the image type of the device? |
| Pinout, relay pulse | `device_config` in Zigbee2MQTT. `LP20` = 20 ms relay pulse |
| Switch hangs on a weak router | `parent_rssi` and `missed_ack`, then press `find_new_parent`, see [Parent check](#parent-check) |
| Switch drops out after switching | `reset_reason` and `supply_min_relay_on`. Without neutral, the supply can collapse for a moment. Check the load, then the relay pulse |
| Lamp goes off after an update or restart | Set `power_on_behavior` to `previous` |
| Factory reset | Hold a button for `hold_reset_time` seconds, or press it `multi_press_reset_count` times in a row (0 = off) |
| Firmware messages | Debug build and serial adapter, see [debugging.md](./docs/contribute/debugging.md) |

### Diagnostic values

They are only sent when read: press the refresh symbol next to the value in Zigbee2MQTT. Battery buttons only answer while
they are awake.

| Value | Meaning |
| --- | --- |
| `reset_reason` | Why the device last started. `brownout` or `power_on`: power supply. `watchdog` or `crash`: firmware. `software`: update or changed configuration. Silabs only |
| `reboot_count`, `reboot_count_relay_on` | Number of starts, and how many of them with a relay on |
| `parent_loss_count`, `parent_loss_count_relay_on` | Lost connections to the router since the last start, and how many of them with a relay on |
| `uptime`, `relay_on_time` | Minutes since the last start, and how many of them with a relay on |
| `supply_voltage`, `supply_min_relay_off`, `supply_min_relay_on` | Supply voltage of the chip in mV and its lowest values. Silabs switches only |
| `hang_address`, `hang_caller` | After `watchdog`: where the firmware hung. Silabs only |
| `parent_rssi`, `best_router_rssi`, `best_router` | Signal of the own router and of the best other one in dBm, closer to 0 is better. Silabs only |
| `missed_ack` | Share of transmissions in % that the router did not confirm. High = the router hardly hears the device. Silabs only |
| `parent_switch_count`, `parent_check_count` | Moves to another router and number of checks since the last start. Silabs only |
| `tx_power` | Transmit power in dBm at the last check. Silabs only |

More problems with a relay on than off point to the power supply, similar numbers point to the radio.

### Parent check

Silabs devices compare their router with the others after every connection and then every 5 minutes (battery devices: every
hour). They move by themselves if

- another router is at least 10 dB stronger, or
- the own router hardly hears them: `missed_ack` of 15 % or more on average over about an hour. A router left for this
  reason is not used for 3 hours, the second time for 24 hours.

`find_new_parent` on a Silabs switch tries the strongest other router right away, even if it is weaker (at least -75 dBm,
otherwise it simply rejoins). After about
15 minutes the switch goes back if the old router heard it clearly better. Another press before that tries the next router.
Telink and battery devices simply rejoin, and can end up on the same router again. Network, bindings and settings are always
kept.

Updates of many devices at the same time raise `missed_ack` everywhere, so do not judge the values during a round of updates.

### Endpoints

Endpoints of a 2-gang switch, needed for bindings: 1 `switch_left`, 2 `switch_right`, 3 `relay_left`, 4 `relay_right`.
See [endpoints.md](./docs/usage/endpoints.md).

`device_config` contains the pinout. A wrong value can make the switch unreachable, and then only flashing by wire helps.

## Helper scripts

| Script | Purpose |
| --- | --- |
| `helper_scripts/extract_pinout_from_silabs_data.py FILE` | Read the pinout from the user data dump of an original Silabs device |
| `helper_scripts/extract_pinout_from_telink_fw.py FILE` | The same from the firmware dump of an original Telink device |
| `helper_scripts/transpose_pinout.py` | Convert a pinout between Telink and Silabs modules on the same board (interactive) |
| `make tools/update_converters` | Generate the Zigbee2MQTT converters again after a change in `device_db.yaml` |
| `make tools/unused_image_type` | Next free image type for a new device |

## Take over changes from upstream

```bash
git remote add upstream https://github.com/romasku/tuya-zigbee-switch.git   # once
git fetch upstream
git checkout upstream-plus-fixes
git merge upstream/main
make tests
```

After a conflict in generated files (`bin/`, `zigbee2mqtt/`, `zha/`, `homed/`, `docs/supported_devices.md`), take either
side and build again.
