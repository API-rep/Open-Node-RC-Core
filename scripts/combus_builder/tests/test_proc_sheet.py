"""The sheet of a processor: its config structure, read from its header.

Rules (doc/WIP - ComBus processors.md, 5.3 and 5.5):
  S1  A header declares its processors with `/// @cbproc <fn> cfg=<Struct> state=<Struct>
      [stateless]`; the structures are read from the same header.
  S2  A field is an integer, a bool, an enumeration or `std::optional` of those.  A
      pointer, or any other type, is not writable in a configuration: it stays in C++.
  S3  The YAML key is the name of the field.  An unknown field is refused, with the
      closest name.
  S4  A field without a default must be written, an `optional` included (`null` = empty).
      A default is opaque: a field that is not written keeps the default of the C++.
  S5  An integer is within the range of its type, or of its `@range lo..hi`; a `@range`
      outside the type is refused when the header is read.
  S6  An enumeration is given by the name of one of its values, read in the header that
      defines it; an unknown value is refused, the allowed ones listed.
  S7  The configuration is constant: what another processor changes while it runs lives in
      a RAM copy of the same configuration (`dynCfg`), never in the structure itself.
  S8  The initialiser follows the declaration order of the fields (a C++ rule).
  S9  The sheet is tried on the real processors of the repository.
"""

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.proc_sheet import (ProcSheetError, load_headers, parse_header, render_cfg)

PROC_DIR = REPO_ROOT / "src" / "core" / "system" / "combus" / "processors"

HEADER = """
/// @cbproc cb_x_fn  cfg=XCfg  state=XState
/// @cbproc cb_y_fn  cfg=XCfg  state=XState  stateless

enum class Mode : uint8_t { ON_PRESS = 0, ON_RELEASE };

struct XCfg {
	uint16_t bound;                         ///< Target.  @range 0..1000
	uint16_t holdMs = 0u;                   ///< Hold.
	Mode     trigger = Mode::ON_PRESS;      ///< Trigger.
	bool     claim;                         ///< Claim.
	std::optional<Mode> only;               ///< Only in this mode.
	std::optional<Mode> from = std::nullopt;
	int16_t  live = 0;                      ///< A modifier.
	const XCfg* link;                       ///< A pointer.
};

struct XState {
	bool prev;
};
"""


def _write(tmp_path, text, name="x.h"):
    p = tmp_path / name
    p.write_text(text, encoding="utf-8")
    return p


def _sheet(tmp_path, text=HEADER):
    return load_headers([_write(tmp_path, text)])


# --- S1 ---------------------------------------------------------------------

def test_s1_the_processors_of_a_header_are_read(tmp_path):
    sheet = _sheet(tmp_path)
    assert set(sheet.procs) == {"cb_x_fn", "cb_y_fn"}
    assert sheet.procs["cb_x_fn"].cfg == "XCfg"
    assert sheet.procs["cb_x_fn"].state == "XState"
    assert sheet.procs["cb_x_fn"].stateless is False
    assert sheet.procs["cb_y_fn"].stateless is True


def test_s1_the_structures_and_enumerations_are_read(tmp_path):
    sheet = _sheet(tmp_path)
    assert [f.name for f in sheet.structs["XCfg"]][:3] == ["bound", "holdMs", "trigger"]
    assert sheet.enums["Mode"] == ["ON_PRESS", "ON_RELEASE"]


def test_s1_a_processor_naming_a_structure_that_does_not_exist_is_refused(tmp_path):
    bad = HEADER.replace("cfg=XCfg  state=XState\n/// @cbproc cb_y_fn", "cfg=NopeCfg  state=XState\n/// @cbproc cb_y_fn", 1)
    with pytest.raises(ProcSheetError, match="NopeCfg"):
        _sheet(tmp_path, bad)


