"""The stack of the chains: three stages, who wins, who writes, who reads what.

Rules validated by the owner (src/core/system/combus/processors/chains.md):
  L1  A chain has a body (every level: it is the `minimal` chain), then `processing` and
      `simulation` (the `sim` level only).  The first stage of a chain reads `in`; the next
      ones read `out`.
  L2  The identity of a piece is (name, stage).  The same one may be written again closer
      to the machine: core, then machine type, then machine.  The closest wins, stage by
      stage; twice at the same place is refused.
  L3  A replacement keeps the `in` and the `out`, and writes at least the side buses of
      the stage it replaces.
  L4  A bus has one author: a chain, which may write it at every stage.
  L5  The thread of a chain (its `in`, its `out`, the side buses it writes) is its own and is
      read now.  Any other bus (another chain's, or an input) is read as it was at the end of
      the previous loop: the order of the chains never matters, nothing is refused for it.
  L6  The `in` of a chain is an input or its own bus, not the bus another chain writes.
  L7  A chain, or a stage, whose flags are not all defined does not exist.
  L8  A stage that copies a bus onto itself is not run.
  L10 A chain of a module of the core lives in core/system/modules/: the most generic place,
      replaced by any closer one, unless it is protected.
  L11 `protected:` says what a replacement may change: `none` (the default) everything,
      `chain` locks the chain (the configurations stay editable), `config` locks the configurations
      (the chain stays editable), `full` locks everything.
  L9  A step (a contributor) may add its own flags: it is left out when they are not all
      defined.  The outer `requires` is always stronger: a chain or a section without all its
      flags has no step, whatever the flags of the steps.
"""

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.chain_layers import render_stages, resolve_layers
from scripts.combus_builder.chains import ChainError, own_buses, parse_chain

ROOT = Path("/p/src")
CORE = ROOT / "core/config/combus/chains"
MODULE = ROOT / "core/system/modules/m"
TYPE = ROOT / "core/config/machines/t/chains"
MACHINE = ROOT / "machines/config/machines/m/chains"

NONE = object()          # a stage that is not written


def step(name, out=None, in_=None, requires=None, cfg=None):
    s = {"name": name, "fn": "cb_abs_fn"}
    if cfg is not None:
        s["cfg"] = cfg
    if requires:
        s["requires"] = requires
    if out:
        s["out"] = out
    if in_:
        s["in"] = in_
    return s


def chain(name, out, *, where=TYPE, in_=None, body=None, processing=NONE, simulation=NONE, requires=None, file=None,
          protected=None):
    """A chain.  `body`: None = a copy, a list = steps, NONE = `body: none`.
    `processing` / `simulation`: None = a copy, a list = steps, NONE = not written."""
    doc = {"chain": name, "in": in_ or (name.upper() + "_STICK"), "out": out}
    if protected is not None:
        doc["protected"] = protected
    if requires:
        doc["requires"] = requires
    if body is NONE:
        doc["body"] = "none"
    elif body:
        doc["steps"] = body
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

def test_l1_the_stages_go_to_their_place():
    layers = resolve(chain("steering", "STEERING_BUS", simulation=[step("ramp")]), chain("dump", "DUMP_BUS"))
    assert names(layers["body"]) == ["dump", "steering"]
    assert names(layers["simulation"]) == ["steering"]
    assert layers["processing"] == []


def test_l1_the_first_stage_reads_in_the_next_ones_read_out():
    layers = resolve(chain("traction", "TRACTION_BUS", in_="THROTTLE_STICK", body=[step("sign", out="DIRECTION_BUS")],
                           processing=[step("hold")], simulation=[step("inertia")]))
    assert layers["body"][0].in_name == "THROTTLE_STICK"
    assert layers["processing"][0].in_name == "TRACTION_BUS"
    assert layers["simulation"][0].in_name == "TRACTION_BUS"


def test_l1_a_chain_without_a_body_starts_at_its_first_stage():
    layers = resolve(chain("gear", "GEAR_CTRL", body=NONE, simulation=[step("fsm")]))
    assert layers["body"] == []
    assert layers["simulation"][0].in_name == "GEAR_STICK"


