# About this fork

Fork of [romasku/tuya-zigbee-switch](https://github.com/romasku/tuya-zigbee-switch). It stays close to upstream and only
adds a few fixes and build helpers. The general documentation is in [readme.md](./readme.md) and [docs/](./docs/), this
page only covers what is different here and the commands needed day to day.

**Work on the branch `upstream-plus-fixes`.** The OTA index of this fork points to it. `main` is not used for the devices.

## What is different

- Silabs: rejoins by itself after the parent or Coordinator was away, timers survive more than 36 hours of uptime,
  hardware watchdog
- `hold_reset_time`: hold a button for this many seconds for a factory reset (0 = off)
- `find_parent`: button (`find_new_parent`) in Zigbee2MQTT that makes a switch rejoin and choose its router again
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

All four are switches without neutral and run as End Devices.

## Most important commands

Run everything in the project folder, on Debian or Ubuntu.

| Task | Command |
| --- | --- |
| Install the tools (once) | `make_scripts/make_install.sh` |
| Activate the Python environment (every new terminal) | `source .venv/bin/activate` |
| Build one device | `make_scripts/make_single.sh SWITCH_ZEMISMART_2_TS0012` |
| Build all devices | `make_scripts/make_all.sh` (empties the OTA index first, see below) |
| Build with debug output on the UART | set `DEVICE` in `make_scripts/make_debug_single.sh`, then run it |
| Run the tests (no hardware needed) | `make tests` |
| Simulate a device interactively | `make stub/run` |
| Show all make commands | `make help` |

## Release a new version over the air

1. Commit the code changes **before** building. The version number and the file name come from the commit.
2. Build every device that should get the update:

   ```bash
   for board in SWITCH_ZEMISMART_2_TS0011 SWITCH_ZEMISMART_2_TS0012 SWITCH_YC34_TS0011 SWITCH_YC34_TS0012; do
     make_scripts/make_single.sh $board || break
   done
   ```

3. Commit and push the generated files:

   ```bash
   git add -A bin zigbee2mqtt zha homed docs/supported_devices.md
   git commit -m "Build" && git push
   ```

4. In Zigbee2MQTT: OTA page → check for updates → update.
5. If the converter changed, copy
   [`zigbee2mqtt/converters/switch_custom.js`](./zigbee2mqtt/converters/switch_custom.js) to `external_converters/` in the
   Zigbee2MQTT data folder and restart Zigbee2MQTT. If a new setting does not show up, run "Interview" and "Reconfigure"
   on the device.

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
| Which firmware is running? | Zigbee2MQTT → device → firmware ID, for example `1.1.6-5e8315eb` (version and commit) |
| No update is offered | Is the new index pushed? Is the installed version already the same? Does the index have the image type of the device? |
| Pinout, relay pulse | `device_config` in Zigbee2MQTT. `LP20` = 20 ms relay pulse |
| Switch hangs on a weak router | Press `find_parent`. The switch stays in the network, bindings are kept. It can choose the same router again |
| Switch drops out after switching | Without neutral, the supply can collapse for a moment. Check the load, then the relay pulse |
| Factory reset | Hold a button for `hold_reset_time` seconds, or press it `multi_press_reset_count` times in a row (0 = off) |
| Firmware messages | Debug build and serial adapter, see [debugging.md](./docs/contribute/debugging.md) |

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
