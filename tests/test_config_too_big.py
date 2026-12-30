import pytest

from conftest import Device
from zcl_consts import (
    ZCL_ATTR_BASIC_MFR_NAME,
    ZCL_ATTR_ONOFF_CONFIGURATION_SWITCH_RELAY_MODE,
    ZCL_CLUSTER_BASIC,
    ZCL_CLUSTER_ON_OFF_SWITCH_CONFIG,
)

# More entries of every kind than the firmware has room for: 6 switches,
# 6 relays, 4 cover switches and 4 covers. Too many entries must be skipped and
# endpoints that do not fit must be left out instead of writing past the arrays.
TOO_BIG = (
    "StubManufacturer;StubDevice;"
    "SA0u;SA1u;SA2u;SA3u;SA4u;SA5u;"
    "RB0;RB1;RB2;RB3;RB4;RB5;"
    "XC0C1u;XC2C3u;XC4C5u;XC6C7u;"
    "CD0D1;CD2D3;CD4D5;CD6D7;"
)


@pytest.fixture
def device_config() -> str:
    return TOO_BIG


def test_too_big_config_still_boots(device: Device):
    """Endpoint 1 keeps Basic, so the device can be reached to fix its config."""
    assert device.read_zigbee_attr(1, ZCL_CLUSTER_BASIC, ZCL_ATTR_BASIC_MFR_NAME) is not None


def test_too_big_config_keeps_first_switches(device: Device):
    """The first four switches still work as usual."""
    for ep in [1, 2, 3, 4]:
        assert device.read_zigbee_attr(
            ep, ZCL_CLUSTER_ON_OFF_SWITCH_CONFIG,
            ZCL_ATTR_ONOFF_CONFIGURATION_SWITCH_RELAY_MODE,
        ) is not None