def test_l1_the_first_stage_does_not_depend_on_the_flags():
    """The body is the first stage of the chain even on a board where it does not run."""
    c = parse_chain({"chain": "steering", "in": "S_STICK", "out": "STEERING_BUS", "requires": ["HAS_REMOTE"],
                     "simulation": {"requires": ["HAS_SIM_PROC"], "steps": [step("ramp")]}}, TYPE / "steering.cbchain")
    assert resolve(c, flags=["HAS_REMOTE", "HAS_SIM_PROC"])["simulation"][0].in_name == "STEERING_BUS"


def test_l1_the_body_has_the_flags_of_the_chain_the_stages_add_theirs():
    c = parse_chain({"chain": "steering", "in": "S_STICK", "out": "STEERING_BUS", "requires": ["HAS_REMOTE"],
                     "simulation": {"requires": ["HAS_SIM_PROC"], "steps": [step("ramp")]}}, TYPE / "steering.cbchain")
    assert names(resolve(c, flags=["HAS_REMOTE"])["body"]) == ["steering"]
    assert resolve(c, flags=["HAS_REMOTE"])["simulation"] == []
    assert resolve(c, flags=["HAS_SIM_PROC"])["body"] == []           # the chain needs HAS_REMOTE for all of it
    assert resolve(c, flags=["HAS_SIM_PROC"])["simulation"] == []


# --- L2 ---------------------------------------------------------------------

def test_l2_the_closest_stage_wins():
    core = chain("steering", "STEERING_BUS", where=CORE, simulation=[step("slow")])
    machine = chain("steering", "STEERING_BUS", where=MACHINE, simulation=[step("fast")])
    layers = resolve(core, machine)
    assert layers["simulation"][0].chain is machine
    assert layers["body"][0].chain is machine        # the body, a copy, is written by both: the closest wins


def test_l2_a_machine_may_write_one_stage_only():
    base = chain("traction", "TRACTION_BUS", where=TYPE, in_="THROTTLE_STICK", simulation=[step("inertia")])
    mine = chain("traction", "TRACTION_BUS", where=MACHINE, in_="THROTTLE_STICK", body=NONE,
                 simulation=[step("gearbox")])
    layers = resolve(base, mine)
    assert layers["body"][0].chain is base                 # the type keeps its body
    assert layers["simulation"][0].chain is mine
    assert layers["simulation"][0].in_name == "TRACTION_BUS"   # still a later stage of the chain


def test_l2_a_machine_may_add_a_stage_the_type_does_not_have():
    base = chain("dump", "DUMP_BUS")
    mine = chain("dump", "DUMP_BUS", where=MACHINE, body=NONE, simulation=[step("ramp")])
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
    resolve(chain("steering", "STEERING_BUS", processing=[step("a")], simulation=[step("ramp")]))


def test_l4_two_chains_never_write_the_same_bus():
    with pytest.raises(ChainError, match="one author"):
        resolve(chain("a", "SHARED_BUS"), chain("b", "SHARED_BUS"))


def test_l4_a_side_output_has_the_same_author_rule():
    with pytest.raises(ChainError, match="one author"):
        resolve(chain("a", "A_BUS", body=[step("s", out="SIDE_BUS")]),
                chain("b", "B_BUS", body=[step("t", out="SIDE_BUS")]))


def test_l4_a_chain_may_write_a_side_bus_at_several_stages():
    resolve(chain("a", "A_BUS", body=[step("s", out="SIDE_BUS")], processing=[step("t", out="SIDE_BUS")]))


# --- L5 ---------------------------------------------------------------------

def test_l5_the_thread_of_a_chain_is_its_in_its_out_and_its_side_buses():
    c = chain("a", "A_BUS", in_="A_STICK", body=[step("s", out="SIDE_BUS")], processing=[step("t", out="OTHER_SIDE")])
    assert own_buses(c) == {"A_STICK", "A_BUS", "SIDE_BUS", "OTHER_SIDE"}


