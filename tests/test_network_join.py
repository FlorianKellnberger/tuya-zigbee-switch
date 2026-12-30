import pytest

from tests.client import StubProc
from tests.conftest import Device, wait_for
from tests.zcl_consts import (
    ZCL_ATTR_BASIC_FORCE_REJOIN,
    ZCL_ATTR_BASIC_HOLD_RESET_TIME,
    ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT,
    ZCL_ATTR_ONOFF_CONFIGURATION_SWITCH_LONG_PRESS_DUR,
    ZCL_CLUSTER_BASIC,
    ZCL_CLUSTER_ON_OFF_SWITCH_CONFIG,
    ZCL_ONOFF_CONFIGURATION_SWITCH_TYPE_MOMENTARY,
)

HAL_ZIGBEE_NETWORK_NOT_JOINED = 0
HAL_ZIGBEE_NETWORK_JOINED = 1
HAL_ZIGBEE_NETWORK_JOINING = 2


def test_tries_to_join_on_startup_not_joined() -> None:
    with StubProc(device_config="A;B;LB0;", joined=False) as proc:
        device = Device(proc)

        data = device.status()
        assert data["joined"] == str(HAL_ZIGBEE_NETWORK_JOINING)


def test_led_is_blinking() -> None:
    with StubProc(device_config="A;B;LB0;", joined=False) as proc:
        device = Device(proc)

        state = device.get_gpio("B0", refresh=True)
        for _ in range(4):
            device.step_time(500)
            assert device.get_gpio("B0", refresh=True) != state
            state = not state


def test_led_stops_blinking_after_join() -> None:
    with StubProc(device_config="A;B;LB0;", joined=False) as proc:
        device = Device(proc)

        device.set_network(HAL_ZIGBEE_NETWORK_JOINED)

        state = device.get_gpio("B0", refresh=True)
        for _ in range(4):
            device.step_time(500)
            assert device.get_gpio("B0", refresh=True) == state


def test_shared_switch_indicator_turns_off_after_join() -> None:
    with StubProc(device_config="A;B;SA0u;IA1;", joined=False) as proc:
        device = Device(proc)

        assert device.get_gpio("A1", refresh=True)

        device.set_network(HAL_ZIGBEE_NETWORK_JOINED)

        assert not device.get_gpio("A1", refresh=True)


def test_auto_joining_after_kicked() -> None:
    with StubProc(device_config="A;B;LB0;") as proc:
        device = Device(proc)

        device.set_network(HAL_ZIGBEE_NETWORK_NOT_JOINED)

        data = device.status()
        assert data["joined"] == str(HAL_ZIGBEE_NETWORK_JOINING)


def test_led_blinks_after_kicked() -> None:
    with StubProc(device_config="A;B;LB0;") as proc:
        device = Device(proc)

        device.set_network(HAL_ZIGBEE_NETWORK_NOT_JOINED)

        state = device.get_gpio("B0", refresh=True)
        for _ in range(4):
            device.step_time(500)
            assert device.get_gpio("B0", refresh=True) != state
            state = not state


@pytest.mark.parametrize(
    "device_config,button",
    [
        ("A;B;SA0u;RB1;", "A0"),
        ("A;B;XA0A1u;CB0B1;", "A0"),
        ("A;B;XA0A1u;CB0B1;", "A1"),
    ],
    ids=["switch", "cover_switch_open", "cover_switch_close"],
)
def test_leaves_on_multipress(device_config: str, button: str) -> None:
    with StubProc(device_config=device_config) as proc:
        device = Device(proc)
        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)

        # 9 presses should not cause the device to leave the network
        for _ in range(9):
            device.click_button(button)

        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)

        # 10th press should cause the device to leave the network
        device.click_button(button)
        assert device.status()["joined"] != str(HAL_ZIGBEE_NETWORK_JOINED)


