"""combus_opt.h: one optional ID per model of the catalogue (optional.py).

Pinned here, on the real tree (the test types, the dumper truck):
  O1  a model the board has is its ID, with where it comes from: the `base:` of the type,
      one of its packs, a coupler of the node;
  O2  a model the board has not is std::nullopt; the test models are grouped apart;
  O3  the type of the model gives the type of the constant (analog, digital);
  O4  without a machine type, every model is absent, and the file is still written;
  O5  one line in the build log: the counts, the absent models that are not test models;
  O6  parse_picks: the origin of a model is its first place.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder import links as links_module  # noqa: E402
from scripts.combus_builder.flags import BuildContext  # noqa: E402
from scripts.combus_builder.generator import generate  # noqa: E402
from scripts.combus_builder.links import parse_picks  # noqa: E402

SRC = REPO_ROOT / "src"
M = "IS_MACHINE"
HITCH = "HAS_COUPLER_SOCKET_TEST_COUPLER"


def _ctx(*flags):
    return BuildContext(buildroot=SRC, defines=frozenset(flags), defines_with_value={},
                        cppdefines_source="override")


def _opt(tmp_path, channels, *flags) -> str:
    generate(channels, _ctx(*flags), tmp_path)
    return (tmp_path / "combus_opt.h").read_text(encoding="utf-8")


def _value(text: str, model: str) -> tuple[str, str, str]:
    """(type of the constant, its value, its comment) of one model in combus_opt.h."""
    m = re.search(rf"static constexpr std::optional<(\w+)> {model} = ([\w:]+);(?:   // (.*))?\n", text)
    assert m, f"{model} not in combus_opt.h"
    return m.group(1), m.group(2), m.group(3) or ""


def _section(text: str, title: str) -> str:
    """The lines of one group of combus_opt.h, up to the next blank line."""
    start = text.index(title)
    return text[start:text.index("\n\n", start)]


# =============================================================================
# O1: present, with its origin
# =============================================================================

def test_o1_a_present_model_is_its_id_with_its_origin(tmp_path):
    tractor = links_module.load_type_base_channels(SRC, "test_tractor")
    text = _opt(tmp_path, tractor, M, "MACHINE_TYPE_TEST_TRACTOR", HITCH)

    assert _value(text, "TEST_BRAKE_BUS")[1:] == ("AnalogComBusID::TEST_BRAKE_BUS", "base of test_tractor")
    # Not picked by the tractor: brought by its coupler (injected)
    assert _value(text, "TEST_AXLE_LOAD")[1:] == ("AnalogComBusID::TEST_AXLE_LOAD", "coupler test_coupler")


def test_o1_a_model_brought_by_a_pack_names_its_pack(tmp_path):
    dumper = links_module.load_type_base_channels(SRC, "dumper_truck")
    text = _opt(tmp_path, dumper, M, "MACHINE_TYPE_DUMPER_TRUCK")

    assert _value(text, "LIGHT_OFF")[1:] == ("DigitalComBusID::LIGHT_OFF", "pack light_core")
    assert _value(text, "BEACON_BUS")[1:] == ("DigitalComBusID::BEACON_BUS", "pack light_truck")
    # Named directly before the pack that also brings it: its first place
    assert _value(text, "BRAKE_BUS")[2] == "base of dumper_truck"


# =============================================================================
# O2 / O3: absent, the test models apart, the type of the constant
# =============================================================================

def test_o2_an_absent_model_is_nullopt_and_the_test_models_are_apart(tmp_path):
    tractor = links_module.load_type_base_channels(SRC, "test_tractor")
    text = _opt(tmp_path, tractor, M, "MACHINE_TYPE_TEST_TRACTOR", HITCH)

    assert _value(text, "LIGHTS_BUS")[1:] == ("std::nullopt", "")
    assert "LIGHTS_BUS" in _section(text, "// --- Absent (")
    # TEST_FOG: picked by test_lights only, a test model
    assert _value(text, "TEST_FOG")[1] == "std::nullopt"
    assert "TEST_FOG" in _section(text, "// --- Absent, test models (")
    assert "TEST_FOG" not in _section(text, "// --- Absent (")


def test_o3_the_constant_takes_the_type_of_the_model(tmp_path):
    dumper = links_module.load_type_base_channels(SRC, "dumper_truck")
    text = _opt(tmp_path, dumper, M, "MACHINE_TYPE_DUMPER_TRUCK")

    assert _value(text, "BEACON_MODE")[0] == "AnalogComBusID"
    assert _value(text, "LIGHT_OFF")[0] == "DigitalComBusID"
    assert _value(text, "TEST_FOG")[0] == "DigitalComBusID"


# =============================================================================
# O4: no machine type
# =============================================================================

def test_o4_without_a_machine_type_every_model_is_absent(tmp_path):
    text = _opt(tmp_path, [], M)

    assert "// --- Present (0)" in text
    assert _value(text, "LIGHTS_BUS")[1] == "std::nullopt"
    assert '#include "combus_ids.h"' in text and "#include <optional>" in text


# =============================================================================
# O5: the build log
# =============================================================================

def test_o5_one_line_in_the_build_log(tmp_path, capsys):
    tractor = links_module.load_type_base_channels(SRC, "test_tractor")
    text = _opt(tmp_path, tractor, M, "MACHINE_TYPE_TEST_TRACTOR", HITCH)
    out = [line for line in capsys.readouterr().out.splitlines() if line.startswith("[combus_builder] opt:")]

    assert len(out) == 1
    n_present = len(re.findall(r"= \w+ComBusID::", text))
    n_absent = text.count("= std::nullopt;")
    assert out[0].startswith(f"[combus_builder] opt: {n_present} present, {n_absent} absent (test models: ")
    assert "LIGHTS_BUS" in out[0] and "TEST_FOG" not in out[0]


# =============================================================================
# O6: the origin is the first place
# =============================================================================

def test_o6_the_origin_of_a_model_is_its_first_place():
    origins: dict[str, str] = {}
    entries = ["BRAKE_BUS", {"set": "light_13pin"}, {"set": "light_core"}]
    parse_picks(entries, Path("t.mtype"), buildroot=SRC, origins=origins)

    assert origins["BRAKE_BUS"] == ""                 # named directly, before the pack that brings it too
    assert origins["LIGHTS_BUS"] == "light_13pin"
    assert origins["LIGHT_OFF"] == "light_core"