def test_s1_the_same_processor_in_two_headers_is_refused(tmp_path):
    a = _write(tmp_path, HEADER, "a.h")
    b = _write(tmp_path, HEADER, "b.h")
    with pytest.raises(ProcSheetError, match="cb_x_fn"):
        load_headers([a, b])


# --- S2 / S3 / S4 -----------------------------------------------------------

def test_s2_the_fields_have_a_kind(tmp_path):
    sheet = _sheet(tmp_path)
    kinds = {f.name: f.kind for f in sheet.structs["XCfg"]}
    assert kinds["bound"] == "int"
    assert kinds["claim"] == "bool"
    assert kinds["trigger"] == "enum"
    assert kinds["only"] == "optional"
    assert kinds["link"] == "unsupported"


def test_s2_an_unsupported_field_cannot_be_written(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="link"):
        render_cfg(sheet, "XCfg", {"bound": 1, "claim": True, "only": None, "link": 3}, where="step")


def test_s3_an_unknown_field_is_refused_with_the_closest_name(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="holdMs"):
        render_cfg(sheet, "XCfg", {"bound": 1, "claim": True, "only": None, "holdms": 5}, where="step")


def test_s4_a_field_without_a_default_must_be_written(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="claim"):
        render_cfg(sheet, "XCfg", {"bound": 1, "only": None}, where="step")


def test_s4_an_optional_without_a_default_must_be_written_too(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="only"):
        render_cfg(sheet, "XCfg", {"bound": 1, "claim": True}, where="step")


def test_s4_a_field_with_a_default_that_is_not_written_is_left_to_the_cpp(tmp_path):
    sheet = _sheet(tmp_path)
    text = render_cfg(sheet, "XCfg", {"bound": 1, "claim": True, "only": None}, where="step")
    assert "holdMs" not in text
    assert "trigger" not in text
    assert "from" not in text


# --- S5 ---------------------------------------------------------------------

def test_s5_an_integer_outside_its_range_is_refused_with_the_bound(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="0..1000"):
        render_cfg(sheet, "XCfg", {"bound": 1001, "claim": True, "only": None}, where="step")


def test_s5_an_integer_outside_its_type_is_refused(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="65535"):
        render_cfg(sheet, "XCfg", {"bound": 5, "claim": True, "only": None, "holdMs": 70000}, where="step")


def test_s5_a_range_outside_its_type_is_refused_when_the_header_is_read(tmp_path):
    bad = HEADER.replace("@range 0..1000", "@range 0..70000")
    with pytest.raises(ProcSheetError, match="range"):
        _sheet(tmp_path, bad)


def test_s5_a_bool_is_not_an_integer(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="bound"):
        render_cfg(sheet, "XCfg", {"bound": True, "claim": True, "only": None}, where="step")


def test_s5_an_integer_is_not_a_bool(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="claim"):
        render_cfg(sheet, "XCfg", {"bound": 1, "claim": 1, "only": None}, where="step")


# --- S6 ---------------------------------------------------------------------

def test_s6_an_unknown_enumeration_value_lists_the_allowed_ones(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="ON_PRESS") as exc:
        render_cfg(sheet, "XCfg", {"bound": 1, "claim": True, "only": None, "trigger": "Mode::ON_HOLD"}, where="step")
    assert "ON_RELEASE" in str(exc.value)


def test_s6_an_enumeration_of_another_header_is_read_there(tmp_path):
    enums = _write(tmp_path, "enum class RunLevel : int8_t { IDLE = 0, STARTING = 1, SHUTDOWN = 6 };", "defs.h")
    host = _write(tmp_path, "/// @cbproc cb_r_fn cfg=RCfg\nstruct RCfg {\n\tstd::optional<RunLevel> high;\n};\n", "r.h")
    sheet = load_headers([enums, host])
    text = render_cfg(sheet, "RCfg", {"high": "RunLevel::STARTING"}, where="step")
    assert "RunLevel::STARTING" in text
    with pytest.raises(ProcSheetError, match="SHUTDOWN"):
        render_cfg(sheet, "RCfg", {"high": "RunLevel::RUNNING"}, where="step")