def test_leaves_on_multipress_configurable() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)

        # Set multi-press count to reset to 5 via Basic cluster
        device.write_zigbee_attr(
            1,
            ZCL_CLUSTER_BASIC,
            ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT,
            5,
        )

        # 4 presses should not cause the device to leave the network
        for _ in range(4):
            device.click_button("A0")

        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)

        # 5th press should cause the device to leave the network
        device.click_button("A0")
        assert device.status()["joined"] != str(HAL_ZIGBEE_NETWORK_JOINED)


def test_multipress_reset_disabled_when_zero() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)

        # Disable multi-press reset by setting to 0 via Basic cluster
        device.write_zigbee_attr(
            1,
            ZCL_CLUSTER_BASIC,
            ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT,
            0,
        )

        # Pressing up to 15 times should never cause the device to leave
        for i in range(1, 16):
            device.click_button("A0")
            assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED), (
                f"Device unexpectedly reset after {i} presses"
            )


def test_hold_reset_disabled_by_default() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.zcl_switch_mode_set(1, ZCL_ONOFF_CONFIGURATION_SWITCH_TYPE_MOMENTARY)
        assert (
            device.read_zigbee_attr(
                1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_HOLD_RESET_TIME
            )
            == "0"
        )

        device.press_button("A0")
        device.step_time(30000)
        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)


def test_leaves_on_hold_configurable() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.zcl_switch_mode_set(1, ZCL_ONOFF_CONFIGURATION_SWITCH_TYPE_MOMENTARY)
        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_HOLD_RESET_TIME, 10
        )

        # A shorter hold must not reset
        device.press_button("A0")
        device.step_time(9000)
        device.release_button("A0")
        device.step_time(100)
        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)

        device.press_button("A0")
        device.step_time(10500)
        assert device.status()["joined"] != str(HAL_ZIGBEE_NETWORK_JOINED)


def test_hold_reset_ignored_in_toggle_mode() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        # Switches default to toggle mode: a rocker resting in "on" must not reset
        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_HOLD_RESET_TIME, 10
        )

        device.press_button("A0")
        device.step_time(30000)
        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)


def test_hold_reset_shorter_than_long_press() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.zcl_switch_mode_set(1, ZCL_ONOFF_CONFIGURATION_SWITCH_TYPE_MOMENTARY)
        device.write_zigbee_attr(
            1,
            ZCL_CLUSTER_ON_OFF_SWITCH_CONFIG,
            ZCL_ATTR_ONOFF_CONFIGURATION_SWITCH_LONG_PRESS_DUR,
            5000,
        )
        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_HOLD_RESET_TIME, 1
        )

        device.press_button("A0")
        device.step_time(1500)
        assert device.status()["joined"] != str(HAL_ZIGBEE_NETWORK_JOINED)


def test_hold_reset_time_preserved_via_nvm() -> None:
    with StubProc(device_config="A;B;SA0u;RB0;") as proc:
        device = Device(proc)
        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_HOLD_RESET_TIME, 10
        )

    with StubProc(device_config="A;B;SA0u;RB0;") as proc:
        device = Device(proc)
        assert (
            device.read_zigbee_attr(
                1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_HOLD_RESET_TIME
            )
            == "10"
        )


def test_leaves_on_onboard_button_long_press() -> None:
    with StubProc(device_config="A;B;BA0u;") as proc:
        device = Device(proc)
        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)

        device.press_button("A0")
        device.step_time(3000)

        assert device.status()["joined"] != str(HAL_ZIGBEE_NETWORK_JOINING)


def test_announces_after_join() -> None:
    with StubProc(device_config="A;B;LB0;", joined=False) as proc:
        device = Device(proc)

        device.set_network(HAL_ZIGBEE_NETWORK_JOINED)

        device.wait_for_announce()


def _rejoin_requested(device: Device) -> bool:
    return any(e.kind == "zcl_rejoin" for e in device._events)


