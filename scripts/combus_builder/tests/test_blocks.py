"""A block: code that holds a whole section of a chain, declared by a `@cbblock` fiche.

Rules (doc/WIP - ComBus processors.md, 5.9; doc/WIP - Traction.md):
  M1  The fiche names the function and the structures of the block (`cfg`, `state`, and its
      `io`), then the fields of the `io` it reads and writes.  No bus: the block works on any.
  M2  Each field is an `int32_t` of the `io` structure, listed once; the block writes a field.
  M3  The chain binds each field to a bus: `reads: { field: BUS, field: BUS@prev }` and
      `writes: { field: BUS }`, next to `block: <function>` and `cfg:`.
  M4  Every field of the fiche is bound, no other is, and one of the written buses is the
      `out` of the chain.
  M5  At a stage the chains run first, then the blocks: a block reads the buses the CHAINS of
      its stage write, never those of another block of its stage.  A chain never reads a bus
      a block writes at its stage.
  M6  A block has the same author rule as a chain: a bus has one author.
  M7  A block that replaces steps writes at least their side buses.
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
/// @cbblock traction_update  cfg=TractionCfg  state=TractionState  io=TractionIo
/// @reads   demand  speed  brake
/// @writes  wheels  rpm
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
/// @cbblock copy_update  io=CopyIo
/// @reads   in
/// @writes  out
struct CopyIo {
	int32_t in;
	int32_t out;
};
"""

TRACTION_READS = {"demand": "TRACTION_BUS", "speed": "TRACTION_BUS@prev", "brake": "BRAKE_BUS"}
TRACTION_WRITES = {"wheels": "TRACTION_BUS", "rpm": "ENGINE_RPM_BUS"}


def traction(**over):
    """The stage of a chain held by the traction block, with its buses bound."""
    return {"block": "traction_update", "cfg": {"massPct": 1}, "reads": dict(TRACTION_READS),
            "writes": dict(TRACTION_WRITES), **over}


def copy_block(**over):
    return {"block": "copy_update", "reads": {"in": "A_BUS"}, "writes": {"out": "B_BUS"}, **over}


def blocks_of(text):
    return parse_header(text, Path("m.h")).blocks


@pytest.fixture()
def sheet(tmp_path):
    p = tmp_path / "src" / "core/config/machines/t/blocks/traction.h"
    p.parent.mkdir(parents=True)
    p.write_text(TRACTION_H, encoding="utf-8")
    q = tmp_path / "src" / "core/config/machines/t/blocks/copy.h"
    q.write_text(COPY_H, encoding="utf-8")
    return load_headers([p, q]), tmp_path / "src"


def chain(name, out, *, simulation, processing=False, in_="THROTTLE_STICK", where=TYPE, file=None):
    doc = {"chain": name, "in": in_, "out": out, "simulation": simulation}
    if processing is not False:
        doc["processing"] = processing
    return parse_chain(doc, where / (file or f"{name}.cbchain"))


# --- M1 ---------------------------------------------------------------------

def test_m1_a_fiche_names_the_function_the_structures_and_the_fields():
    m = blocks_of(TRACTION_H)["traction_update"]
    assert (m.cfg, m.state, m.io, m.stateless) == ("TractionCfg", "TractionState", "TractionIo", False)
    assert m.reads == ("demand", "speed", "brake")
    assert m.writes == ("wheels", "rpm")


def test_m1_a_block_without_cfg_or_state_is_read():
    m = blocks_of(COPY_H)["copy_update"]
    assert (m.cfg, m.state) == (None, None)


def test_m1_the_fiche_may_sit_in_a_comment_block():
    text = """
/**
 * @brief A block.
 *
 * @cbblock m_update  io=MIo
 * @reads    x
 * @writes   y
 */
struct MIo {
	int32_t x;
	int32_t y;
};
"""
    m = blocks_of(text)["m_update"]
    assert m.reads == ("x",) and m.writes == ("y",)


def test_m1_a_block_without_an_io_is_refused():
    with pytest.raises(ProcSheetError, match="io"):
        blocks_of("/// @cbblock m_update  cfg=C\n/// @writes y\n")


