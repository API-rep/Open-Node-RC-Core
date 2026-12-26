"""The dumper_truck channel set: BOARD inputs, BASE command buses, SYSTEM computed states.

Rules validated by the owner:
  - BASE holds the standard command buses only:
    the BASE of a machine type writes no direction (only a coupler does), and
    the whole BASE is broadcast from the main board to the extensions;
  - the command source writes the intent (the button), the machine computes
    the state: the inputs (*_STICK, *_BTN) are BOARD under HAS_REMOTE, on the
    board that acquires the commands only (model B, 2026-11-24);
    KEY_ACTIVE is SYSTEM uplink;
  - the values computed by the processor chains are BASE buses (TRACTION_BUS, DIRECTION_BUS...);
  - GEAR_SHIFTING is removed (no reader);
  - a .cb lives next to what is responsible for it: the SYSTEM channels
    computed by the chains of a machine type live under
    core/config/machines/<type>/processors/, not in the generic core;
    the exception is KEY_ACTIVE, the request of the key, which belongs to the key module
    (core/system/modules/key/key_active.cb, requires HAS_INPUT_PROC and HAS_REMOTE), generic to every machine.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[3]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.canon import canonize  # noqa: E402
from scripts.combus_builder.generator import between_boards  # noqa: E402
from scripts.combus_builder.parser import discover_and_parse  # noqa: E402


@pytest.fixture(scope="module")
def channels():
    _, _, parsed = discover_and_parse(project_root=REPO_ROOT, machine_type="dumper_truck")
    return {ch.id: ch for ch in canonize(parsed).canonical_definitions}


def _dir(ch):
    """Surface direction of a canonical channel: uplink, downlink, both, none (OR variants with _or)."""
    d, d_or = ch.direction, ch.direction_or
    base = d | d_or
    name = {frozenset({"uplink"}): "uplink", frozenset({"downlink"}): "downlink",
            frozenset({"uplink", "downlink"}): "both"}.get(frozenset(base), "none")
    return name + ("_or" if d_or else "")


def test_the_base_of_the_type_writes_no_node_direction(channels):
    left = sorted(cid for cid, ch in channels.items() if ch.scope == "BASE" and _dir(ch) != "none")
    assert left == [], f"BASE channels with a nodeDirection: {left}"


@pytest.mark.parametrize("cid", ["THROTTLE_STICK", "STEERING_STICK", "DUMP_STICK", "BRAKE_STICK",
                                 "SUBGEAR_SET_BTN", "GEAR_UP_BTN", "GEAR_DOWN_BTN", "CRUISE_UP_BTN", "CRUISE_DOWN_BTN", "HORN_BTN",
                                 "KEY_BTN", "DIRECT_DRIVE_BTN", "CRUISE_TOGGLE_BTN"])
def test_inputs_are_board_under_has_remote(channels, cid):
    assert (channels[cid].scope, _dir(channels[cid]), set(channels[cid].requires)) ==         ("BOARD", "none", {"HAS_REMOTE"})


def test_the_inputs_are_all_the_stick_and_btn_channels(channels):
    """No input left elsewhere: every *_STICK / *_BTN of the type is BOARD under HAS_REMOTE."""
    left = sorted(cid for cid, ch in channels.items() if cid.endswith(("_STICK", "_BTN"))
                  and (ch.scope, set(ch.requires)) != ("BOARD", {"HAS_REMOTE"}))
    assert left == []


@pytest.mark.parametrize("cid", ["KEY_ACTIVE"])
def test_computed_states_are_system_uplink(channels, cid):
    assert (channels[cid].scope, _dir(channels[cid])) == ("SYSTEM", "uplink")


@pytest.mark.parametrize("cid", ["TRACTION_BUS", "DIRECTION_BUS", "ENGINE_RPM_BUS", "GEAR_CTRL", "GEAR_SUB_CTRL", "CRUISE_CTRL",
                                 "HORN_BUS", "LIGHTS_BUS", "HAZARDS_BUS", "INDICATOR_LEFT_BUS", "INDICATOR_RIGHT_BUS"])
def test_the_controls_and_movements_are_in_the_base_of_the_type(channels, cid):
    assert channels[cid].scope == "BASE"


def test_gear_shifting_is_removed(channels):
    assert "GEAR_SHIFTING" not in channels


def test_the_key_request_lives_with_the_key_module(channels):
    parts = channels["KEY_ACTIVE"].source_path.parts
    assert ("core", "system", "modules", "key") == tuple(parts[parts.index("core"):parts.index("core") + 4]), \
        channels["KEY_ACTIVE"].source_path


def test_generic_core_holds_no_dumper_channel():
    folder = REPO_ROOT / "src" / "core" / "system" / "combus" / "processors"
    assert sorted(p.name for p in folder.glob("*.cb")) == []


@pytest.mark.parametrize("cid,requires,theme", [
    ("KEY_ACTIVE", {"HAS_INPUT_PROC", "HAS_REMOTE"}, "input"),
])
def test_computed_states_are_produced_by_their_processing_board(channels, cid, requires, theme):
    """Only the board that runs the chain declares the channel uplink: the others get it by diffusion."""
    assert set(channels[cid].requires) == requires
    assert channels[cid].theme == theme


def test_the_whole_base_is_broadcast_from_the_main_board(channels):
    """Every BASE channel is produced on the main board and received by the extensions."""
    base = [ch for ch in channels.values() if ch.scope == "BASE"]
    assert base
    wrong = sorted(ch.id for ch in base
                   if (between_boards(ch, "main"), between_boards(ch, "ext"))
                   != (frozenset({"uplink"}), frozenset({"downlink"})))
    assert wrong == [], f"BASE channels not broadcast: {wrong}"
