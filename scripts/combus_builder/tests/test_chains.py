"""A `.cbchain` file: one processing chain, written in YAML, generated as C++.

Rules (doc/WIP - ComBus processors.md, 5.2 and 5.5):
  K1  A chain has a name, an input, an output and steps; nothing else is accepted
      (`requires` and `stage` aside).  Names are identifiers; step names are unique.
  K2  The input and the output of the chain, and the channels of a step, are channels
      that exist; the closest name is suggested.
  K3  A step names a processor of the sheets; the closest name is suggested.
  K4  The configuration of a step is written with the fields of its C++ structure
      (proc_sheet); it is required when the processor has one, refused when it has none.
  K5  A processor with a state gets its own state, one per step: never shared.
  K6  The generated header is self-contained: includes, one configuration per step,
      the array of processors, the descriptor of the chain.
  K7  The flags of `requires` guard the whole content.
  K8  Two chains of the same name are refused.
"""

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.chains import (ChainError, load_chains, parse_chain, render_chain)
from scripts.combus_builder.proc_sheet import load_headers

SRC = REPO_ROOT / "src"

KINDS = {"BRAKE_STICK": "analog", "BRAKE_BUS": "analog", "KEY_BTN": "digital", "KEY_ACTIVE": "digital"}

HEADERS = {
    "core/system/combus/processors/math/cb_scale.h": """
/// @cbproc cb_scale_fn  cfg=CbScaleCfg  stateless
struct CbScaleCfg {
	uint16_t inMax;
	uint16_t outMax;
	uint16_t outMin = 0u;
};
""",
    "core/system/combus/processors/math/cb_abs.h": "/// @cbproc cb_abs_fn  stateless\n",
    "core/system/combus/processors/input/cb_btn.h": """
/// @cbproc cb_btn_push_fn  cfg=CbBtnCfg  state=CbBtnState
struct CbBtnCfg {
	uint16_t bound;
	uint16_t holdMs;
};
struct CbBtnState {
	bool prev;
};
""",
}

CHAIN = {
    "chain": "brake_input",
    "requires": ["HAS_REMOTE", "HAS_INPUT_PROC"],
    "in": "BRAKE_STICK",
    "out": "BRAKE_BUS",
    "steps": [
        {"name": "brake_abs", "fn": "cb_abs_fn"},
        {"name": "brake_scale", "fn": "cb_scale_fn", "cfg": {"inMax": 32768, "outMax": 65535}},
    ],
}


@pytest.fixture()
def sheet(tmp_path):
    paths = []
    for rel, text in HEADERS.items():
        p = tmp_path / "src" / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
        paths.append(p)
    return load_headers(paths), tmp_path / "src"


def _chain(**over):
    doc = {**CHAIN, **over}
    return parse_chain(doc, Path("x.cbchain"))


def _render(sheet, **over):
    s, root = sheet
    return render_chain(_chain(**over), s, KINDS, root)


# --- K1 ---------------------------------------------------------------------

def test_k1_a_minimal_chain_is_read():
    c = _chain()
    assert c.name == "brake_input"
    assert [s.name for s in c.steps] == ["brake_abs", "brake_scale"]
    assert c.requires == ["HAS_REMOTE", "HAS_INPUT_PROC"]


@pytest.mark.parametrize("key", ["chain", "in", "out", "steps"])
def test_k1_a_missing_key_is_refused(key):
    doc = {k: v for k, v in CHAIN.items() if k != key}
    with pytest.raises(ChainError, match=key):
        parse_chain(doc, Path("x.cbchain"))


def test_k1_an_unknown_key_of_the_chain_is_refused():
    with pytest.raises(ChainError, match="priority"):
        _chain(priority=3)


def test_k1_an_unknown_key_of_a_step_is_refused():
    steps = [{"name": "a", "fn": "cb_abs_fn", "when": "x"}]
    with pytest.raises(ChainError, match="when"):
        _chain(steps=steps)