def test_m1_a_bus_in_the_fiche_is_refused_the_chain_binds_them():
    with pytest.raises(ProcSheetError, match="bound in the chain"):
        blocks_of("/// @cbblock m_update  io=I\n/// @reads demand=TRACTION_BUS\n/// @writes y\n")


# --- M2 ---------------------------------------------------------------------

def _load(tmp_path, text):
    p = tmp_path / "m.h"
    p.write_text(text, encoding="utf-8")
    return load_headers([p])


def test_m2_a_field_that_is_not_in_the_io_is_refused(tmp_path):
    text = "/// @cbblock m_update  io=I\n/// @writes y\nstruct I {\n\tint32_t z;\n};\n"
    with pytest.raises(ProcSheetError, match="`y` is not a field"):
        _load(tmp_path, text)


def test_m2_a_field_must_be_an_int32(tmp_path):
    text = "/// @cbblock m_update  io=I\n/// @writes y\nstruct I {\n\tuint16_t y;\n};\n"
    with pytest.raises(ProcSheetError, match="int32_t"):
        _load(tmp_path, text)


def test_m2_a_field_is_listed_once(tmp_path):
    text = ("/// @cbblock m_update  io=I\n/// @reads y\n/// @writes y\n"
            "struct I {\n\tint32_t y;\n};\n")
    with pytest.raises(ProcSheetError, match="twice"):
        _load(tmp_path, text)


def test_m2_a_block_writes_a_field(tmp_path):
    text = "/// @cbblock m_update  io=I\n/// @reads y\nstruct I {\n\tint32_t y;\n};\n"
    with pytest.raises(ProcSheetError, match="writes no field"):
        _load(tmp_path, text)


def test_m2_the_io_structure_must_exist(tmp_path):
    with pytest.raises(ProcSheetError, match="NoSuchIo"):
        _load(tmp_path, "/// @cbblock m_update  io=NoSuchIo\n/// @writes y\n")


# --- M3 ---------------------------------------------------------------------

def test_m3_a_stage_binds_the_buses_of_its_block():
    c = chain("traction", "TRACTION_BUS", simulation=traction())
    s = c.sections["simulation"]
    assert s.block == "traction_update" and s.cfg == {"massPct": 1}
    assert s.reads == {"demand": ("TRACTION_BUS", False), "speed": ("TRACTION_BUS", True), "brake": ("BRAKE_BUS", False)}
    assert s.writes == {"wheels": "TRACTION_BUS", "rpm": "ENGINE_RPM_BUS"}


def test_m3_the_body_may_be_held_by_a_block_with_its_buses():
    c = parse_chain({"chain": "x", "in": "A_BUS", "out": "B_BUS", **copy_block()}, TYPE / "x.cbchain")
    assert c.sections["body"].block == "copy_update"
    assert c.sections["body"].reads == {"in": ("A_BUS", False)}


def test_m3_cfg_without_a_block_is_refused():
    with pytest.raises(ChainError, match="block"):
        parse_chain({"chain": "t", "in": "THROTTLE_STICK", "out": "TRACTION_BUS",
                     "simulation": {"cfg": {"x": 1}}}, TYPE / "t.cbchain")


@pytest.mark.parametrize("key", ["reads", "writes"])
def test_m3_a_binding_without_a_block_is_refused(key):
    with pytest.raises(ChainError, match="binds the buses of a `block`"):
        parse_chain({"chain": "t", "in": "A_BUS", "out": "B_BUS", "simulation": {key: {"x": "A_BUS"}}}, TYPE / "t.cbchain")


@pytest.mark.parametrize("key", ["reads", "writes"])
def test_m3_a_binding_is_a_mapping_field_to_bus(key):
    with pytest.raises(ChainError, match="mapping"):
        parse_chain({"chain": "t", "in": "A_BUS", "out": "B_BUS", "simulation": {"block": "b", key: ["A_BUS"]}}, TYPE / "t.cbchain")


