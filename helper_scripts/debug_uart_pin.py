#!/usr/bin/env python3
"""Choose the UART TX pin of a debug build and tell where to connect it.

Prints only the chosen pin (e.g. A6) on stdout, everything else goes to stderr.
Without --pin it asks. Enter, or no terminal, takes the first free pin.
"""

import argparse
import re
import sys

import yaml

# GPIOs on the module edge, in the order they are offered: first the pins labelled TX and RX, as they
# are easy to find. Positions: module seen from the front (chip side), antenna up, counted from the top.
ZS3L_PINS = {
    "A5": "right side, 1st from top (labelled TX, pin 16)",
    "A6": "right side, 2nd from top (labelled RX, pin 15)",
    "B1": "right side, 3rd from top (pin 14)",
    "B0": "right side, 4th from top (pin 13)",
    "C2": "right side, 5th from top (pin 12)",
    "D0": "right side, 6th from top (pin 11)",
    "D1": "right side, 7th from top (pin 10)",
    "C0": "left side, 4th from top (pin 4)",
    "A0": "left side, 5th from top (pin 5)",
    "C1": "left side, 2nd from top (labelled ADC, pin 2)",
    "A3": "left side, 6th from top (pin 6)",
    "A4": "left side, 7th from top (pin 7)",
}
ZT3L_PINS = {
    "B1": "right side, 1st from top (labelled TX)",
    "B7": "right side, 2nd from top (labelled RX)",
    "B5": "right side, 3rd from top",
    "B4": "right side, 4th from top",
    "A0": "right side, 5th from top",
    "D4": "right side, 6th from top",
    "C0": "right side, 7th from top",
    "C4": "left side, 2nd from top",
    "D7": "left side, 4th from top",
    "D2": "left side, 5th from top",
    "C3": "left side, 6th from top",
    "C2": "left side, 7th from top",
}
# Needed for flashing, or taken by the (unused) UART RX
RESERVED = {
    "silabs": {"A1": "SWCLK", "A2": "SWDIO", "B2": "UART RX"},
    "telink": {"A7": "SWS"},
}
PIN = "[A-F][0-7]"


def used_pins(config_str):
    """Map each pin of a device config to the entry that uses it, see src/device_config/config_parser.c."""
    used = {}
    for entry in (e.strip() for e in config_str.split(";")[2:]):
        match = re.match(rf"(?:BT({PIN})|[RXC]({PIN})({PIN})?|[BLIS]({PIN}))", entry)
        for pin in match.groups() if match else ():
            if pin:
                used[pin] = entry
    return used


def mcu_of(device):
    return device["mcu"] or ""  # Some unfinished entries have none


def module_for(device):
    """Module name and its pins. No pins if the module of this chip is not known here."""
    if mcu_of(device).startswith("EFR32MG21"):
        return "ZS3L", ZS3L_PINS
    if mcu_of(device) == "TLSR8258":
        return "ZT3L", ZT3L_PINS
    return None, {}


def problem_with(pin, used, reserved):
    if not re.fullmatch(PIN, pin):
        return f"'{pin}' is not a pin name, expected e.g. A6"
    if pin in reserved:
        return f"{pin} is reserved for {reserved[pin]}"
    if pin in used:
        return f"{pin} is used by this device ({used[pin]})"
    return None


def normalize(pin):
    """Accept a6, PA6, PA06 and A6."""
    return re.sub(r"^P?([A-F])0?([0-9])$", r"\1\2", pin.strip().upper())


def log(text=""):
    print(text, file=sys.stderr)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db_file", default="device_db.yaml")
    parser.add_argument("--board", required=True)
    parser.add_argument("--pin", help="use this pin instead of asking")
    parser.add_argument("--where", action="store_true", help="only tell where --pin is")
    args = parser.parse_args()

    with open(args.db_file) as f:
        device = yaml.safe_load(f)[args.board]
    module, positions = module_for(device)
    used = used_pins(device["config_str"])
    reserved = RESERVED["telink" if mcu_of(device) == "TLSR8258" else "silabs"]
    # Without a pin list, offer at least the default of the firmware
    free = [pin for pin in positions or ["B1"] if pin not in used]

    # Every pin is taken on some 4-gang boards: an LED is the only thing that can share its pin
    shared = [] if free else [pin for pin in positions if used[pin][0] in "IL"]
    for pin in shared:
        del used[pin]
    free = free or shared

    if args.where:
        where = positions.get(normalize(args.pin))
        if where:
            print(f"{module} module, chip side, antenna up: {where}")
        else:
            print("Position not known, see the pinout of your module")
        return

    if args.pin:
        pin = normalize(args.pin)
        problem = problem_with(pin, used, reserved)
        if problem:
            sys.exit(f"Error: {problem}. Free pins: {', '.join(free) or 'unknown'}")
        print(pin)
        return

    log(f"Used by {args.board}: {', '.join(sorted(used))}")
    if positions:
        if shared:
            log("No free pin. These drive an LED: it flickers and may disturb the output.")
        else:
            log("Free pins:")
        log(f"({module} module, chip side, antenna up)")
        for pin in free:
            log(f"  {pin}  {positions[pin]}")
    if not sys.stdin.isatty():
        if not free:
            sys.exit("Error: no free pin known for this device")
        print(free[0])
        return

    while True:
        default = f" [{free[0]}]" if free else ""
        sys.stderr.write(f"TX pin for the debug output{default}: ")
        sys.stderr.flush()
        pin = normalize(sys.stdin.readline()) or (free[0] if free else "")
        problem = problem_with(pin, used, reserved)
        if not problem:
            print(pin)
            return
        log(problem)


if __name__ == "__main__":
    main()