def test_force_rejoin_keeps_network() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.freeze_time()
        device.clear_events()
        device.write_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_FORCE_REJOIN, 1)

        # Delayed, so the write response goes out first
        device.step_time(500)
        assert not _rejoin_requested(device)

        device.step_time(600)
        wait_for(lambda: _rejoin_requested(device))
        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINED)

        # Acts like a button: always reads back 0
        assert (
            device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_FORCE_REJOIN)
            == "0"
        )


def test_force_rejoin_zero_does_nothing() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.freeze_time()
        device.clear_events()
        device.write_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_FORCE_REJOIN, 0)
        device.step_time(2000)
        assert not _rejoin_requested(device)


def test_force_rejoin_ignored_when_not_joined() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.freeze_time()
        device.set_network(HAL_ZIGBEE_NETWORK_NOT_JOINED)
        device.clear_events()
        device.write_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_FORCE_REJOIN, 1)
        device.step_time(2000)
        assert not _rejoin_requested(device)


def steering_started(device: Device) -> bool:
    return device.has_event("zcl_start_network_steering")


def test_no_steering_with_network_data() -> None:
    with StubProc(device_config="A;B;LB0;") as proc:
        device = Device(proc)
        device.clear_events()

        # Out of reach of its parent: the stack rejoins, steering would open the network
        device.set_network(HAL_ZIGBEE_NETWORK_NOT_JOINED, network_data=True)
        for _ in range(5):
            device.step_time(1000)

        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_NOT_JOINED)
        assert not steering_started(device)

        # The network data is gone (left the network): look for a network again
        device.set_network(HAL_ZIGBEE_NETWORK_NOT_JOINED, network_data=False)

        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINING)
        assert steering_started(device)


def test_steering_without_network_data() -> None:
    with StubProc(device_config="A;B;LB0;", joined=False) as proc:
        device = Device(proc)

        status = device.status()
        assert status["joined"] == str(HAL_ZIGBEE_NETWORK_JOINING)
        assert status["network_data"] == "0"


def test_steering_after_leave() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.clear_events()

        for _ in range(10):  # multi press: leave the network
            device.click_button("A0")

        assert device.status()["joined"] == str(HAL_ZIGBEE_NETWORK_JOINING)
        assert steering_started(device)


def _rejoin_retries(device: Device) -> int:
    return sum(e.kind == "zcl_retry_rejoin" for e in device._events)


@pytest.mark.parametrize(
    "device_config,button",
    [("A;B;SA0u;RB1;", "A0"), ("A;B;XA0A1u;CB0B1;", "A1")],
    ids=["switch", "cover_switch"],
)
def test_press_retries_rejoin_when_out_of_reach(
    device_config: str, button: str
) -> None:
    with StubProc(device_config=device_config) as proc:
        device = Device(proc)
        device.freeze_time()
        device.set_network(HAL_ZIGBEE_NETWORK_NOT_JOINED, network_data=True)
        device.clear_events()

        # Not during the relay pulse
        device.press_button(button)
        device.step_time(100)
        assert _rejoin_retries(device) == 0

        device.step_time(400)
        wait_for(lambda: _rejoin_retries(device) == 1)


def test_press_does_not_rejoin_when_joined() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.freeze_time()
        device.clear_events()
        device.click_button("A0")
        device.step_time(1000)
        assert _rejoin_retries(device) == 0


def test_press_does_not_rejoin_without_network() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;", joined=False) as proc:
        device = Device(proc)
        device.freeze_time()
        device.clear_events()
        device.click_button("A0")
        device.step_time(1000)
        assert _rejoin_retries(device) == 0


def test_press_does_not_rejoin_if_back_in_time() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        device.freeze_time()
        device.set_network(HAL_ZIGBEE_NETWORK_NOT_JOINED, network_data=True)
        device.clear_events()
        device.press_button("A0")
        device.step_time(100)
        device.set_network(HAL_ZIGBEE_NETWORK_JOINED)
        device.step_time(1000)
        assert _rejoin_retries(device) == 0
