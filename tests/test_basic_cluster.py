import datetime
from dataclasses import dataclass

import pytest

from tests.client import StubProc
from tests.conftest import Device, wait_for
from tests.zcl_consts import (
    ZCL_ATTR_BASIC_APP_VER,
    ZCL_ATTR_BASIC_DATE_CODE,
    ZCL_ATTR_BASIC_DEVICE_CONFIG,
    ZCL_ATTR_BASIC_HW_VER,
    ZCL_ATTR_BASIC_HANG_ADDRESS,
    ZCL_ATTR_BASIC_HANG_CALLER,
    ZCL_ATTR_BASIC_MFR_NAME,
    ZCL_ATTR_BASIC_MODEL_ID,
    ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT,
    ZCL_ATTR_BASIC_PARENT_LOSS_COUNT,
    ZCL_ATTR_BASIC_POWER_SOURCE,
    ZCL_ATTR_BASIC_REBOOT_COUNT,
    ZCL_ATTR_BASIC_RESET_REASON,
    ZCL_ATTR_BASIC_STACK_VER,
    ZCL_ATTR_BASIC_STATUS_LED_STATE,
    ZCL_ATTR_BASIC_SW_BUILD_ID,
    ZCL_ATTR_BASIC_ZCL_VER,
    ZCL_CLUSTER_BASIC,
)


@dataclass
class AttrValueTestCase:
    name: str
    cluster: int
    attr: int
    expected: str


BASIC_ATTR_TEST_CASES = [
    AttrValueTestCase(
        name="ZCL Version",
        cluster=ZCL_CLUSTER_BASIC,
        attr=ZCL_ATTR_BASIC_ZCL_VER,
        expected="3",
    ),
    AttrValueTestCase(
        name="Application Version",
        cluster=ZCL_CLUSTER_BASIC,
        attr=ZCL_ATTR_BASIC_APP_VER,
        expected="3",
    ),
    AttrValueTestCase(
        name="Stack Version",
        cluster=ZCL_CLUSTER_BASIC,
        attr=ZCL_ATTR_BASIC_STACK_VER,
        expected="2",
    ),
    AttrValueTestCase(
        name="Hardware Version",
        cluster=ZCL_CLUSTER_BASIC,
        attr=ZCL_ATTR_BASIC_HW_VER,
        expected="0",
    ),
    AttrValueTestCase(
        name="Power Source",
        cluster=ZCL_CLUSTER_BASIC,
        attr=ZCL_ATTR_BASIC_POWER_SOURCE,
        expected="1",
    ),
]


@pytest.mark.parametrize("case", BASIC_ATTR_TEST_CASES, ids=lambda case: case.name)
def test_basic_cluster_read_attrs(device: Device, case: AttrValueTestCase):
    assert device.read_zigbee_attr(1, case.cluster, case.attr) == case.expected


def test_basic_cluster_read_manufacturer_and_model(
    device: Device,
    device_config: str,
):
    exp_manu, exp_model = device_config.split(";")[:2]

    assert (
        device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_MFR_NAME)
        == exp_manu
    )
    assert (
        device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_MODEL_ID)
        == exp_model
    )
    assert (
        device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_DEVICE_CONFIG)
        == device_config
    )


def test_basic_cluster_read_date_code(device: Device):
    date_code = device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_DATE_CODE)
    assert datetime.datetime.strptime(date_code, "%Y%m%d")  # dateCode


def test_basic_cluster_read_sw_build_id(device: Device):
    assert device.read_zigbee_attr(
        1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_SW_BUILD_ID
    ).startswith("0.0.0")


def test_network_led_control(device: Device) -> None:
    with StubProc(device_config="A;B;LB0;") as proc:
        device = Device(proc)
        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_STATUS_LED_STATE, "1"
        )
        wait_for(lambda: device.get_gpio("B0", refresh=True), 1.0)

        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_STATUS_LED_STATE, "0"
        )
        wait_for(lambda: not device.get_gpio("B0", refresh=True), 1.0)


