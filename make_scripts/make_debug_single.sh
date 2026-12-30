#!/usr/bin/env bash

# Builds debugging firmware for a single device using the build system.
# Updates indexes, converters, quirks, extensions and supported devices list.

# Estimated runtime: 5 seconds

# Requires dependencies, sdk and toolchain.
#   Get them by runnnig make_install.sh.

# Debug flag enables prints. To view them:
#   connect a serial monitor to the UART TX pin.

# Usage: make_scripts/make_debug_single.sh [DEVICE] [TX_PIN]
#   e.g. make_scripts/make_debug_single.sh SWITCH_ZEMISMART_2_TS0012 A6
#   Without TX_PIN the script lists the free pins and asks. It refuses pins the device uses itself.
#   The RX pin stays at its default, it is not needed to read the output.

set -e                                           # Exit on error.
cd "$(dirname "$(dirname "$(realpath "$0")")")"  # Go to project root.

DEVICE=${1:-BOARD__ZIGBEE_ZTU_2}  # Device from the 1st argument

# Check if device exists in database
if ! yq -e ".${DEVICE}" device_db.yaml >/dev/null 2>&1; then
    echo "Error: Device '$DEVICE' not found in device_db.yaml"
    echo "Available devices:"
    yq 'keys[]' device_db.yaml | head -10
    echo "... (run 'yq keys device_db.yaml' to see all)"
    exit 1
fi

# Get device info from database
MCU=$(yq -r ".${DEVICE}.mcu" device_db.yaml)
PLATFORM=$(if [[ "$MCU" == "TLSR8258" ]]; then echo "telink"; else echo "silabs"; fi)

# Choose the UART TX pin (asks if there is no 2nd argument)
DEBUG_TX_PIN=$(python3 helper_scripts/debug_uart_pin.py --board "$DEVICE" ${2:+--pin "$2"})
export DEBUG_TX_PIN

echo "Building debug firmware for device: $DEVICE (MCU: $MCU, Platform: $PLATFORM, TX pin: $DEBUG_TX_PIN)"

# Build router version with debug enabled
echo "=== Building router version with debug ==="
TYPE=router
BOARD=$DEVICE DEVICE_TYPE=$TYPE DEBUG=1 make board/build-firmware
echo "Checking if files were created for board: $DEVICE ($TYPE)"
ls -l bin/$TYPE/$DEVICE/ 2>/dev/null || echo "No router files found"

# Build end_device version with debug enabled  
echo "=== Building end_device version with debug ==="
TYPE=end_device
BOARD=$DEVICE DEVICE_TYPE=$TYPE DEBUG=1 make board/build-firmware
echo "Checking if files were created for board: $DEVICE ($TYPE)"
ls -l bin/$TYPE/${DEVICE}_END_DEVICE/ 2>/dev/null || echo "No end_device files found"

echo "=== Updating integration files ==="
make tools/update_converters
make tools/update_zha_quirk
make tools/update_homed_extension
make tools/update_supported_devices

echo "=== Build complete ==="
echo "Debug firmware built for $DEVICE"
echo "Connect to the RX pin of your serial adapter: $DEBUG_TX_PIN"
echo "  $(python3 helper_scripts/debug_uart_pin.py --board "$DEVICE" --pin "$DEBUG_TX_PIN" --where)"
echo "Also connect GND. Settings: 115200 baud, 8N1, 3.3 V level. Never while the device is on mains!"
