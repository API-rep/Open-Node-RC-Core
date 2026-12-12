"""The stack of the chains: two stages, who wins, who writes, who reads what.

Rules validated by the owner (doc/WIP - ComBus processors.md, 5.9):
  L1  A chain has a section per stage: `processing` (every level) and `simulation`
      (the `sim` level).  The first section of a chain reads `in`; the next ones read `out`.
  L2  The identity of a piece is (name, stage).  The same one may be written again closer
      to the machine: core, then machine type, then machine.  The closest wins, section by
      section; twice at the same place is refused.
  L3  A replacement keeps the `in` and the `out`, and writes at least the side buses of
      the section it replaces.
  L4  A bus has one author: a chain, which may write it at every stage.
  L5  A chain reads, as they are at its point of the stack, the inputs, the buses of the
      earlier stages and its own; never the bus a neighbour writes at the same stage.
  L6  `in: BUS@prev` reads the end of the previous loop: any bus is allowed.
  L7  A chain, or a section, whose flags are not all defined does not exist.
  L8  A section that copies a bus onto itself is not run.
"""

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.chain_layers import render_stages, resolve_layers
from scripts.combus_builder.chains import ChainError, parse_chain

ROOT = Path("/p/src")
CORE = ROOT / "core/config/combus/chains"
TYPE = ROOT / "core/config/machines/t/chains"
MACHINE = ROOT / "machines/config/machines/m/chains"

NONE = object()          # a section that is not written


def step(name, out=None, in_=None):
    s = {"name": name, "fn": "cb_abs_fn"}
    if out:
        s["out"] = out
    if in_:
        s["in"] = in_
    return s


def chain(name, out, *, where=TYPE, in_=None, processing=None, simulation=NONE, requires=None, file=None):
    """A chain; `processing` / `simulation`: None = a copy, a list = steps, NONE = not written."""
    doc = {"chain": name, "in": in_ or (name.upper() + "_STICK"), "out": out}
    if requires:
        doc["requires"] = requires
    for stage, value in (("processing", processing), ("simulation", simulation)):
        if value is NONE:
            continue
        doc[stage] = None if value is None else {"steps": value}
    return parse_chain(doc, where / (file or f"{name}.cbchain"))


def names(units):
    return [u.chain.name for u in units]


def resolve(*chains, flags=()):
    return resolve_layers(list(chains), ROOT, set(flags))


# --- L1 ---------------------------------------------------------------------

def test_l1_the_sections_go_to_their_stage():
    layers = resolve(chain("steering", "STEERING_BUS", simulation=[step("ramp")]), chain("dump", "DUMP_BUS"))
    assert names(layers["processing"]) == ["dump", "steering"]
    assert names(layers["simulation"]) == ["steering"]


def test_l1_the_first_section_reads_in_the_next_one_reads_out():
    layers = resolve(chain("steering", "STEERING_BUS", simulation=[step("ramp")]))
    assert layers["processing"][0].in_name == "STEERING_STICK"
    assert layers["simulation"][0].in_name == "STEERING_BUS"


def test_l1_a_chain_of_simulation_only_reads_in():
    layers = resolve(chain("gear", "GEAR_CTRL", processing=NONE, simulation=[step("fsm")]))
    assert layers["processing"] == []
    assert layers["simulation"][0].in_name == "GEAR_STICK"


def test_l1_the_first_stage_does_not_depend_on_the_flags():
    """The chain starts at `processing` even on a board that only has its simulation."""
    a_sim_only = parse_chain({"chain": "steering", "in": "STEERING_STICK", "out": "STEERING_BUS",
                              "processing": {"requires": ["HAS_REMOTE"]},
                              "simulation": {"steps": [step("ramp")]}}, TYPE / "steering.cbchain")
    layers = resolve(a_sim_only)
    assert layers["simulation"][0].in_name == "STEERING_BUS"


# --- L2 ---------------------------------------------------------------------

def test_l2_the_closest_section_wins():
    core = chain("steering", "STEERING_BUS", where=CORE, simulation=[step("slow")])
    machine = chain("steering", "STEERING_BUS", where=MACHINE, simulation=[step("fast")])
    layers = resolve(core, machine)
    assert layers["simulation"][0].chain is machine
    assert layers["processing"][0].chain is machine       # it also writes a processing section (a copy)