def test_l5_nothing_is_refused_for_the_order_of_the_chains():
    a = chain("a", "A_BUS")
    b = chain("b", "B_BUS", body=[step("s", in_="A_BUS")])                               # same stage
    resolve(a, b)
    c = chain("c", "C_BUS", body=NONE, simulation=[step("s", in_="D_BUS")])               # written at a later stage
    d = chain("d", "D_BUS", body=NONE, simulation=[step("t")])
    resolve(c, d)
    resolve(chain("e", "E_BUS", body=[step("s", in_="F_BUS")]), chain("f", "F_BUS", body=NONE, simulation=[step("t")]))


def test_l5_a_chain_reads_its_own_bus():
    resolve(chain("sim_switch", "SIM_ENABLE_CTRL", in_="SIM_ENABLE_CTRL",
                  body=[step("toggle", in_="SIM_ENABLE_CTRL")]))


def test_l5_an_input_nobody_writes_is_free():
    resolve(chain("brake", "BRAKE_BUS", body=[step("s", in_="THROTTLE_STICK")]))


# --- L6 ---------------------------------------------------------------------

def test_l6_the_in_of_a_chain_is_not_the_bus_another_chain_writes():
    a = chain("a", "A_BUS")
    b = chain("b", "B_BUS", in_="A_BUS")
    with pytest.raises(ChainError, match="`in: A_BUS`"):
        resolve(a, b)


def test_l6_the_in_of_a_chain_may_be_its_own_bus_or_an_input():
    resolve(chain("a", "A_BUS", in_="A_BUS"))
    resolve(chain("b", "B_BUS", in_="B_STICK"))


# --- L7 ---------------------------------------------------------------------

def test_l7_a_chain_without_all_its_flags_does_not_exist():
    base = chain("steering", "STEERING_BUS", where=CORE)
    mine = chain("steering", "OTHER_BUS", where=MACHINE, requires=["HAS_X"])      # would be refused if it existed
    assert resolve(base, mine)["body"][0].chain is base
    with pytest.raises(ChainError, match="keeps the in and out"):
        resolve(base, mine, flags=["HAS_X"])


def test_l7_a_stage_without_all_its_flags_does_not_run():
    c = parse_chain({"chain": "steering", "in": "S_STICK", "out": "STEERING_BUS",
                     "processing": {"requires": ["HAS_SIM_PROC"], "steps": [step("a")]},
                     "simulation": {"requires": ["HAS_SIM_PROC", "HAS_OTHER"], "steps": [step("ramp")]}},
                    TYPE / "steering.cbchain")
    assert names(resolve(c)["processing"]) == []
    assert names(resolve(c, flags=["HAS_SIM_PROC"])["processing"]) == ["steering"]
    assert resolve(c, flags=["HAS_SIM_PROC"])["simulation"] == []
    assert names(resolve(c, flags=["HAS_SIM_PROC", "HAS_OTHER"])["simulation"]) == ["steering"]


# --- L9 ---------------------------------------------------------------------

def _step_names(units):
    return [st.name for u in units for st in u.chain.sections[u.stage].steps]


def test_l9_a_step_without_all_its_flags_is_left_out():
    c = chain("a", "A_BUS", body=[step("one"), step("two", requires=["HAS_X"]), step("three", requires=["HAS_X", "HAS_Y"])])
    assert _step_names(resolve(c, flags=[])["body"]) == ["one"]
    assert _step_names(resolve(c, flags=["HAS_X"])["body"]) == ["one", "two"]
    assert _step_names(resolve(c, flags=["HAS_X", "HAS_Y"])["body"]) == ["one", "two", "three"]


def test_l9_the_flags_of_the_chain_are_stronger_than_those_of_a_step():
    c = chain("a", "A_BUS", requires=["HAS_CHAIN"], body=[step("one", requires=["HAS_X"])])
    assert resolve(c, flags=["HAS_X"])["body"] == []                   # the chain is not there: nor its step
    assert _step_names(resolve(c, flags=["HAS_CHAIN", "HAS_X"])["body"]) == ["one"]