def test_s6_a_bare_enumeration_value_is_refused_with_the_prefixed_form(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match=r"write `Mode::ON_PRESS`"):
        render_cfg(sheet, "XCfg", {"bound": 1, "claim": True, "only": None, "trigger": "ON_PRESS"}, where="step")


def test_s6_the_value_of_another_enumeration_is_refused(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="is not a value of Mode"):
        render_cfg(sheet, "XCfg", {"bound": 1, "claim": True, "only": None, "trigger": "Other::ON_PRESS"}, where="step")


def test_s6_an_integer_field_takes_the_number_of_an_enumeration_value(tmp_path):
    enums = _write(tmp_path, "enum class RunLevel : int8_t { NOT_YET_SET = -1, IDLE = 0, STARTING, SHUTDOWN = 6 };", "defs.h")
    host = _write(tmp_path, "/// @cbproc cb_t_fn cfg=TCfg\nstruct TCfg {\n\tint32_t to;\n\tstd::optional<int32_t> from;\n\tuint8_t small;\n};\n", "t.h")
    sheet = load_headers([enums, host])
    assert sheet.enum_values["RunLevel"] == {"NOT_YET_SET": -1, "IDLE": 0, "STARTING": 1, "SHUTDOWN": 6}
    text = render_cfg(sheet, "TCfg", {"to": "RunLevel::SHUTDOWN", "from": "RunLevel::IDLE", "small": "RunLevel::STARTING"},
                      where="step")
    assert ".to = static_cast<int32_t>(RunLevel::SHUTDOWN)," in text
    assert ".from = static_cast<int32_t>(RunLevel::IDLE)," in text
    with pytest.raises(ProcSheetError, match="outside"):
        render_cfg(sheet, "TCfg", {"to": 0, "from": None, "small": "RunLevel::NOT_YET_SET"}, where="step")
    with pytest.raises(ProcSheetError, match="not a value of RunLevel"):
        render_cfg(sheet, "TCfg", {"to": "RunLevel::RESET", "from": None, "small": 0}, where="step")
    with pytest.raises(ProcSheetError, match="not an enumeration"):
        render_cfg(sheet, "TCfg", {"to": "Runlevel::IDLE", "from": None, "small": 0}, where="step")


# --- S7 / S8 ----------------------------------------------------------------

def test_s7_a_modifier_field_has_its_initial_value_written_like_any_other(tmp_path):
    sheet = _sheet(tmp_path)
    text = render_cfg(sheet, "XCfg", {"bound": 1, "claim": True, "only": None, "live": -5}, where="step")
    assert ".live = -5," in text


def test_s8_the_initialiser_follows_the_declaration_order(tmp_path):
    sheet = _sheet(tmp_path)
    text = render_cfg(sheet, "XCfg", {"only": "Mode::ON_RELEASE", "claim": True, "bound": 7, "trigger": "Mode::ON_RELEASE"}, where="step")
    order = [text.index(n) for n in (".bound", ".trigger", ".claim", ".only")]
    assert order == sorted(order)
    assert ".bound = 7u" in text
    assert ".claim = true" in text
    assert ".trigger = Mode::ON_RELEASE" in text
    assert ".only = Mode::ON_RELEASE" in text


def test_s8_an_empty_optional_is_nullopt_and_a_signed_integer_has_no_suffix(tmp_path):
    hdr = "/// @cbproc cb_s_fn cfg=SCfg\nstruct SCfg {\n\tint16_t a;\n\tstd::optional<uint16_t> b;\n};\n"
    sheet = _sheet(tmp_path, hdr)
    text = render_cfg(sheet, "SCfg", {"a": -3, "b": None}, where="step")
    assert ".a = -3," in text
    assert ".b = std::nullopt," in text


# --- S9: the real processors ------------------------------------------------

