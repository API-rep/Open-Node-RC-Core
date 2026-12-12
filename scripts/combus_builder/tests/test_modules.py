"""A module: code that holds a whole section of a chain, declared by a `@cbmodule` fiche.

Rules (doc/WIP - ComBus processors.md, 5.9; doc/WIP - Traction module.md):
  M1  The fiche names the function and the structures of the module (`cfg`, `state`, and
      its `io`), then the buses it reads and writes: `field=BUS`, `field=BUS@prev`.
  M2  Each field is an `int32_t` of the `io` structure, bound once; the module writes a bus.
  M3  A chain section is held by `module: <function>` (and `cfg:` for its configuration);
      its header gives the bindings, the structures, the reset.
  M4  The module writes the `out` bus of its chain.
  M5  At a stage the chains run first, then the modules: a module reads the buses the CHAINS
      of its stage write, never those of another module of its stage.  A chain never reads a
      bus a module writes at its stage.
  M6  A module has the same author rule as a chain: a bus has one author.
  M7  A module that replaces steps writes at least their side buses.
"""

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.chain_layers import render_stages, resolve_layers
from scripts.combus_builder.chains import ChainError, parse_chain, render_section
from scripts.combus_builder.proc_sheet import ProcSheetError, load_headers, parse_header

ROOT = Path("/p/src")
TYPE = ROOT / "core/config/machines/t/chains"
MACHINE = ROOT / "machines/config/machines/m/chains"

KINDS = {"TRACTION_BUS": "analog", "BRAKE_BUS": "analog", "ENGINE_RPM_BUS": "analog", "GEAR_BUS": "analog",
         "THROTTLE_STICK": "analog", "A_BUS": "analog", "B_BUS": "analog"}

TRACTION_H = """
/// @cbmodule traction_update  cfg=TractionCfg  state=TractionState  io=TractionIo
/// @reads   demand=TRACTION_BUS  speed=TRACTION_BUS@prev  brake=BRAKE_BUS
/// @writes  wheels=TRACTION_BUS  rpm=ENGINE_RPM_BUS
struct TractionCfg {
	uint16_t massPct;
};
struct TractionState {
	bool started;
};
struct TractionIo {
	int32_t demand;
	int32_t speed;
	int32_t brake;
	int32_t wheels;
	int32_t rpm;
};
"""

COPY_H = """
/// @cbmodule copy_update  io=CopyIo
/// @reads   in=A_BUS
/// @writes  out=B_BUS
struct CopyIo {
	int32_t in;
	int32_t out;
};
"""


def modules_of(text):
    return parse_header(text, Path("m.h")).modules


@pytest.fixture()
def sheet(tmp_path):
    p = tmp_path / "src" / "core/config/machines/t/modules/traction.h"
    p.parent.mkdir(parents=True)
    p.write_text(TRACTION_H, encoding="utf-8")
    q = tmp_path / "src" / "core/config/machines/t/modules/copy.h"
    q.write_text(COPY_H, encoding="utf-8")
    return load_headers([p, q]), tmp_path / "src"


def chain(name, out, *, simulation, processing=None, in_="THROTTLE_STICK", where=TYPE, file=None):
    doc = {"chain": name, "in": in_, "out": out, "simulation": simulation}
    if processing is not False:
        doc["processing"] = processing
    return parse_chain(doc, where / (file or f"{name}.cbchain"))


# --- M1 ---------------------------------------------------------------------

def test_m1_a_fiche_names_the_function_the_structures_and_the_buses():
    m = modules_of(TRACTION_H)["traction_update"]
    assert (m.cfg, m.state, m.io, m.stateless) == ("TractionCfg", "TractionState", "TractionIo", False)
    assert m.reads == (("demand", "TRACTION_BUS", False), ("speed", "TRACTION_BUS", True), ("brake", "BRAKE_BUS", False))
    assert m.writes == (("wheels", "TRACTION_BUS"), ("rpm", "ENGINE_RPM_BUS"))


def test_m1_a_module_without_cfg_or_state_is_read():
    m = modules_of(COPY_H)["copy_update"]
    assert (m.cfg, m.state) == (None, None)