def test_m3_a_bus_is_written_now_not_from_the_previous_loop():
    with pytest.raises(ChainError, match="@prev"):
        parse_chain({"chain": "t", "in": "A_BUS", "out": "B_BUS",
                     "simulation": {"block": "b", "writes": {"out": "B_BUS@prev"}}}, TYPE / "t.cbchain")


def test_m3_steps_and_a_block_in_the_same_stage_are_refused():
    with pytest.raises(ChainError, match="not both"):
        parse_chain({"chain": "t", "in": "A_BUS", "out": "B_BUS",
                     "simulation": {"block": "b", "steps": [{"name": "a", "fn": "cb_abs_fn"}]}}, TYPE / "t.cbchain")


def test_m3_the_name_of_a_block_is_an_identifier():
    with pytest.raises(ChainError, match="Traction Block"):
        parse_chain({"chain": "t", "in": "A_BUS", "out": "B_BUS", "simulation": {"block": "Traction Block"}}, TYPE / "t.cbchain")


def test_m3_the_header_of_a_block_has_its_bindings_state_and_reset(sheet):
    s, root = sheet
    c = chain("traction", "TRACTION_BUS", simulation=traction(cfg={"massPct": 100}))
    text = render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)
    assert "#include <core/config/machines/t/blocks/traction.h>" in text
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


def test_m3_the_same_block_works_on_other_buses(sheet):
    s, root = sheet
    c = chain("other", "B_BUS", in_="A_BUS", simulation=copy_block(reads={"in": "THROTTLE_STICK"}, writes={"out": "B_BUS"}))
    text = render_section(c, "simulation", "B_BUS", s, KINDS, root)
    assert "{ offsetof(CopyIo, in), AnalogComBusID::THROTTLE_STICK, false }," in text
    assert "{ offsetof(CopyIo, out), AnalogComBusID::B_BUS, false }," in text


def test_m3_a_block_without_cfg_or_state_passes_only_its_io(sheet):
    s, root = sheet
    c = chain("copy", "B_BUS", in_="A_BUS", simulation=copy_block())
    text = render_section(c, "simulation", "B_BUS", s, KINDS, root)
    assert "copy_update(*static_cast<CopyIo*>(io));" in text
    assert ".cfg        = nullptr," in text and ".state      = nullptr," in text


def test_m3_the_flags_guard_the_header_of_a_block(sheet):
    s, root = sheet
    c = chain("copy", "B_BUS", in_="A_BUS", simulation=copy_block(requires=["HAS_SIM_PROC"]))
    text = render_section(c, "simulation", "B_BUS", s, KINDS, root)
    assert "#if defined(HAS_SIM_PROC)" in text and text.rstrip().endswith("#endif")


def test_m3_an_unknown_block_is_refused_with_the_closest_name(sheet):
    s, root = sheet
    c = chain("traction", "TRACTION_BUS", simulation=traction(block="traction_updat"))
    with pytest.raises(ChainError, match="traction_update"):
        render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)


def test_m3_a_cfg_is_asked_when_the_block_has_one(sheet):
    s, root = sheet
    doc = traction()
    del doc["cfg"]
    c = chain("traction", "TRACTION_BUS", simulation=doc)
    with pytest.raises(ChainError, match="cfg"):
        render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)


def test_m3_a_cfg_is_refused_when_the_block_has_none(sheet):
    s, root = sheet
    c = chain("copy", "B_BUS", in_="A_BUS", simulation=copy_block(cfg={"x": 1}))
    with pytest.raises(ChainError, match="no configuration|has no configuration"):
        render_section(c, "simulation", "B_BUS", s, KINDS, root)


# --- M4 ---------------------------------------------------------------------

def test_m4_a_field_left_unbound_is_refused(sheet):
    s, root = sheet
    doc = traction()
    del doc["reads"]["brake"]
    c = chain("traction", "TRACTION_BUS", simulation=doc)
    with pytest.raises(ChainError, match="bind brake in `reads:`"):
        render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)
    with pytest.raises(ChainError, match="bind brake"):
        resolve_layers([c], ROOT, set(), s.blocks)


