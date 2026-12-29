"""The `safeAtInit` field of an input of the machine type (review 08, finding 3).

Rules validated by the owner (2026-12-04):
  - a source that becomes the driver waits until every input it must find at rest is
    at its safe value, all at the same time, for a short while; only then it drives;
  - every input must be at rest by default (`safeAtInit: true`); an input that may
    stay held when a source comes back (a light switch) declares `safeAtInit: false`;
    a forgotten flag only blocks the resume, it never lets a held command through;
  - the field is accepted on an input of the type only (BOARD, `requires: [HAS_REMOTE]`):
    no dead field; a boolean, nothing else;
  - the builder generates the list of the inputs to check (kRemote*RestInputs), next to
    kRemote*Inputs: no hand-written list;
  - the field is a policy of the machine: it stays out of every contract (MD5).
"""

from __future__ import annotations

import dataclasses
import re
import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.tests._dirs import direction_fields
from scripts.combus_builder.canon import canonize  # noqa: E402
from scripts.combus_builder.canon.channels import ChannelValidationError  # noqa: E402
from scripts.combus_builder.flags import BuildContext  # noqa: E402
from scripts.combus_builder.generator import generate  # noqa: E402
from scripts.combus_builder.links import remote_channels  # noqa: E402
from scripts.combus_builder.parser import discover_config_files, parse_all  # noqa: E402

SRC = REPO_ROOT / "src"
TYPE = "MACHINE_TYPE_DUMPER_TRUCK"
MACHINE = ("IS_MACHINE", TYPE, "HAS_REMOTE")


def _ctx(*flags):
    return BuildContext(buildroot=SRC, defines=frozenset(flags), defines_with_value={},
                        cppdefines_source="override")


def _raw(safe=None, scope="BOARD", requires=("HAS_REMOTE",), type_="digital", direction=None):
    raw = {"id": "LIGHT_SW", "infoName": "light switch", "type": type_, "scope": scope, "theme": "core",
           "value": "low" if type_ == "digital" else "CbusNeutral"}
    if requires is not None:
        raw["requires"] = list(requires)
    if direction is not None:
        raw.update(direction_fields(scope, direction))
    if safe is not None:
        raw["safeAtInit"] = safe
    return raw


def _canon(raw):
    return canonize([(Path("x.cb"), "channel_def", {"channels": [raw]})]).canonical_definitions[0]


@pytest.fixture(scope="module")
def dumper():
    return canonize(parse_all(discover_config_files(SRC, machine_type="dumper_truck"))).canonical_definitions


def _exempt(channels, *ids):
    """The channels, with `safeAtInit: false` on the given inputs, as a .cb would declare it."""
    out = []
    for ch in channels:
        if ch.id in ids:
            ch = dataclasses.replace(ch, safe_at_init=False, raw={**ch.raw, "safeAtInit": False})
        out.append(ch)
    return out


def _list(text, name):
    """(IDs, count) of kRemote<name> in combus_peer_links.h; IDs None for the nullptr form."""
    count = int(re.search(rf"kRemote{name}Count = (\d+)u;", text).group(1))
    m = re.search(rf"kRemote{name}s\[\] = \{{([^}}]*)\}};", text)
    if m is None:
        assert re.search(rf"\* kRemote{name}s = nullptr;", text), name
        return None, count
    return [s.strip().split("::")[1] for s in m.group(1).split(",")], count


# =============================================================================
# The field
# =============================================================================

@pytest.mark.parametrize("type_", ["analog", "digital"])
def test_an_input_must_be_at_rest_by_default(type_):
    assert _canon(_raw(type_=type_)).safe_at_init is True


@pytest.mark.parametrize("safe", [True, False])
def test_an_input_declares_it(safe):
    assert _canon(_raw(safe)).safe_at_init is safe


@pytest.mark.parametrize("safe", ["false", "no", 0, 1, None.__class__.__name__, [], {}])
def test_a_boolean_only(safe):
    with pytest.raises(ChannelValidationError, match="safeAtInit"):
        _canon(_raw(safe))


@pytest.mark.parametrize("kw", [
    dict(requires=None),                                         # BOARD, not created by HAS_REMOTE
    dict(requires=("HAS_FAILSAFE",)),
    dict(scope="SYSTEM", requires=("HAS_REMOTE",), direction="uplink"),
    dict(scope="BASE", requires=None, direction="downlink"),
], ids=["board_without_requires", "board_other_flag", "system", "base"])
@pytest.mark.parametrize("safe", [True, False])
def test_refused_off_an_input(kw, safe):
    """Even `true`: no dead field."""
    with pytest.raises(ChannelValidationError, match="safeAtInit"):
        _canon(_raw(safe, **kw))


# =============================================================================
# The generated list
# =============================================================================

def test_every_input_but_the_key_is_checked(tmp_path, dumper):
    """Every input at rest by default; the key is exempt in key.cb (pressed precisely to start)."""
    generate(dumper, _ctx(*MACHINE), tmp_path)
    text = (tmp_path / "combus_peer_links.h").read_text(encoding="utf-8")
    assert _list(text, "AnalogRestInput") == _list(text, "AnalogInput")
    digital_inputs, count = _list(text, "DigitalInput")
    assert "KEY_BTN" in digital_inputs and count == 16
    assert _list(text, "DigitalRestInput") == ([i for i in digital_inputs if i != "KEY_BTN"], 15)