def test_m1_the_fiche_may_sit_in_a_comment_block():
    text = """
/**
 * @brief A module.
 *
 * @cbmodule m_update  io=MIo
 * @reads    x=A_BUS
 * @writes   y=B_BUS
 */
struct MIo {
	int32_t x;
	int32_t y;
};
"""
    m = modules_of(text)["m_update"]
    assert m.reads == (("x", "A_BUS", False),) and m.writes == (("y", "B_BUS"),)


def test_m1_a_module_without_an_io_is_refused():
    with pytest.raises(ProcSheetError, match="io"):
        modules_of("/// @cbmodule m_update  cfg=C\n/// @writes y=B_BUS\n")


def test_m1_a_binding_must_be_field_equal_bus():
    with pytest.raises(ProcSheetError, match="demand"):
        modules_of("/// @cbmodule m_update  io=I\n/// @reads demand\n/// @writes y=B_BUS\n")


def test_m1_a_bus_is_written_now_not_from_the_previous_loop():
    with pytest.raises(ProcSheetError, match="@prev"):
        modules_of("/// @cbmodule m_update  io=I\n/// @writes y=B_BUS@prev\n")


# --- M2 ---------------------------------------------------------------------

def _load(tmp_path, text):
    p = tmp_path / "m.h"
    p.write_text(text, encoding="utf-8")
    return load_headers([p])


def test_m2_a_field_that_is_not_in_the_io_is_refused(tmp_path):
    text = "/// @cbmodule m_update  io=I\n/// @writes y=B_BUS\nstruct I {\n\tint32_t z;\n};\n"
    with pytest.raises(ProcSheetError, match="`y` is not a field"):
        _load(tmp_path, text)


def test_m2_a_field_must_be_an_int32(tmp_path):
    text = "/// @cbmodule m_update  io=I\n/// @writes y=B_BUS\nstruct I {\n\tuint16_t y;\n};\n"
    with pytest.raises(ProcSheetError, match="int32_t"):
        _load(tmp_path, text)


def test_m2_a_field_is_bound_once(tmp_path):
    text = ("/// @cbmodule m_update  io=I\n/// @reads y=A_BUS\n/// @writes y=B_BUS\n"
            "struct I {\n\tint32_t y;\n};\n")
    with pytest.raises(ProcSheetError, match="twice"):
        _load(tmp_path, text)


def test_m2_a_module_writes_a_bus(tmp_path):
    text = "/// @cbmodule m_update  io=I\n/// @reads y=A_BUS\nstruct I {\n\tint32_t y;\n};\n"
    with pytest.raises(ProcSheetError, match="writes no bus"):
        _load(tmp_path, text)


def test_m2_the_io_structure_must_exist(tmp_path):
    with pytest.raises(ProcSheetError, match="NoSuchIo"):
        _load(tmp_path, "/// @cbmodule m_update  io=NoSuchIo\n/// @writes y=B_BUS\n")


# --- M3 / M4 ----------------------------------------------------------------

def test_m3_a_section_names_its_module_and_its_cfg():
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 100}})
    s = c.sections["simulation"]
    assert (s.module, s.cfg) == ("traction_update", {"massPct": 100})


def test_m3_cfg_without_a_module_is_refused():
    with pytest.raises(ChainError, match="module"):
        parse_chain({"chain": "t", "in": "THROTTLE_STICK", "out": "TRACTION_BUS",
                     "simulation": {"cfg": {"x": 1}}}, TYPE / "t.cbchain")


def test_m3_the_header_of_a_module_has_its_bindings_state_and_reset(sheet):
    s, root = sheet
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 100}})
    text = render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)
    assert "#include <core/config/machines/t/modules/traction.h>" in text
    assert "static constexpr TractionCfg kTractionSimulationCfg {" in text and ".massPct = 100u," in text
    assert "static TractionState gTractionSimulationState {};" in text
    assert "static TractionIo gTractionSimulationIo {};" in text
    assert "{ offsetof(TractionIo, demand), AnalogComBusID::TRACTION_BUS, false }," in text
    assert "{ offsetof(TractionIo, speed), AnalogComBusID::TRACTION_BUS, true }," in text
    assert "{ offsetof(TractionIo, rpm), AnalogComBusID::ENGINE_RPM_BUS, false }," in text
    assert "traction_update(*static_cast<const TractionCfg*>(cfg), *static_cast<TractionState*>(state), "\
           "*static_cast<TractionIo*>(io));" in text
    assert ".cfg        = &kTractionSimulationCfg," in text
    assert ".state      = &gTractionSimulationState," in text
    assert "gTractionSimulationState = {};" in text and "gTractionSimulationIo = {};" in text