def test_l2_a_machine_may_write_one_section_only():
    base = chain("traction", "TRACTION_BUS", where=TYPE, in_="THROTTLE_STICK", simulation=[step("inertia")])
    mine = chain("traction", "TRACTION_BUS", where=MACHINE, in_="THROTTLE_STICK", processing=NONE,
                 simulation=[step("gearbox")])
    layers = resolve(base, mine)
    assert layers["processing"][0].chain is base          # the type keeps its processing section
    assert layers["simulation"][0].chain is mine
    assert layers["simulation"][0].in_name == "TRACTION_BUS"   # still the second section of the chain


def test_l2_a_machine_may_add_a_section_the_type_does_not_have():
    base = chain("dump", "DUMP_BUS", simulation=NONE)
    mine = chain("dump", "DUMP_BUS", where=MACHINE, processing=NONE, simulation=[step("ramp")])
    layers = resolve(base, mine)
    assert names(layers["simulation"]) == ["dump"] and layers["simulation"][0].chain is mine


def test_l2_the_same_piece_twice_at_the_same_place_is_refused():
    a = chain("steering", "STEERING_BUS", file="a.cbchain")
    b = chain("steering", "STEERING_BUS", file="b.cbchain")
    with pytest.raises(ChainError, match="twice"):
        resolve(a, b)


def test_l2_a_chain_outside_the_known_places_is_refused():
    with pytest.raises(ChainError, match="lives in"):
        resolve(chain("steering", "STEERING_BUS", where=ROOT / "elsewhere"))


# --- L3 ---------------------------------------------------------------------

def test_l3_a_replacement_keeps_the_in_and_the_out():
    base = chain("steering", "STEERING_BUS", where=CORE)
    other = chain("steering", "OTHER_BUS", where=MACHINE)
    with pytest.raises(ChainError, match="keeps the in and out"):
        resolve(base, other)


def test_l3_a_replacement_writes_at_least_the_side_buses_it_replaces():
    base = chain("traction", "TRACTION_BUS", simulation=[step("gears", out="GEAR_BUS")])
    poor = chain("traction", "TRACTION_BUS", where=MACHINE, in_="TRACTION_STICK", simulation=[step("gears")])
    with pytest.raises(ChainError, match="GEAR_BUS"):
        resolve(base, poor)


def test_l3_a_replacement_may_write_more():
    base = chain("traction", "TRACTION_BUS", simulation=[step("a")])
    rich = chain("traction", "TRACTION_BUS", where=MACHINE, simulation=[step("a", out="ENGINE_RPM_BUS")])
    assert resolve(base, rich)["simulation"][0].chain is rich


# --- L4 ---------------------------------------------------------------------

def test_l4_a_chain_writes_its_bus_at_every_stage():
    resolve(chain("steering", "STEERING_BUS", simulation=[step("ramp")]))


def test_l4_two_chains_never_write_the_same_bus():
    with pytest.raises(ChainError, match="one author"):
        resolve(chain("a", "SHARED_BUS"), chain("b", "SHARED_BUS"))


def test_l4_a_side_output_has_the_same_author_rule():
    with pytest.raises(ChainError, match="one author"):
        resolve(chain("a", "A_BUS", processing=[step("s", out="SIDE_BUS")]),
                chain("b", "B_BUS", processing=[step("t", out="SIDE_BUS")]))


def test_l4_a_chain_may_write_a_side_bus_at_both_stages():
    resolve(chain("a", "A_BUS", processing=[step("s", out="SIDE_BUS")], simulation=[step("t", out="SIDE_BUS")]))


# --- L5 ---------------------------------------------------------------------

def test_l5_a_chain_never_reads_the_bus_a_neighbour_writes_at_its_stage():
    a = chain("a", "A_BUS")
    b = chain("b", "B_BUS", processing=[step("s", in_="A_BUS")])
    with pytest.raises(ChainError, match="neighbour"):
        resolve(a, b)


def test_l5_a_chain_may_read_the_bus_of_an_earlier_stage():
    a = chain("a", "A_BUS")
    b = chain("b", "B_BUS", processing=NONE, simulation=[step("s", in_="A_BUS")])
    resolve(a, b)


def test_l5_a_chain_may_not_read_a_bus_a_neighbour_writes_again_at_its_stage():
    a = chain("a", "A_BUS", simulation=[step("t")])
    b = chain("b", "B_BUS", processing=NONE, simulation=[step("s", in_="A_BUS")])
    with pytest.raises(ChainError, match="neighbour"):
        resolve(a, b)


def test_l5_a_chain_reads_its_own_bus():
    resolve(chain("sim_switch", "SIM_ENABLE_CTRL", in_="SIM_ENABLE_CTRL", processing=[step("toggle", in_="SIM_ENABLE_CTRL")]))