def test_l9_the_flags_of_a_section_are_stronger_than_those_of_a_step():
    doc = {"chain": "a", "in": "A_STICK", "out": "A_BUS",
           "processing": {"requires": ["HAS_SEC"], "steps": [step("one", requires=["HAS_X"])]}}
    c = parse_chain(doc, TYPE / "a.cbchain")
    assert resolve(c, flags=["HAS_X"])["processing"] == []
    assert _step_names(resolve(c, flags=["HAS_SEC", "HAS_X"])["processing"]) == ["one"]


def test_l9_a_side_bus_of_a_step_left_out_is_not_written():
    one = chain("a", "A_BUS", body=[step("side", out="SIDE_BUS", requires=["HAS_X"])])
    two = chain("b", "SIDE_BUS")                                        # another chain writes the same bus
    resolve(one, two, flags=[])                                        # the step is out: no two authors
    with pytest.raises(ChainError):
        resolve(one, two, flags=["HAS_X"])                             # the step is in: two authors


def test_l9_the_flags_of_a_step_are_a_list_of_names():
    with pytest.raises(ChainError, match="requires"):
        chain("a", "A_BUS", body=[step("one", requires="HAS_X")])
    with pytest.raises(ChainError, match="requires"):
        chain("a", "A_BUS", body=[{"name": "one", "fn": "cb_abs_fn", "requires": [1]}])


def test_l9_a_stage_whose_steps_are_all_left_out_is_a_copy():
    c = chain("a", "A_BUS", body=[step("one", requires=["HAS_X"])])
    units = resolve(c, flags=[])["body"]
    assert units == [] or all(not u.chain.sections["body"].steps for u in units)


# --- L8 ---------------------------------------------------------------------

def test_l8_a_copy_of_a_bus_onto_itself_is_not_run():
    layers = resolve(chain("steering", "STEERING_BUS", simulation=None))
    assert layers["simulation"] == []


def test_l8_a_copy_from_another_bus_is_run():
    layers = resolve(chain("gear", "GEAR_CTRL", body=NONE, simulation=None))
    assert names(layers["simulation"]) == ["gear"]


# --- the generated array ----------------------------------------------------

def test_the_generated_arrays_list_each_stage():
    layers = resolve(chain("steering", "STEERING_BUS", simulation=[step("ramp")]),
                     chain("dump", "DUMP_BUS", processing=[step("a")]))
    text = render_stages(layers)
    assert "#include <combus_chain_steering_body.h>" in text
    assert "#include <combus_chain_steering_simulation.h>" in text
    assert "#include <combus_chain_dump_processing.h>" in text
    assert "static CbChain kBodyChains[] = {\n\tkDumpBodyChain,\n\tkSteeringBodyChain,\n};" in text
    assert "static CbChain kProcessingChains[] = {\n\tkDumpProcessingChain,\n};" in text
    assert "static CbChain kSimulationChains[] = {\n\tkSteeringSimulationChain,\n};" in text
    assert "kBodyChainCount = 2u;" in text and "kProcessingChainCount = 1u;" in text
    assert "kSimulationChainCount = 1u;" in text


def test_a_stage_without_a_chain_gives_an_empty_array():
    text = render_stages(resolve(chain("dump", "DUMP_BUS")))
    assert "static CbChain* const kSimulationChains = nullptr;" in text
    assert "kSimulationChainCount = 0u;" in text and "kProcessingChainCount = 0u;" in text


def test_the_reset_of_the_sim_level_touches_its_stages_not_the_body():
    text = render_stages(resolve(chain("steering", "STEERING_BUS", processing=[step("a")], simulation=[step("ramp")])))
    sim = text[text.index("combus_simulation_reset"):text.index("combus_chains_reset")]
    assert "resetSteeringSimulationChain();" in sim and "resetSteeringProcessingChain();" in sim
    assert "resetSteeringBodyChain" not in sim


def test_the_reset_of_the_chains_touches_every_stage():
    text = render_stages(resolve(chain("steering", "STEERING_BUS", processing=[step("a")], simulation=[step("ramp")])))
    everything = text[text.index("combus_chains_reset"):]
    for name in ("Body", "Processing", "Simulation"):
        assert f"resetSteering{name}Chain();" in everything