def test_an_exempt_input_is_left_out(tmp_path, dumper):
    generate(_exempt(dumper, "HORN_BTN", "DUMP_STICK"), _ctx(*MACHINE), tmp_path)
    text = (tmp_path / "combus_peer_links.h").read_text(encoding="utf-8")
    assert _list(text, "DigitalRestInput") == (["BEACON_BTN", "CRUISE_DOWN_BTN", "CRUISE_TOGGLE_BTN", "CRUISE_UP_BTN",
                                                "DIRECT_DRIVE_BTN", "GEAR_DOWN_BTN", "GEAR_UP_BTN",
                                                "INDICATOR_LEFT_BTN", "INDICATOR_RIGHT_BTN",
                                                "LIGHT_DOWN_BTN", "LIGHT_SWITCH_BTN", "LIGHT_UP_BTN",
                                                "SUBGEAR_SET_BTN", "WORK_LIGHTS_BTN"], 14)
    assert _list(text, "AnalogRestInput") == (["BRAKE_STICK", "STEERING_STICK", "THROTTLE_STICK"], 3)
    assert _list(text, "DigitalInput")[1] == 16                    # still an input a source may write


def test_every_input_exempt_gives_an_empty_list(tmp_path, dumper):
    inputs = [c.id for c in dumper if c.scope == "BOARD" and "HAS_REMOTE" in c.requires]
    generate(_exempt(dumper, *inputs), _ctx(*MACHINE), tmp_path)
    text = (tmp_path / "combus_peer_links.h").read_text(encoding="utf-8")
    assert _list(text, "AnalogRestInput") == (None, 0) and _list(text, "DigitalRestInput") == (None, 0)


@pytest.mark.parametrize("flags", [("IS_MACHINE", TYPE), ("IS_REMOTE", TYPE)], ids=["no_has_remote", "remote"])
def test_no_list_off_the_board_that_acquires(tmp_path, dumper, flags):
    generate(dumper, _ctx(*flags), tmp_path)
    text = (tmp_path / "combus_peer_links.h").read_text(encoding="utf-8")
    assert _list(text, "AnalogRestInput") == (None, 0) and _list(text, "DigitalRestInput") == (None, 0)


# =============================================================================
# Out of the contracts
# =============================================================================

def _md5s(folder: Path):
    """Every MD5 array of the generated headers, by file."""
    return {p.name: re.findall(r"Md5\w*\[16\]\s*=\s*\{([^}]*)\}", p.read_text(encoding="utf-8"))
            for p in sorted(folder.glob("*.h"))}


@pytest.mark.parametrize("flags", [MACHINE, ("IS_REMOTE", TYPE)], ids=["machine", "remote"])
def test_the_field_is_out_of_every_md5(tmp_path, dumper, flags):
    generate(dumper, _ctx(*flags), tmp_path / "plain")
    generate(_exempt(dumper, "HORN_BTN", "THROTTLE_STICK"), _ctx(*flags), tmp_path / "exempt")
    plain, exempt = _md5s(tmp_path / "plain"), _md5s(tmp_path / "exempt")
    assert any(plain.values()), "no MD5 found: the test cannot bite"
    assert plain == exempt


def test_the_remote_does_not_carry_the_field(dumper):
    """On the remote, the input is a BASE channel: the field of the machine is left behind."""
    remote = {c.id: c for c in remote_channels(_exempt(dumper, "HORN_BTN"), "dumper_truck")}
    assert remote["HORN_BTN"].scope == "BASE"
    assert "safeAtInit" not in remote["HORN_BTN"].raw


# =============================================================================
# INPUTS_SAFE_INIT: the fact, published by the source manager
# =============================================================================

def _generated(folder: Path) -> str:
    return "\n".join(p.read_text(encoding="utf-8") for p in sorted(folder.glob("*")))


def test_the_fact_is_declared_on_the_board_that_acquires(dumper):
    """SYSTEM uplink under HAS_REMOTE, digital, false until the source manager writes it."""
    ch = next(c for c in dumper if c.id == "INPUTS_SAFE_INIT")
    assert (ch.type, ch.scope, set(ch.direction), ch.requires) == ("digital", "SYSTEM", {"uplink"},
                                                                  frozenset({"HAS_REMOTE"}))
    assert ch.value == "low"


def test_the_fact_is_not_an_input(tmp_path, dumper):
    """Never an input of the type: out of the lists, never sent by the remote."""
    generate(dumper, _ctx(*MACHINE), tmp_path)
    text = (tmp_path / "combus_peer_links.h").read_text(encoding="utf-8")
    assert "INPUTS_SAFE_INIT" in (tmp_path / "combus_ids.h").read_text(encoding="utf-8")
    assert "INPUTS_SAFE_INIT" not in text                          # no list, no row of the link of the remote


@pytest.mark.parametrize("flags", [("IS_MACHINE", TYPE), ("IS_REMOTE", TYPE)], ids=["no_has_remote", "remote"])
def test_no_fact_off_the_board_that_acquires(tmp_path, dumper, flags):
    generate(dumper, _ctx(*flags), tmp_path)
    assert "INPUTS_SAFE_INIT" not in _generated(tmp_path)