def test_m4_a_field_the_block_does_not_have_is_refused_with_the_closest_name(sheet):
    s, root = sheet
    doc = traction()
    doc["reads"]["demnad"] = "BRAKE_BUS"
    c = chain("traction", "TRACTION_BUS", simulation=doc)
    with pytest.raises(ChainError, match="binds 'demnad'.*demand"):
        render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)


def test_m4_a_field_may_not_be_bound_as_the_other_kind(sheet):
    s, root = sheet
    doc = traction()
    doc["writes"]["demand"] = "BRAKE_BUS"            # a field the block reads
    c = chain("traction", "TRACTION_BUS", simulation=doc)
    with pytest.raises(ChainError, match="`writes:` binds 'demand'"):
        render_section(c, "simulation", "TRACTION_BUS", s, KINDS, root)


def test_m4_one_written_bus_is_the_out_of_the_chain(sheet):
    s, root = sheet
    c = chain("copy", "A_BUS", in_="A_BUS", simulation=copy_block())              # writes B_BUS, the chain's out is A_BUS
    with pytest.raises(ChainError, match="A_BUS"):
        render_section(c, "simulation", "A_BUS", s, KINDS, root)
    with pytest.raises(ChainError, match="A_BUS"):
        resolve_layers([c], ROOT, set(), s.blocks)


def test_m4_a_bus_of_the_chain_must_exist_on_the_node(sheet):
    s, root = sheet
    c = chain("traction", "TRACTION_BUS", simulation=traction())
    with pytest.raises(ChainError, match="ENGINE_RPM_BUS"):
        render_section(c, "simulation", "TRACTION_BUS", s, {k: v for k, v in KINDS.items() if k != "ENGINE_RPM_BUS"}, root)


# --- M5 / M6 / M7: the layers -----------------------------------------------

def plain(name, out, *, in_=None, steps=None, stage="body"):
    doc = {"chain": name, "in": in_ or (name.upper() + "_STICK"), "out": out}
    if stage == "body":
        doc["steps"] = steps or []
    else:
        doc["body"] = "none"
        doc[stage] = {"steps": steps or []}
    return parse_chain(doc, TYPE / f"{name}.cbchain")


def resolve(*chains, blocks, flags=()):
    return resolve_layers(list(chains), ROOT, set(flags), blocks)


def test_m5_a_block_goes_to_its_stage_as_a_block(sheet):
    s, _root = sheet
    c = chain("traction", "TRACTION_BUS", simulation=traction())
    layers = resolve(c, blocks=s.blocks)
    assert [u.is_block for u in layers["simulation"]] == [True]
    assert layers["simulation"][0].block.fn == "traction_update"


def test_m5_a_block_reads_the_bus_a_chain_writes_at_its_stage(sheet):
    s, _root = sheet
    brake = plain("brake", "BRAKE_BUS", in_="BRAKE_STICK", stage="simulation")
    c = chain("traction", "TRACTION_BUS", simulation=traction())
    resolve(brake, c, blocks=s.blocks)


def test_m5_a_block_never_reads_the_bus_another_block_writes_at_its_stage(sheet):
    s, _root = sheet
    other = chain("brake", "BRAKE_BUS", in_="BRAKE_STICK", processing=False,
                  simulation={"block": "brake_update", "writes": {"out": "BRAKE_BUS"}})
    brake_m = parse_header("""
/// @cbblock brake_update  io=BrakeIo
/// @writes   out
struct BrakeIo {
	int32_t out;
};
""", Path("b.h")).blocks
    c = chain("traction", "TRACTION_BUS", simulation=traction())
    with pytest.raises(ChainError, match="block reads only"):
        resolve(other, c, blocks={**s.blocks, **brake_m})


def test_m5_a_chain_never_reads_the_bus_a_block_writes_at_its_stage(sheet):
    s, _root = sheet
    c = chain("traction", "TRACTION_BUS", processing=False, simulation=traction())
    reader = plain("reader", "A_BUS", steps=[{"name": "s", "fn": "cb_abs_fn", "in": "TRACTION_BUS"}], stage="simulation")
    with pytest.raises(ChainError, match="neighbour"):
        resolve(c, reader, blocks=s.blocks)


