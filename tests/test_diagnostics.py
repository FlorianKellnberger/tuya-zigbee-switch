from client import StubProc
from conftest import Device
from zcl_consts import (
    ZCL_ATTR_BASIC_BEST_ROUTER,
    ZCL_ATTR_BASIC_BEST_ROUTER_RSSI,
    ZCL_ATTR_BASIC_MISSED_ACK,
    ZCL_ATTR_BASIC_PARENT_CHECK_COUNT,
    ZCL_ATTR_BASIC_PARENT_LOSS_COUNT,
    ZCL_ATTR_BASIC_PARENT_LOSS_COUNT_RELAY_ON,
    ZCL_ATTR_BASIC_PARENT_RSSI,
    ZCL_ATTR_BASIC_PARENT_SWITCH_COUNT,
    ZCL_ATTR_BASIC_REBOOT_COUNT,
    ZCL_ATTR_BASIC_REBOOT_COUNT_RELAY_ON,
    ZCL_ATTR_BASIC_RELAY_ON_TIME,
    ZCL_ATTR_BASIC_SUPPLY_MIN_RELAY_OFF,
    ZCL_ATTR_BASIC_SUPPLY_MIN_RELAY_ON,
    ZCL_ATTR_BASIC_SUPPLY_VOLTAGE,
    ZCL_ATTR_BASIC_TX_POWER,
    ZCL_ATTR_BASIC_UPTIME,
    ZCL_CLUSTER_BASIC,
)

LATCHING = "A;B;SA0u;RB1B2;LP20;"


def read(device: Device, attr: int) -> int:
    return int(device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, attr))


def step(device: Device, total_ms: int) -> None:
    for _ in range(total_ms // 10_000):
        device.step_time(10_000)


def test_parent_loss_is_split_by_relay_state() -> None:
    with StubProc(device_config=LATCHING) as proc:
        device = Device(proc)
        proc.exec("parent_lost")
        device.zcl_relay_on(2)
        proc.exec("parent_lost")
        proc.exec("parent_lost")
        device.zcl_relay_off(2)
        proc.exec("parent_lost")
        assert read(device, ZCL_ATTR_BASIC_PARENT_LOSS_COUNT) == 4
        assert read(device, ZCL_ATTR_BASIC_PARENT_LOSS_COUNT_RELAY_ON) == 2


def test_parent_switch_is_not_a_parent_loss() -> None:
    with StubProc(device_config=LATCHING) as proc:
        device = Device(proc)
        assert read(device, ZCL_ATTR_BASIC_PARENT_SWITCH_COUNT) == 0
        proc.exec("parent_switched")
        proc.exec("parent_switched")
        assert read(device, ZCL_ATTR_BASIC_PARENT_SWITCH_COUNT) == 2
        assert read(device, ZCL_ATTR_BASIC_PARENT_LOSS_COUNT) == 0


def test_parent_check_result() -> None:
    with StubProc(device_config=LATCHING) as proc:
        device = Device(proc)
        assert read(device, ZCL_ATTR_BASIC_PARENT_CHECK_COUNT) == 0
        assert read(device, ZCL_ATTR_BASIC_PARENT_RSSI) == -128
        assert read(device, ZCL_ATTR_BASIC_BEST_ROUTER_RSSI) == -128
        assert read(device, ZCL_ATTR_BASIC_BEST_ROUTER) == 0xFFFF
        assert read(device, ZCL_ATTR_BASIC_TX_POWER) == -128
        assert read(device, ZCL_ATTR_BASIC_MISSED_ACK) == 255
        proc.exec("parent_check 3 -82 -75 0xC634 11 37")
        assert read(device, ZCL_ATTR_BASIC_PARENT_CHECK_COUNT) == 3
        assert read(device, ZCL_ATTR_BASIC_PARENT_RSSI) == -82
        assert read(device, ZCL_ATTR_BASIC_BEST_ROUTER_RSSI) == -75
        assert read(device, ZCL_ATTR_BASIC_BEST_ROUTER) == 0xC634
        assert read(device, ZCL_ATTR_BASIC_TX_POWER) == 11
        assert read(device, ZCL_ATTR_BASIC_MISSED_ACK) == 37


def test_reboot_is_split_by_relay_state() -> None:
    with StubProc(device_config=LATCHING) as proc:
        device = Device(proc)
        device.zcl_relay_on(2)
        device.step_time(300)
        assert read(device, ZCL_ATTR_BASIC_REBOOT_COUNT_RELAY_ON) == 0

    with StubProc(device_config=LATCHING) as proc:
        device = Device(proc)
        assert read(device, ZCL_ATTR_BASIC_REBOOT_COUNT) == 2
        assert read(device, ZCL_ATTR_BASIC_REBOOT_COUNT_RELAY_ON) == 1
        # Also counts if the relay is off after the restart
        device.zcl_relay_off(2)
        device.step_time(300)

    with StubProc(device_config=LATCHING) as proc:
        device = Device(proc)
        assert read(device, ZCL_ATTR_BASIC_REBOOT_COUNT) == 3
        assert read(device, ZCL_ATTR_BASIC_REBOOT_COUNT_RELAY_ON) == 1


def test_one_of_two_relays_counts_as_on() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;SA1u;RB2;") as proc:
        device = Device(proc)
        device.zcl_relay_on(3)
        device.zcl_relay_on(4)
        device.zcl_relay_off(3)
        proc.exec("parent_lost")
        assert read(device, ZCL_ATTR_BASIC_PARENT_LOSS_COUNT_RELAY_ON) == 1


def test_uptime_and_relay_on_time() -> None:
    with StubProc(device_config=LATCHING) as proc:
        device = Device(proc)
        step(device, 120_000)
        device.zcl_relay_on(2)
        step(device, 180_000)
        device.zcl_relay_off(2)
        step(device, 60_000)
        assert read(device, ZCL_ATTR_BASIC_UPTIME) == 6
        assert read(device, ZCL_ATTR_BASIC_RELAY_ON_TIME) == 3


def test_lowest_supply_voltage_by_relay_state() -> None:
    with StubProc(device_config=LATCHING) as proc:
        device = Device(proc)
        for mv in (3300, 3250, 3310):
            device.set_battery_voltage(mv)
            step(device, 10_000)
        device.zcl_relay_on(2)
        for mv in (3290, 2900, 3300):
            device.set_battery_voltage(mv)
            step(device, 10_000)
        assert read(device, ZCL_ATTR_BASIC_SUPPLY_VOLTAGE) == 3300
        assert read(device, ZCL_ATTR_BASIC_SUPPLY_MIN_RELAY_ON) == 2900


def test_supply_not_measured_on_battery_devices() -> None:
    with StubProc(device_config="A;B;BTA1;SA0u;") as proc:
        device = Device(proc)
        step(device, 60_000)
        assert read(device, ZCL_ATTR_BASIC_SUPPLY_VOLTAGE) == 0
