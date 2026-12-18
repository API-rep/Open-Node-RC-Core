"""The value of an analog channel named by an enumeration of the project: `value: RunLevel::IDLE`.

Rules validated by the owner (2026-12-18):
  - one syntax, `Enum::NAME`, the C++ name, in a `.cb` and in a configuration;
  - the enumerations a `.cb` can name are those of include/defs/*.h;
  - the generated C++ writes the name, never the number;
  - the contracts (MD5) hash the number: `RunLevel::IDLE` hashes like `0`, and a renumbered
    enumeration changes them.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[3]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.tests._dirs import direction_fields  # noqa: E402
from scripts.combus_builder.canon.channels import (  # noqa: E402
    ChannelValidationError,
    EnumValue,
    validate_channel,
)
from scripts.combus_builder.generator import View, ViewChannel, _contract_value, _render_value  # noqa: E402
from scripts.combus_builder.md5 import compute_view_hash  # noqa: E402
from scripts.combus_builder.proc_sheet import project_enums  # noqa: E402


def _raw(value, type_="analog"):
    return {"id": "X", "infoName": "x", "type": type_, "scope": "BASE", "theme": "core",
            **direction_fields("BASE", "uplink"), "value": value}


def _channel(value, type_="analog"):
    return validate_channel(Path("x.cb"), _raw(value, type_), 0)


def _md5(ch):
    view = View(name="combus_base", channels=[ViewChannel(0, ch)], wire_end=1, wire_end_analog=1, wire_end_digital=0)
    return compute_view_hash(view).md5_hex


# =============================================================================
# 1. READING
# =============================================================================

def test_the_project_enumerations_are_read_with_their_numbers():
    run_level = project_enums()["RunLevel"]
    assert run_level["IDLE"] == 0
    assert run_level["SHUTDOWN"] == 5
    assert "RESET" not in run_level                 # removed: only a hardware reset leaves SHUTDOWN


def test_a_value_of_an_enumeration_becomes_an_enum_value():
    ch = _channel("RunLevel::IDLE")
    assert ch.value == EnumValue("RunLevel", "IDLE", 0)


# =============================================================================
# 2. REFUSED
# =============================================================================

def test_an_unknown_enumeration_is_refused():
    with pytest.raises(ChannelValidationError, match="not an enumeration"):
        _channel("Runlevel::IDLE")


def test_an_unknown_value_is_refused_with_a_hint():
    with pytest.raises(ChannelValidationError, match="not a value of RunLevel"):
        _channel("RunLevel::IDEL")


def test_a_number_outside_the_analog_range_is_refused():
    with pytest.raises(ChannelValidationError, match="outside"):
        _channel("RunLevel::NOT_YET_SET")          # -1


def test_a_digital_channel_takes_no_enumeration():
    with pytest.raises(ChannelValidationError):
        _channel("RunLevel::IDLE", type_="digital")


# =============================================================================
# 3. WRITTEN AND HASHED
# =============================================================================

def test_the_cpp_code_writes_the_name():
    assert _render_value(_channel("RunLevel::SHUTDOWN"), "analog") == "static_cast<uint16_t>(RunLevel::SHUTDOWN)"


def test_the_contract_hashes_the_number():
    assert _contract_value(_channel("RunLevel::SHUTDOWN"), "analog") == "5u"


def test_a_named_value_hashes_like_its_number():
    assert _md5(_channel("RunLevel::IDLE")) == _md5(_channel(0))
    assert _md5(_channel("RunLevel::SHUTDOWN")) != _md5(_channel(0))