@pytest.mark.parametrize("state", ["0", "1"], ids=lambda s: f"led_state={s}")
def test_network_led_preserved_via_nvm_control(device: Device, state: str) -> None:
    with StubProc(device_config="A;B;LB0;") as proc:
        device = Device(proc)
        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_STATUS_LED_STATE, state
        )

    with StubProc(device_config="A;B;LB0;") as proc:
        device = Device(proc)
        assert (
            device.read_zigbee_attr(
                1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_STATUS_LED_STATE
            )
            == state
        )
        assert device.get_gpio("B0", refresh=True) == (state == "1")


def test_multi_press_reset_count_default(device: Device) -> None:
    assert (
        device.read_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT
        )
        == "10"
    )


def test_multi_press_reset_count_preserved_via_nvm() -> None:
    with StubProc(device_config="A;B;SA0u;RB0;") as proc:
        device = Device(proc)
        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT, "5"
        )

    with StubProc(device_config="A;B;SA0u;RB0;") as proc:
        device = Device(proc)
        assert (
            device.read_zigbee_attr(
                1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_MULTI_PRESS_RESET_COUNT
            )
            == "5"
        )


def test_device_config_write_schedules_reset(tmp_path):
    # simple config will be written to NV and cause reset
    with StubProc(device_config="A;B;SA0u;RB0;") as proc:
        device = Device(proc)
        device.write_zigbee_attr(
            1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_DEVICE_CONFIG, "C;D;"
        )
        device.step_time(300)  # Device reboots after small delay
        assert proc.wait_for_exit(1.0)

    with StubProc() as proc:
        device = Device(proc)
        assert (
            device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_DEVICE_CONFIG)
            == "C;D;"
        )
        assert (
            device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_MFR_NAME)
            == "C"
        )
        assert (
            device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_MODEL_ID)
            == "D"
        )


def _read_basic(device: Device, attr: int) -> str:
    return device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, attr)


def test_reboot_count_survives_reboot() -> None:
    for expected in ("1", "2", "3"):
        with StubProc(device_config="A;B;SA0u;RB1;") as proc:
            device = Device(proc)
            assert _read_basic(device, ZCL_ATTR_BASIC_REBOOT_COUNT) == expected


def test_reset_reason(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("STUB_RESET_REASON", "2")
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        assert _read_basic(Device(proc), ZCL_ATTR_BASIC_RESET_REASON) == "2"


def test_hang_info(monkeypatch: pytest.MonkeyPatch) -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        assert _read_basic(device, ZCL_ATTR_BASIC_HANG_ADDRESS) == "0"
        assert _read_basic(device, ZCL_ATTR_BASIC_HANG_CALLER) == "0"

    monkeypatch.setenv("STUB_HANG_ADDRESS", "0xb564")
    monkeypatch.setenv("STUB_HANG_CALLER", "0x5f95")
    with StubProc(device_config="A;B;LC1;SA0u;RB1;") as proc:
        device = Device(proc)
        assert int(_read_basic(device, ZCL_ATTR_BASIC_HANG_ADDRESS)) == 0xB564
        assert int(_read_basic(device, ZCL_ATTR_BASIC_HANG_CALLER)) == 0x5F95


def test_parent_loss_count_starts_at_zero_after_reboot() -> None:
    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        device = Device(proc)
        assert _read_basic(device, ZCL_ATTR_BASIC_PARENT_LOSS_COUNT) == "0"
        proc.exec("parent_lost")
        proc.exec("parent_lost")
        assert _read_basic(device, ZCL_ATTR_BASIC_PARENT_LOSS_COUNT) == "2"

    with StubProc(device_config="A;B;SA0u;RB1;") as proc:
        assert _read_basic(Device(proc), ZCL_ATTR_BASIC_PARENT_LOSS_COUNT) == "0"


def test_diagnostics_with_dedicated_status_led() -> None:
    with StubProc(device_config="A;B;LC1;SA0u;RB1;") as proc:
        device = Device(proc)
        assert _read_basic(device, ZCL_ATTR_BASIC_REBOOT_COUNT) == "1"
        assert _read_basic(device, ZCL_ATTR_BASIC_STATUS_LED_STATE) in ("0", "1")
