"""The safe value of an analog channel is its logical zero.

Rules validated by the owner:
  - the safe value of a channel is its logical zero, on every scope (2026-10-29): a
    `zeroAt: neutral` channel declares `CbusNeutral`, a `zeroAt: start` channel declares 0
    (a number, `CbusMinVal`, or an enumeration value worth 0: `RunLevel::IDLE`);
    digital channels have their own rule (`low`, failsafe alarms `fault`:
    test_fault_value.py);
  - anything else is refused by the builder, an error (2026-12-22: the living list of the
    channels not at their logical zero was empty once the rule was the right one; the
    gear engaged went from 1 to 0, no gear and no pull);
  - a centred channel declaring `CbusNeutral` without `zeroAt: neutral` is refused with a
    hint: it must say where its zero is.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.parser import ParseError, discover_and_parse  # noqa: E402

SRC = REPO_ROOT / "src"
TYPES = sorted(p.name for p in (SRC / "core" / "config" / "machines").iterdir()
               if p.is_dir() and p.name != "common")


def _tree(tmp_path, value, type_="analog", zero_at=None):
    folder = tmp_path / "src" / "core"
    folder.mkdir(parents=True)
    zero = f"  zeroAt: {zero_at}\n" if zero_at else ""
    (folder / "x.cb").write_text(
        f"channels:\n- id: X_BUS\n  infoName: x\n  type: {type_}\n  scope: SYSTEM\n"
        f"  theme: core\n  boardDirection: uplink\n  value: {value}\n{zero}", encoding="utf-8")
    return tmp_path


# =============================================================================
# 1. A CENTRED CHANNEL: zeroAt neutral, CbusNeutral
# =============================================================================

def test_a_centred_channel_at_neutral_passes(tmp_path):
    discover_and_parse(project_root=_tree(tmp_path, "CbusNeutral", zero_at="neutral"))


@pytest.mark.parametrize("value", ["0", "1", "CbusMaxVal"])
def test_a_centred_channel_elsewhere_is_refused(tmp_path, value):
    with pytest.raises(ParseError, match=r"X_BUS.*zeroAt: neutral.*CbusNeutral"):
        discover_and_parse(project_root=_tree(tmp_path, value, zero_at="neutral"))


# =============================================================================
# 2. A SIZE WITHOUT SIGN: zeroAt start, 0
# =============================================================================

@pytest.mark.parametrize("value", ["0", "CbusMinVal", "RunLevel::IDLE"])
def test_a_size_at_zero_passes(tmp_path, value):
    discover_and_parse(project_root=_tree(tmp_path, value))


@pytest.mark.parametrize("value", ["1", "CbusMaxVal", "RunLevel::STARTING"])
def test_a_size_elsewhere_is_refused(tmp_path, value):
    with pytest.raises(ParseError, match=r"X_BUS.*logical zero, 0"):
        discover_and_parse(project_root=_tree(tmp_path, value))


def test_neutral_without_zero_at_neutral_is_refused_with_a_hint(tmp_path):
    with pytest.raises(ParseError, match=r"declares `zeroAt: neutral`"):
        discover_and_parse(project_root=_tree(tmp_path, "CbusNeutral"))


def test_digital_channels_are_not_concerned(tmp_path):
    discover_and_parse(project_root=_tree(tmp_path, "low", type_="digital"))


# =============================================================================
# 3. THE PROJECT
# =============================================================================

@pytest.mark.parametrize("machine_type", [None] + TYPES)
def test_every_channel_of_the_project_is_at_its_logical_zero(machine_type):
    discover_and_parse(project_root=REPO_ROOT, machine_type=machine_type)   # no raise