def test_m3_a_module_without_cfg_or_state_passes_only_its_io(sheet):
    s, root = sheet
    c = chain("copy", "B_BUS", in_="A_BUS", simulation={"module": "copy_update"})
    text = render_section(c, "simulation", "B_BUS", s, KINDS, root)
    assert "copy_update(*static_cast<CopyIo*>(io));" in text
    assert ".cfg        = nullptr," in text and ".state      = nullptr," in text


def test_m3_the_flags_guard_the_header_of_a_module(sheet):
    s, root = sheet
    c = chain("copy", "B_BUS", in_="A_BUS", simulation={"requires": ["HAS_SIM_PROC"], "module": "copy_update"})
    text = render_section(c, "simulation", "B_BUS", s, KINDS, root)
    assert "#if defined(HAS_SIM_PROC)" in text and text.rstrip().endswith("#endif")


def test_m3_an_unknown_module_is_refused_with_the_closest_name(sheet):
    s, root = sheet
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_updat"})
    with pytest.raises(ChainError, match="traction_update"):
        render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)


def test_m3_a_cfg_is_asked_when_the_module_has_one(sheet):
    s, root = sheet
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update"})
    with pytest.raises(ChainError, match="cfg"):
        render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)


def test_m3_a_cfg_is_refused_when_the_module_has_none(sheet):
    s, root = sheet
    c = chain("copy", "B_BUS", in_="A_BUS", simulation={"module": "copy_update", "cfg": {"x": 1}})
    with pytest.raises(ChainError, match="no configuration|has no configuration"):
        render_section(c, "simulation", "B_BUS", s, KINDS, root)


def test_m4_the_module_writes_the_out_bus_of_its_chain(sheet):
    s, root = sheet
    c = chain("copy", "A_BUS", in_="A_BUS", simulation={"module": "copy_update"})
    with pytest.raises(ChainError, match="A_BUS"):
        render_section(c, "simulation", "A_BUS", s, KINDS, root)
    with pytest.raises(ChainError, match="A_BUS"):
        resolve_layers([c], ROOT, set(), s.modules)


def test_m4_a_bus_of_the_fiche_must_exist_on_the_node(sheet):
    s, root = sheet
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    with pytest.raises(ChainError, match="ENGINE_RPM_BUS"):
        render_section(c, "simulation", "TRACTION_BUS", s, {k: v for k, v in KINDS.items() if k != "ENGINE_RPM_BUS"}, root)


# --- M5 / M6 / M7: the layers -----------------------------------------------

def plain(name, out, *, in_=None, steps=None, stage="processing"):
    doc = {"chain": name, "in": in_ or (name.upper() + "_STICK"), "out": out}
    doc[stage] = {"steps": steps or []}
    return parse_chain(doc, TYPE / f"{name}.cbchain")


def resolve(*chains, modules, flags=()):
    return resolve_layers(list(chains), ROOT, set(flags), modules)


def test_m5_a_module_goes_to_its_stage_as_a_module(sheet):
    s, _root = sheet
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    layers = resolve(c, modules=s.modules)
    assert [u.is_module for u in layers["simulation"]] == [True]
    assert layers["simulation"][0].module.fn == "traction_update"


def test_m5_a_module_reads_the_bus_a_chain_writes_at_its_stage(sheet):
    s, _root = sheet
    brake = plain("brake", "BRAKE_BUS", in_="BRAKE_STICK", stage="simulation")
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    resolve(brake, c, modules=s.modules)


def test_m5_a_module_never_reads_the_bus_another_module_writes_at_its_stage(sheet):
    s, _root = sheet
    other = chain("brake", "BRAKE_BUS", in_="BRAKE_STICK", processing=False,
                  simulation={"module": "brake_update"})
    brake_m = parse_header("""
/// @cbmodule brake_update  io=BrakeIo
/// @writes   out=BRAKE_BUS
struct BrakeIo {
	int32_t out;
};
""", Path("b.h")).modules
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    with pytest.raises(ChainError, match="module reads only"):
        resolve(other, c, modules={**s.modules, **brake_m})


