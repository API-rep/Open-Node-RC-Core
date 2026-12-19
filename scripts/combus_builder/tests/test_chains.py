"""A `.cbchain` file: one subsystem, written in YAML as ONE chain with sections, generated as C++.

Rules (doc/configuration/cbchain_syntax.md, src/core/system/combus/processors/chains.md):
  K1  A chain has a name, an `in`, an `out` and at least one section (`processing`,
      `simulation`); nothing else is accepted (`requires` aside).  Names are identifiers;
      step names are unique in the whole chain.
  K2  The input and the output of the chain, and the channels of a step, are channels
      that exist; the closest name is suggested.
  K3  A step names a processor of the sheets; the closest name is suggested.
  K4  The configuration of a step is written with the fields of its C++ structure
      (proc_sheet); it is required when the processor has one, refused when it has none.
  K5  A processor with a state gets its own state, one per step: never shared.
  K6  The generated header of a section is self-contained: includes, one configuration
      per step, the array of processors, the descriptor of the section.
  K7  The flags of `requires` (the chain's, then the section's) guard the whole content.
  K8  Two chains of the same name in a folder are refused.
  K9  The constants of the bus norm keep their name.
  K10 A section is a list of steps or a block, not both; a section without steps is a copy.
  K11 A step reads the bus of another chain (or an input) as it was at the end of the previous
      loop (the snapshot).  Its own thread is read now.
"""

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.chains import (ChainError, header_name, load_chains, parse_chain, render_section,
                                           symbol_base)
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

STEPS = [
    {"name": "brake_abs", "fn": "cb_abs_fn"},
    {"name": "brake_scale", "fn": "cb_scale_fn", "cfg": {"inMax": 32768, "outMax": 65535}},
]


@pytest.fixture()
def sheet(tmp_path):
    paths = []
    for rel, text in HEADERS.items():
        p = tmp_path / "src" / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
        paths.append(p)
    return load_headers(paths), tmp_path / "src"


def _doc(steps=STEPS, section_requires=("HAS_REMOTE", "HAS_INPUT_PROC"), **over):
    """A chain with its `processing` section; `over` replaces top-level keys."""
    section = {"requires": list(section_requires), "steps": steps}
    doc = {"chain": "brake_input", "in": "BRAKE_STICK", "out": "BRAKE_BUS", "processing": section}
    doc.update(over)
    return doc


def _chain(**over):
    return parse_chain(_doc(**over), Path("x.cbchain"))


def _render(sheet, stage="processing", in_name=None, **over):
    s, root = sheet
    chain = _chain(**over)
    return render_section(chain, stage, in_name or chain.in_ch, s, KINDS, root)


# --- K1 ---------------------------------------------------------------------

def test_k1_in_none_starts_the_chain_without_a_seed(sheet):
    text = _render(sheet, **{"in": "none"})
    assert ".inCh      = std::nullopt," in text


def test_k1_a_step_may_be_named_by_its_key():
    keyed = _chain(steps=[{"abs": {"fn": "cb_abs_fn"}}, {"scale": {"fn": "cb_scale_fn", "cfg": {"inMax": 1}}}])
    named = _chain(steps=[{"name": "abs", "fn": "cb_abs_fn"}, {"name": "scale", "fn": "cb_scale_fn", "cfg": {"inMax": 1}}])
    assert keyed.sections["processing"].steps == named.sections["processing"].steps


def test_k1_a_step_named_by_its_key_has_its_fields_in_a_mapping():
    with pytest.raises(ChainError, match="its fields are a mapping"):
        _chain(steps=[{"abs": "cb_abs_fn"}])


def test_k1_a_step_named_by_its_key_has_no_name_field():
    with pytest.raises(ChainError, match="the name is the key"):
        _chain(steps=[{"abs": {"name": "other", "fn": "cb_abs_fn"}}])


def test_k1_a_minimal_chain_is_read():
    c = _chain()
    assert c.name == "brake_input"
    assert [s.name for s in c.sections["processing"].steps] == ["brake_abs", "brake_scale"]
    assert c.sections["processing"].requires == ["HAS_REMOTE", "HAS_INPUT_PROC"]
    assert c.requires == []


@pytest.mark.parametrize("key", ["chain", "in", "out"])
def test_k1_a_missing_key_is_refused(key):
    doc = {k: v for k, v in _doc().items() if k != key}
    with pytest.raises(ChainError, match=key):
        parse_chain(doc, Path("x.cbchain"))