def test_l5_an_input_nobody_writes_is_free():
    resolve(chain("brake", "BRAKE_BUS", processing=[step("s", in_="THROTTLE_STICK")]))


def test_l5_a_bus_written_at_a_later_stage_is_read_with_prev():
    a = chain("a", "A_BUS", processing=NONE, simulation=[step("t")])
    b = chain("b", "B_BUS", processing=[step("s", in_="A_BUS")])
    with pytest.raises(ChainError, match="@prev"):
        resolve(a, b)


# --- L6 ---------------------------------------------------------------------

def test_l6_the_previous_loop_may_read_any_bus():
    a = chain("a", "A_BUS", processing=NONE, simulation=[step("t")])
    b = chain("b", "B_BUS", processing=[step("s", in_="A_BUS@prev")])
    resolve(a, b)


def test_l6_the_previous_loop_may_read_the_bus_of_a_neighbour_of_the_same_stage():
    a = chain("a", "A_BUS")
    b = chain("b", "B_BUS", processing=[step("s", in_="A_BUS@prev")])
    resolve(a, b)


# --- L7 ---------------------------------------------------------------------

def test_l7_a_chain_without_all_its_flags_does_not_exist():
    base = chain("steering", "STEERING_BUS", where=CORE)
    mine = chain("steering", "OTHER_BUS", where=MACHINE, requires=["HAS_X"])      # would be refused if it existed
    assert resolve(base, mine)["processing"][0].chain is base
    with pytest.raises(ChainError, match="keeps the in and out"):
        resolve(base, mine, flags=["HAS_X"])


def test_l7_a_section_without_all_its_flags_does_not_run():
    doc = {"chain": "steering", "in": "S_STICK", "out": "STEERING_BUS",
           "processing": {"requires": ["HAS_REMOTE"]},
           "simulation": {"requires": ["HAS_SIM_PROC"], "steps": [step("ramp")]}}
    c = parse_chain(doc, TYPE / "steering.cbchain")
    assert resolve(c, flags=["HAS_REMOTE"])["simulation"] == []
    assert names(resolve(c, flags=["HAS_REMOTE", "HAS_SIM_PROC"])["simulation"]) == ["steering"]
    assert resolve(c, flags=["HAS_SIM_PROC"])["processing"] == []


# --- L8 ---------------------------------------------------------------------

def test_l8_a_copy_of_a_bus_onto_itself_is_not_run():
    layers = resolve(chain("steering", "STEERING_BUS", simulation=None))
    assert layers["simulation"] == []


def test_l8_a_copy_from_another_bus_is_run():
    layers = resolve(chain("gear", "GEAR_CTRL", processing=NONE, simulation=None))
    assert names(layers["simulation"]) == ["gear"]


# --- the generated array ----------------------------------------------------

def test_the_generated_arrays_list_each_stage():
    layers = resolve(chain("steering", "STEERING_BUS", simulation=[step("ramp")]), chain("dump", "DUMP_BUS"))
    text = render_stages(layers)
    assert "#include <combus_chain_steering_processing.h>" in text
    assert "#include <combus_chain_steering_simulation.h>" in text
    assert "static CbChain kProcessingChains[] = {\n\tkDumpProcessingChain,\n\tkSteeringProcessingChain,\n};" in text
    assert "static CbChain kSimulationChains[] = {\n\tkSteeringSimulationChain,\n};" in text
    assert "kProcessingChainCount = 2u;" in text
    assert "kSimulationChainCount = 1u;" in text


def test_a_stage_without_a_section_gives_an_empty_array():
    text = render_stages(resolve(chain("dump", "DUMP_BUS")))
    assert "static CbChain* const kSimulationChains = nullptr;" in text
    assert "kSimulationChainCount = 0u;" in text


def test_the_reset_of_the_simulation_touches_the_simulation_sections_only():
    text = render_stages(resolve(chain("steering", "STEERING_BUS", simulation=[step("ramp")])))
    sim = text[text.index("combus_simulation_reset"):text.index("combus_chains_reset")]
    assert "resetSteeringSimulationChain();" in sim
    assert "resetSteeringProcessingChain" not in sim


def test_the_reset_of_the_chains_touches_every_section():
    text = render_stages(resolve(chain("steering", "STEERING_BUS", simulation=[step("ramp")])))
    everything = text[text.index("combus_chains_reset"):]
    assert "resetSteeringProcessingChain();" in everything
    assert "resetSteeringSimulationChain();" in everything


def test_no_chain_gives_empty_arrays():
    text = render_stages({})
    assert "kProcessingChainCount = 0u;" in text and "kSimulationChainCount = 0u;" in text