def test_m5_a_chain_never_reads_the_bus_a_module_writes_at_its_stage(sheet):
    s, _root = sheet
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    reader = plain("reader", "A_BUS", steps=[{"name": "s", "fn": "cb_abs_fn", "in": "TRACTION_BUS"}], stage="simulation")
    with pytest.raises(ChainError, match="neighbour"):
        resolve(c, reader, modules=s.modules)


def test_m5_a_module_reads_a_bus_of_an_earlier_stage(sheet):
    s, _root = sheet
    brake = plain("brake", "BRAKE_BUS", in_="BRAKE_STICK")                      # processing
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    resolve(brake, c, modules=s.modules)


def test_m5_a_module_reads_a_bus_written_later_with_prev_only(sheet):
    s, _root = sheet
    late = plain("brake", "BRAKE_BUS", in_="BRAKE_STICK", stage="simulation")
    m = parse_header("""
/// @cbmodule early_update  io=EarlyIo
/// @reads    b=BRAKE_BUS
/// @writes   out=A_BUS
struct EarlyIo {
	int32_t b;
	int32_t out;
};
""", Path("e.h")).modules
    early = chain("early", "A_BUS", processing={"steps": [], "module": "early_update"}, simulation=None, in_="A_BUS")
    with pytest.raises(ChainError, match="@prev"):
        resolve(late, early, modules=m)


def test_m6_a_module_and_a_chain_never_write_the_same_bus(sheet):
    s, _root = sheet
    mine = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    thief = plain("thief", "ENGINE_RPM_BUS")
    with pytest.raises(ChainError, match="one author"):
        resolve(mine, thief, modules=s.modules)


def test_m6_an_unknown_module_is_refused(sheet):
    c = chain("traction", "TRACTION_BUS", simulation={"module": "nobody"})
    with pytest.raises(ChainError, match="nobody"):
        resolve(c, modules={})


def test_m7_a_module_that_replaces_steps_writes_their_side_buses(sheet):
    s, _root = sheet
    base = parse_chain({"chain": "copy", "in": "A_BUS", "out": "B_BUS",
                        "simulation": {"steps": [{"name": "a", "fn": "cb_abs_fn", "out": "GEAR_BUS"}]}},
                       TYPE / "copy.cbchain")
    mine = chain("copy", "B_BUS", in_="A_BUS", processing=False, simulation={"module": "copy_update"}, where=MACHINE)
    with pytest.raises(ChainError, match="GEAR_BUS"):
        resolve(base, mine, modules=s.modules)


def test_m7_a_module_may_replace_steps_that_write_nothing_else(sheet):
    s, _root = sheet
    base = parse_chain({"chain": "copy", "in": "A_BUS", "out": "B_BUS", "simulation": {"steps": []}},
                       TYPE / "copy.cbchain")
    mine = chain("copy", "B_BUS", in_="A_BUS", processing=False, simulation={"module": "copy_update"}, where=MACHINE)
    assert resolve(base, mine, modules=s.modules)["simulation"][0].is_module


# --- the generated arrays ---------------------------------------------------

def test_the_arrays_keep_chains_and_modules_apart(sheet):
    s, _root = sheet
    brake = plain("brake", "BRAKE_BUS", in_="BRAKE_STICK", stage="simulation")
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    text = render_stages(resolve(brake, c, modules=s.modules))
    assert "static CbChain kSimulationChains[] = {\n\tkBrakeSimulationChain,\n};" in text
    assert "static CbModule kSimulationModules[] = {\n\tkTractionSimulationChain,\n};" in text
    assert "kSimulationChainCount = 1u;" in text and "kSimulationModuleCount = 1u;" in text
    assert "static CbModule* const kProcessingModules = nullptr;" in text


def test_the_reset_of_the_simulation_reaches_the_modules(sheet):
    s, _root = sheet
    c = chain("traction", "TRACTION_BUS", simulation={"module": "traction_update", "cfg": {"massPct": 1}})
    text = render_stages(resolve(c, modules=s.modules))
    sim = text[text.index("combus_simulation_reset"):text.index("combus_chains_reset")]
    assert "resetTractionSimulationChain();" in sim