def test_k1_a_chain_without_a_stage_is_refused():
    doc = {"chain": "x", "in": "A", "out": "B", "body": "none"}
    with pytest.raises(ChainError, match="at least one stage"):
        parse_chain(doc, Path("x.cbchain"))


def test_k1_a_chain_with_nothing_but_its_name_in_and_out_is_a_copy():
    c = parse_chain({"chain": "x", "in": "A", "out": "B"}, Path("x.cbchain"))
    assert list(c.sections) == ["body"] and c.sections["body"].is_copy


def test_k1_an_unknown_key_of_the_chain_is_refused():
    with pytest.raises(ChainError, match="priority"):
        _chain(priority=3)


def test_k1_the_old_keys_are_refused():
    for key in ("stage", "level"):
        with pytest.raises(ChainError, match=key):
            _chain(**{key: "x"})


def test_k1_an_unknown_key_of_a_section_is_refused():
    with pytest.raises(ChainError, match="when"):
        _chain(processing={"when": "x"})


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


def test_k1_step_names_are_unique_across_the_sections():
    doc = _doc(steps=[{"name": "a", "fn": "cb_abs_fn"}])
    doc["simulation"] = {"steps": [{"name": "a", "fn": "cb_abs_fn"}]}
    with pytest.raises(ChainError, match="'a'"):
        parse_chain(doc, Path("x.cbchain"))


def test_k1_a_section_without_steps_is_a_plain_copy(sheet):
    text = _render(sheet, steps=[])
    assert ".procs     = nullptr," in text
    assert ".procCount = 0u," in text
    assert "kBrakeInputProcessingProcs" not in text


def test_k1_steps_must_be_a_list():
    with pytest.raises(ChainError, match="steps"):
        _chain(steps="none")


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


def test_k2_a_later_section_starts_from_the_output_of_the_chain(sheet):
    text = _render(sheet, stage="processing", in_name="BRAKE_BUS")
    assert ".inCh      = AnalogComBusID::BRAKE_BUS," in text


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
    assert "static CbBtnState gBrakeInputProcessingKeyOnState {};" in text
    assert "static CbBtnState gBrakeInputProcessingKeyOffState {};" in text
    assert ".state = &gBrakeInputProcessingKeyOnState" in text
    assert ".state = &gBrakeInputProcessingKeyOffState" in text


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
    assert "static constexpr CbScaleCfg kBrakeInputProcessingBrakeScaleCfg {" in text
    assert ".inMax = 32768u," in text
    assert ".outMax = 65535u," in text
    assert "static CbProc kBrakeInputProcessingProcs[] = {" in text
    assert '{ .name = "brake_abs",' in text
    assert ".fn    = cb_abs_fn," in text
    assert ".cfg   = &kBrakeInputProcessingBrakeScaleCfg," in text
    assert "static CbChain kBrakeInputProcessingChain = {" in text
    assert ".inCh      = AnalogComBusID::BRAKE_STICK," in text
    assert ".outCh     = AnalogComBusID::BRAKE_BUS," in text
    assert ".procCount = static_cast<uint8_t>(std::size(kBrakeInputProcessingProcs))," in text


def test_k6_the_steps_keep_their_order(sheet):
    text = _render(sheet)
    assert text.index('"brake_abs"') < text.index('"brake_scale"')


def test_k6_a_header_says_where_it_comes_from(sheet):
    assert "GENERATED" in _render(sheet)
    assert "x.cbchain" in _render(sheet)


def test_k6_a_section_has_its_own_symbols_and_header():
    c = _chain()
    assert symbol_base(c, "processing") == "BrakeInputProcessing"
    assert symbol_base(c, "simulation") == "BrakeInputSimulation"
    assert header_name(c, "simulation") == "combus_chain_brake_input_simulation.h"


def test_k7_the_flags_guard_the_whole_content(sheet):
    text = _render(sheet)
    assert "#if defined(HAS_REMOTE) && defined(HAS_INPUT_PROC)" in text
    assert text.rstrip().endswith("#endif")


def test_k7_the_flags_of_the_chain_come_before_those_of_the_section(sheet):
    text = _render(sheet, requires=["HAS_BOARD"])
    assert "#if defined(HAS_BOARD) && defined(HAS_REMOTE) && defined(HAS_INPUT_PROC)" in text


def test_k7_a_flag_written_twice_is_asked_once(sheet):
    text = _render(sheet, requires=["HAS_REMOTE"])
    assert "#if defined(HAS_REMOTE) && defined(HAS_INPUT_PROC)" in text


def test_k7_without_flags_there_is_no_guard(sheet):
    text = _render(sheet, section_requires=[])
    assert "#if defined" not in text