REAL = {
    "CbBtnCfg":          {"bound": 3, "holdMs": 500, "trigger": "CbBtnTrigger::ON_RELEASE"},
    "CbDelayCfg":        {"delayMs": 500, "whileZeroOnly": True},
    "CbRunlevelCfg":     {"high": "RunLevel::STARTING", "low": None, "claim": True},
    "CbRunlevelHoldCfg": {"hold": "RunLevel::SHUTDOWN"},
    "CbTimeoutCfg":      {"timeoutMs": 1000, "to": "RunLevel::SLEEPING", "from": "RunLevel::IDLE"},
    "CbBypassCfg":       {"forceValue": 1},
    "CbScaleCfg":        {"inMax": 32767, "outMax": 1000},
    "CbCenterCfg":       {},
    "CbDirCfg":          {},
}


@pytest.fixture(scope="module")
def real_sheet():
    headers = sorted(PROC_DIR.rglob("*.h")) + [REPO_ROOT / "include" / "defs" / "machines_defs.h"]
    return load_headers(headers)


@pytest.mark.parametrize("struct,values", sorted(REAL.items()))
def test_s9_the_real_structures_are_read_and_written(real_sheet, struct, values):
    assert struct in real_sheet.structs
    render_cfg(real_sheet, struct, values, where="real")


def test_s9_every_processor_function_of_the_repository_has_its_sheet(real_sheet):
    assert {"cb_btn_push_fn", "cb_delay_fn", "cb_scale_fn", "cb_sym_ramp_fn"} <= set(real_sheet.procs)


def test_s9_a_pointer_field_of_a_real_config_is_unsupported(real_sheet):
    kinds = {f.name: f.kind for f in real_sheet.structs["GearProcCfg"]}
    assert kinds["profile"] == "unsupported"                  # a pointer to a table cannot be written in a chain


# --- S10: the constants of the norm -----------------------------------------
#
#   S10  An integer field may be written with the NAME of a constant of the bus norm
#        (CbusMinVal, CbusNeutral, CbusSide, CbusMaxVal).  The name is emitted as it is
#        (the C++ keeps its derivation from `combus_t`); the builder checks its value
#        against the range of the field.

def test_s10_a_constant_of_the_norm_is_emitted_by_its_name(tmp_path):
    sheet = _sheet(tmp_path)
    text = render_cfg(sheet, "XCfg", {"bound": 1, "holdMs": "CbusSide", "claim": True, "only": None}, where="step")
    assert ".holdMs = CbusSide," in text


def test_s10_a_constant_outside_the_range_of_the_field_is_refused(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="0..1000"):
        render_cfg(sheet, "XCfg", {"bound": "CbusMaxVal", "claim": True, "only": None}, where="step")


def test_s10_an_unknown_constant_is_refused_with_the_closest_name(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="CbusSide"):
        render_cfg(sheet, "XCfg", {"bound": "CbusSyde", "claim": True, "only": None, "holdMs": 1}, where="step")


def test_s10_a_constant_is_for_an_integer_only(tmp_path):
    sheet = _sheet(tmp_path)
    with pytest.raises(ProcSheetError, match="claim"):
        render_cfg(sheet, "XCfg", {"bound": 1, "claim": "CbusSide", "only": None}, where="step")


def test_s10_the_values_of_the_constants(tmp_path):
    from scripts.combus_builder.proc_sheet import BUS_CONSTANTS
    assert BUS_CONSTANTS == {"CbusMinVal": 0, "CbusNeutral": 32767, "CbusSide": 32768, "CbusMaxVal": 65535}


def test_s10_the_sheet_says_which_constants_a_configuration_uses(tmp_path):
    from scripts.combus_builder.proc_sheet import constants_used
    assert constants_used("\t.bound = CbusSide,\n\t.holdMs = 5u,") == ["CbusSide"]
    assert constants_used("\t.bound = 7u,") == []