def test_no_chain_gives_empty_arrays():
    text = render_stages({})
    assert "kBodyChainCount = 0u;" in text and "kSimulationChainCount = 0u;" in text


# --- L10 --------------------------------------------------------------------

def test_l10_a_chain_of_a_module_is_accepted():
    module = chain("runlevel", "RUNLEVEL", where=MODULE, in_="RUNLEVEL", body=[step("hold")])
    assert resolve(module)["body"][0].chain is module


def test_l10_a_module_chain_is_the_most_generic_one():
    module = chain("steering", "STEERING_BUS", where=MODULE)
    core = chain("steering", "STEERING_BUS", where=CORE)
    assert resolve(module, core)["body"][0].chain is core


# --- L11 --------------------------------------------------------------------

def test_l11_an_unprotected_chain_is_replaced_freely():
    base = chain("rl", "RL_BUS", where=MODULE, body=[step("a", cfg={"x": 1})])
    other = chain("rl", "RL_BUS", where=MACHINE, body=[step("b")])
    assert resolve(base, other)["body"][0].chain is other


def test_l11_a_full_protection_refuses_any_replacement():
    base = chain("rl", "RL_BUS", where=MODULE, body=[step("a")], protected="full")
    same = chain("rl", "RL_BUS", where=MACHINE, body=[step("a")])
    with pytest.raises(ChainError, match="protected: full"):
        resolve(base, same)


def test_l11_chain_only_lets_the_configurations_change():
    base = chain("rl", "RL_BUS", where=MODULE, body=[step("a", cfg={"x": 1})], protected="chain")
    tuned = chain("rl", "RL_BUS", where=MACHINE, body=[step("a", cfg={"x": 2})])
    assert resolve(base, tuned)["body"][0].chain is tuned
    rebuilt = chain("rl", "RL_BUS", where=MACHINE, body=[step("a", cfg={"x": 1}), step("b")])
    with pytest.raises(ChainError, match="protected: chain"):
        resolve(base, rebuilt)


def test_l11_config_only_lets_the_chain_change_but_not_the_configurations():
    base = chain("rl", "RL_BUS", where=MODULE, body=[step("a", cfg={"x": 1})], protected="config")
    rebuilt = chain("rl", "RL_BUS", where=MACHINE, body=[step("a", cfg={"x": 1}), step("b")])
    assert resolve(base, rebuilt)["body"][0].chain is rebuilt
    tuned = chain("rl", "RL_BUS", where=MACHINE, body=[step("a", cfg={"x": 2})])
    with pytest.raises(ChainError, match="protected: config"):
        resolve(base, tuned)


def test_l11_a_copy_in_between_does_not_open_the_protection():
    base = chain("rl", "RL_BUS", where=MODULE, body=[step("a")], protected="chain")
    copy = chain("rl", "RL_BUS", where=TYPE, body=[step("a")])                 # the same, without `protected:`
    rebuilt = chain("rl", "RL_BUS", where=MACHINE, body=[step("a"), step("b")])
    with pytest.raises(ChainError, match="protected: chain"):
        resolve(base, copy, rebuilt)


def test_l11_a_full_protection_holds_through_a_layer_in_between():
    base = chain("rl", "RL_BUS", where=MODULE, body=[step("a")], protected="full")
    with pytest.raises(ChainError, match="protected: full"):
        resolve(base, chain("rl", "RL_BUS", where=CORE, body=[step("a")], protected="full"),
                chain("rl", "RL_BUS", where=MACHINE, body=[step("a")]))


def test_l11_an_unknown_protection_is_refused():
    with pytest.raises(ChainError, match="protected: half"):
        chain("rl", "RL_BUS", where=MODULE, protected="half")


def test_l11_a_chain_without_a_seed_is_in_none():
    c = chain("fs", "FS_BUS", where=MODULE, in_="none", body=[step("reset")])
    assert c.in_ch is None
    assert own_buses(c) == {"FS_BUS"}
    assert resolve(c)["body"][0].in_name is None


def test_l11_out_none_is_refused():
    with pytest.raises(ChainError, match="out: none"):
        chain("fs", "none", where=MODULE, in_="none")