# --- K8 ---------------------------------------------------------------------

def test_k8_two_chains_of_the_same_name_are_refused(tmp_path):
    import yaml
    a = tmp_path / "a.cbchain"
    b = tmp_path / "b.cbchain"
    a.write_text(yaml.safe_dump(_doc()), encoding="utf-8")
    b.write_text(yaml.safe_dump(_doc()), encoding="utf-8")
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


# --- K10: sections ----------------------------------------------------------

def test_k10_a_section_written_alone_is_a_copy():
    doc = _doc()
    doc["processing"] = None
    c = parse_chain(doc, Path("x.cbchain"))
    assert c.sections["processing"].is_copy


def test_k10_the_body_and_the_two_stages_are_read():
    doc = _doc()
    doc["simulation"] = {"requires": ["HAS_SIM_PROC"], "steps": [{"name": "ramp", "fn": "cb_abs_fn"}]}
    c = parse_chain(doc, Path("x.cbchain"))
    assert list(c.sections) == ["body", "processing", "simulation"]
    assert c.sections["simulation"].requires == ["HAS_SIM_PROC"]


def test_k10_the_body_is_written_at_the_top_of_the_file():
    c = parse_chain({"chain": "x", "in": "A", "out": "B", "steps": [{"name": "a", "fn": "cb_abs_fn"}]},
                    Path("x.cbchain"))
    assert [s.name for s in c.sections["body"].steps] == ["a"]
    assert c.sections["body"].requires == []        # the flags of the chain guard it


def test_k10_a_block_may_hold_the_body():
    c = parse_chain({"chain": "x", "in": "A", "out": "B", "block": "m_update"}, Path("x.cbchain"))
    assert c.sections["body"].block == "m_update"


def test_k10_body_none_removes_the_body():
    c = parse_chain({"chain": "x", "in": "A", "out": "B", "body": "none", "simulation": {}}, Path("x.cbchain"))
    assert list(c.sections) == ["simulation"]


def test_k10_body_none_with_a_body_written_is_refused():
    with pytest.raises(ChainError, match="without a body"):
        parse_chain({"chain": "x", "in": "A", "out": "B", "body": "none", "steps": []}, Path("x.cbchain"))


def test_k10_body_is_only_written_none():
    with pytest.raises(ChainError, match="body: none"):
        parse_chain({"chain": "x", "in": "A", "out": "B", "body": {"steps": []}}, Path("x.cbchain"))


def test_k10_steps_and_a_block_in_the_same_section_are_refused():
    doc = _doc()
    doc["simulation"] = {"block": "traction", "steps": [{"name": "a", "fn": "cb_abs_fn"}]}
    with pytest.raises(ChainError, match="not both"):
        parse_chain(doc, Path("x.cbchain"))


def test_k10_a_block_is_read_but_not_generated_yet(sheet):
    doc = _doc()
    doc["simulation"] = {"block": "traction"}
    c = parse_chain(doc, Path("x.cbchain"))
    assert c.sections["simulation"].block == "traction"
    s, root = sheet
    with pytest.raises(ChainError, match="traction"):
        render_section(c, "simulation", "BRAKE_BUS", s, KINDS, root)


def test_k10_the_name_of_a_block_is_an_identifier():
    doc = _doc()
    doc["simulation"] = {"block": "Traction Block"}
    with pytest.raises(ChainError, match="Traction Block"):
        parse_chain(doc, Path("x.cbchain"))


# --- K11: the snapshot --------------------------------------------------------

def test_k11_a_step_reads_the_bus_of_another_chain_in_the_snapshot(sheet):
    steps = [{"name": "speed", "fn": "cb_abs_fn", "in": "KEY_ACTIVE"}]
    text = _render(sheet, steps=steps)
    assert ".inCh  = DigitalComBusID::KEY_ACTIVE," in text
    assert ".inPrev = true," in text


def test_k11_a_step_reads_its_own_bus_now(sheet):
    steps = [{"name": "speed", "fn": "cb_abs_fn", "in": "BRAKE_BUS"}]          # the `out` of the chain: its thread
    text = _render(sheet, steps=steps)
    assert ".inCh  = AnalogComBusID::BRAKE_BUS," in text
    assert "inPrev" not in text


def test_k11_a_step_reads_the_side_bus_its_chain_writes_now(sheet):
    steps = [{"name": "side", "fn": "cb_abs_fn", "out": "KEY_ACTIVE"}, {"name": "back", "fn": "cb_abs_fn", "in": "KEY_ACTIVE"}]
    assert "inPrev" not in _render(sheet, steps=steps)