def test_k1_the_name_of_the_chain_is_an_identifier():
    with pytest.raises(ChainError, match="Brake Input"):
        _chain(chain="Brake Input")


def test_k1_step_names_are_unique():
    steps = [{"name": "a", "fn": "cb_abs_fn"}, {"name": "a", "fn": "cb_abs_fn"}]
    with pytest.raises(ChainError, match="'a'"):
        _chain(steps=steps)


def test_k1_a_chain_without_steps_is_a_plain_copy(sheet):
    text = _render(sheet, steps=[])
    assert ".procs     = nullptr," in text
    assert ".procCount = 0u," in text
    assert "CbProc kBrakeInputProcs" not in text


def test_k1_steps_must_be_a_list():
    with pytest.raises(ChainError, match="steps"):
        _chain(steps="none")


def test_k1_the_stage_key_is_accepted():
    assert _chain(stage="input").name == "brake_input"


# --- K2 ---------------------------------------------------------------------

def test_k2_an_unknown_input_is_refused_with_the_closest_name(sheet):
    with pytest.raises(ChainError, match="BRAKE_STICK"):
        _render(sheet, **{"in": "BRAKE_STIK"})


def test_k2_an_unknown_output_is_refused(sheet):
    with pytest.raises(ChainError, match="NOPE_BUS"):
        _render(sheet, out="NOPE_BUS")


def test_k2_an_unknown_channel_of_a_step_is_refused(sheet):
    steps = [{"name": "a", "fn": "cb_abs_fn", "in": "NOPE"}]
    with pytest.raises(ChainError, match="NOPE"):
        _render(sheet, steps=steps)


def test_k2_a_channel_of_a_step_uses_its_own_kind(sheet):
    steps = [{"name": "a", "fn": "cb_abs_fn", "in": "KEY_BTN", "out": "BRAKE_BUS"}]
    text = _render(sheet, steps=steps)
    assert ".inCh  = DigitalComBusID::KEY_BTN," in text
    assert ".outCh = AnalogComBusID::BRAKE_BUS," in text


# --- K3 / K4 ----------------------------------------------------------------

def test_k3_an_unknown_processor_is_refused_with_the_closest_name(sheet):
    steps = [{"name": "a", "fn": "cb_abz_fn"}]
    with pytest.raises(ChainError, match="cb_abs_fn"):
        _render(sheet, steps=steps)


def test_k4_a_processor_with_a_config_structure_needs_a_config(sheet):
    steps = [{"name": "a", "fn": "cb_scale_fn"}]
    with pytest.raises(ChainError, match="cfg"):
        _render(sheet, steps=steps)


def test_k4_a_processor_without_a_config_refuses_one(sheet):
    steps = [{"name": "a", "fn": "cb_abs_fn", "cfg": {"x": 1}}]
    with pytest.raises(ChainError, match="no configuration"):
        _render(sheet, steps=steps)


def test_k4_a_field_error_names_the_step(sheet):
    steps = [{"name": "my_scale", "fn": "cb_scale_fn", "cfg": {"inMax": 1, "outMax": 99999}}]
    with pytest.raises(ChainError, match="my_scale"):
        _render(sheet, steps=steps)


def test_k4_an_unknown_field_is_refused(sheet):
    steps = [{"name": "my_scale", "fn": "cb_scale_fn", "cfg": {"inMax": 1, "outMaxx": 9}}]
    with pytest.raises(ChainError, match="outMax"):
        _render(sheet, steps=steps)


# --- K5 ---------------------------------------------------------------------

def test_k5_each_step_with_a_state_has_its_own(sheet):
    steps = [{"name": "key_on", "fn": "cb_btn_push_fn", "cfg": {"bound": 1, "holdMs": 0}},
             {"name": "key_off", "fn": "cb_btn_push_fn", "cfg": {"bound": 0, "holdMs": 3000}}]
    text = _render(sheet, steps=steps)
    assert "static CbBtnState gBrakeInputKeyOnState {};" in text
    assert "static CbBtnState gBrakeInputKeyOffState {};" in text
    assert ".state = &gBrakeInputKeyOnState" in text
    assert ".state = &gBrakeInputKeyOffState" in text