def test_m5_a_block_reads_a_bus_of_an_earlier_stage(sheet):
    s, _root = sheet
    brake = plain("brake", "BRAKE_BUS", in_="BRAKE_STICK")                      # body
    c = chain("traction", "TRACTION_BUS", simulation=traction())
    resolve(brake, c, blocks=s.blocks)


def test_m5_a_block_reads_a_bus_written_later_with_prev_only(sheet):
    s, _root = sheet
    late = plain("brake", "BRAKE_BUS", in_="BRAKE_STICK", stage="simulation")
    m = parse_header("""
/// @cbblock early_update  io=EarlyIo
/// @reads    b
/// @writes   out
struct EarlyIo {
	int32_t b;
	int32_t out;
};
""", Path("e.h")).blocks
    bound = {"block": "early_update", "reads": {"b": "BRAKE_BUS"}, "writes": {"out": "A_BUS"}}
    early = chain("early", "A_BUS", processing=bound, simulation=None, in_="A_BUS")
    with pytest.raises(ChainError, match="@prev"):
        resolve(late, early, blocks=m)
    bound["reads"]["b"] = "BRAKE_BUS@prev"
    resolve(late, chain("early", "A_BUS", processing=bound, simulation=None, in_="A_BUS"), blocks=m)


def test_m6_a_block_and_a_chain_never_write_the_same_bus(sheet):
    s, _root = sheet
    mine = chain("traction", "TRACTION_BUS", simulation=traction())
    thief = plain("thief", "ENGINE_RPM_BUS")
    with pytest.raises(ChainError, match="one author"):
        resolve(mine, thief, blocks=s.blocks)


def test_m6_an_unknown_block_is_refused(sheet):
    c = chain("traction", "TRACTION_BUS", simulation={"block": "nobody"})
    with pytest.raises(ChainError, match="nobody"):
        resolve(c, blocks={})


def test_m7_a_block_that_replaces_steps_writes_their_side_buses(sheet):
    s, _root = sheet
    base = parse_chain({"chain": "copy", "in": "A_BUS", "out": "B_BUS",
                        "simulation": {"steps": [{"name": "a", "fn": "cb_abs_fn", "out": "GEAR_BUS"}]}},
                       TYPE / "copy.cbchain")
    mine = chain("copy", "B_BUS", in_="A_BUS", processing=False, simulation=copy_block(), where=MACHINE)
    with pytest.raises(ChainError, match="GEAR_BUS"):
        resolve(base, mine, blocks=s.blocks)


def test_m7_a_block_may_replace_steps_that_write_nothing_else(sheet):
    s, _root = sheet
    base = parse_chain({"chain": "copy", "in": "A_BUS", "out": "B_BUS", "simulation": {"steps": []}},
                       TYPE / "copy.cbchain")
    mine = chain("copy", "B_BUS", in_="A_BUS", processing=False, simulation=copy_block(), where=MACHINE)
    assert resolve(base, mine, blocks=s.blocks)["simulation"][0].is_block


# --- the generated arrays ---------------------------------------------------

def test_the_arrays_keep_chains_and_blocks_apart(sheet):
    s, _root = sheet
    brake = plain("brake", "BRAKE_BUS", in_="BRAKE_STICK", stage="simulation")
    c = chain("traction", "TRACTION_BUS", simulation=traction())
    text = render_stages(resolve(brake, c, blocks=s.blocks))
    assert "static CbChain kSimulationChains[] = {\n\tkBrakeSimulationChain,\n};" in text
    assert "static CbBlock kSimulationBlocks[] = {\n\tkTractionSimulationChain,\n};" in text
    assert "kSimulationChainCount = 1u;" in text and "kSimulationBlockCount = 1u;" in text
    assert "static CbBlock* const kProcessingBlocks = nullptr;" in text


def test_the_reset_of_the_simulation_reaches_the_blocks(sheet):
    s, _root = sheet
    c = chain("traction", "TRACTION_BUS", simulation=traction())
    text = render_stages(resolve(c, blocks=s.blocks))
    sim = text[text.index("combus_simulation_reset"):text.index("combus_chains_reset")]
    assert "resetTractionSimulationChain();" in sim