def test_k5_a_stateless_step_has_no_state(sheet):
    text = _render(sheet)
    assert "State" not in text.replace("CbBtnState", "")


# --- K6 / K7 ----------------------------------------------------------------

def test_k6_the_header_is_self_contained_and_complete(sheet):
    text = _render(sheet)
    assert "#pragma once" in text
    assert "#include <core/system/combus/processors/math/cb_scale.h>" in text
    assert "#include <core/system/combus/processors/math/cb_abs.h>" in text
    assert "#include <combus.h>" in text
    assert "static constexpr CbScaleCfg kBrakeInputBrakeScaleCfg {" in text
    assert ".inMax = 32768u," in text
    assert ".outMax = 65535u," in text
    assert "static CbProc kBrakeInputProcs[] = {" in text
    assert '{ .name = "brake_abs",' in text
    assert ".fn    = cb_abs_fn," in text
    assert ".cfg   = &kBrakeInputBrakeScaleCfg," in text
    assert "static CbChain kBrakeInputChain = {" in text
    assert ".inCh      = AnalogComBusID::BRAKE_STICK," in text
    assert ".outCh     = AnalogComBusID::BRAKE_BUS," in text
    assert ".procCount = static_cast<uint8_t>(std::size(kBrakeInputProcs))," in text


def test_k6_the_steps_keep_their_order(sheet):
    text = _render(sheet)
    assert text.index('"brake_abs"') < text.index('"brake_scale"')


def test_k6_a_header_says_where_it_comes_from(sheet):
    assert "GENERATED" in _render(sheet)
    assert "x.cbchain" in _render(sheet)


def test_k7_the_flags_guard_the_whole_content(sheet):
    text = _render(sheet)
    assert "#if defined(HAS_REMOTE) && defined(HAS_INPUT_PROC)" in text
    assert text.rstrip().endswith("#endif")


def test_k7_without_flags_there_is_no_guard(sheet):
    text = _render(sheet, requires=[])
    assert "#if defined" not in text


# --- K8 ---------------------------------------------------------------------

def test_k8_two_chains_of_the_same_name_are_refused(tmp_path):
    import yaml
    a = tmp_path / "a.cbchain"
    b = tmp_path / "b.cbchain"
    a.write_text(yaml.safe_dump(CHAIN), encoding="utf-8")
    b.write_text(yaml.safe_dump(CHAIN), encoding="utf-8")
    with pytest.raises(ChainError, match="brake_input"):
        load_chains([a, b])


def test_k6_a_header_used_by_two_steps_is_included_once(sheet):
    steps = [{"name": "key_on", "fn": "cb_btn_push_fn", "cfg": {"bound": 1, "holdMs": 0}},
             {"name": "key_off", "fn": "cb_btn_push_fn", "cfg": {"bound": 0, "holdMs": 3000}}]
    text = _render(sheet, steps=steps)
    assert text.count("#include <core/system/combus/processors/input/cb_btn.h>") == 1


# --- K9: the constants of the norm ------------------------------------------

def test_k9_a_constant_of_the_norm_keeps_its_name_and_its_header_is_included(sheet):
    steps = [{"name": "brake_scale", "fn": "cb_scale_fn", "cfg": {"inMax": "CbusSide", "outMax": "CbusMaxVal"}}]
    text = _render(sheet, steps=steps)
    assert ".inMax = CbusSide," in text
    assert ".outMax = CbusMaxVal," in text
    assert "#include <core/system/combus/combus_res.h>" in text


def test_k9_without_a_constant_the_norm_header_is_not_included(sheet):
    assert "combus_res.h" not in _render(sheet)
