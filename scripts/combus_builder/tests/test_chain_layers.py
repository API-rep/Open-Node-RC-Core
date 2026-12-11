"""The layers of the chains: two stages, two levels, and who wins.

Rules validated by the owner (doc/WIP - ComBus processors.md, 5.7 and 5.8):
  L1  A chain belongs to a stage (`input`: remote to cockpit; `machine`: cockpit to
      actuators) and to a level (`minimal`, the default, or `sim`).
  L2  The `sim` level of a stage is its `minimal` level where the chains of the same
      name are replaced, plus the chains that exist in `sim` only.
  L3  The same name at the same level may be written again closer to the machine:
      core, then machine type, then machine.  The closest wins; twice at the same
      place is refused.
  L4  A replacement writes at least what it replaces: no channel loses its author.
  L5  In a stage and a level, a channel has one author.
  L6  A chain never reads what a neighbour of its stage writes; it may read its own.
  L7  A chain whose flags are not all defined does not exist: it replaces nothing.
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


def chain(name, out, *, where=TYPE, stage="machine", level=None, in_=None, steps=None, requires=None, file=None):
    doc = {"chain": name, "stage": stage, "in": in_ or (name.upper() + "_CTRL"), "out": out,
           "steps": steps if steps is not None else []}
    if level:
        doc["level"] = level
    if requires:
        doc["requires"] = requires
    return parse_chain(doc, where / (file or f"{name}_{level or 'minimal'}.cbchain"))


def names(chains):
    return [c.name for c in chains]


def resolve(*chains, flags=()):
    return resolve_layers(list(chains), ROOT, set(flags))


# --- L1 ---------------------------------------------------------------------

def test_l1_the_level_is_minimal_when_not_written():
    assert chain("steering", "STEERING_BUS").level == "minimal"


def test_l1_an_unknown_level_is_refused():
    with pytest.raises(ChainError, match="turbo"):
        chain("steering", "STEERING_BUS", level="turbo")


def test_l1_an_unknown_stage_is_refused():
    with pytest.raises(ChainError, match="elsewhere"):
        resolve(chain("steering", "STEERING_BUS", stage="elsewhere"))


def test_l1_a_chain_without_a_stage_is_refused():
    with pytest.raises(ChainError, match="stage"):
        resolve(chain("steering", "STEERING_BUS", stage=None))


# --- L2 ---------------------------------------------------------------------

def test_l2_sim_is_minimal_with_the_chains_of_the_same_name_replaced():
    layers = resolve(chain("steering", "STEERING_BUS"), chain("dump", "DUMP_BUS"),
                     chain("steering", "STEERING_BUS", level="sim"))
    minimal = {c.name: c.level for c in layers[("machine", "minimal")]}
    sim = {c.name: c.level for c in layers[("machine", "sim")]}
    assert minimal == {"steering": "minimal", "dump": "minimal"}
    assert sim == {"steering": "sim", "dump": "minimal"}


def test_l2_a_chain_of_sim_only_is_added_to_sim():
    layers = resolve(chain("dump", "DUMP_BUS"), chain("engine", "ENGINE_RPM_BUS", level="sim"))
    assert names(layers[("machine", "minimal")]) == ["dump"]
    assert sorted(names(layers[("machine", "sim")])) == ["dump", "engine"]


def test_l2_the_stages_are_apart():
    layers = resolve(chain("brake", "BRAKE_CTRL", stage="input", in_="BRAKE_STICK"), chain("dump", "DUMP_BUS"))
    assert names(layers[("input", "minimal")]) == ["brake"]
    assert names(layers[("machine", "minimal")]) == ["dump"]


# --- L3 ---------------------------------------------------------------------

def test_l3_the_machine_replaces_the_type_which_replaces_the_core():
    core = chain("dump", "DUMP_BUS", where=CORE)
    typ = chain("dump", "DUMP_BUS", where=TYPE)
    mach = chain("dump", "DUMP_BUS", where=MACHINE)
    assert resolve(core, typ, mach)[("machine", "minimal")] == [mach]
    assert resolve(core, typ)[("machine", "minimal")] == [typ]


def test_l3_twice_at_the_same_place_is_refused():
    with pytest.raises(ChainError, match="dump"):
        resolve(chain("dump", "DUMP_BUS", file="a.cbchain"), chain("dump", "DUMP_BUS", file="b.cbchain"))


# --- L4 ---------------------------------------------------------------------

def test_l4_a_replacement_that_forgets_an_output_is_refused():
    base = chain("traction", "TRACTION_BUS", steps=[{"name": "a", "fn": "f", "out": "DIRECTION_BUS"}])
    poor = chain("traction", "TRACTION_BUS", where=MACHINE)
    with pytest.raises(ChainError, match="DIRECTION_BUS"):
        resolve(base, poor)


def test_l4_the_sim_variant_must_write_what_the_minimal_one_writes():
    base = chain("traction", "TRACTION_BUS")
    other = chain("traction", "SOMETHING_BUS", level="sim")
    with pytest.raises(ChainError, match="TRACTION_BUS"):
        resolve(base, other)


def test_l4_a_replacement_may_write_more():
    base = chain("traction", "TRACTION_BUS")
    rich = chain("traction", "TRACTION_BUS", level="sim", steps=[{"name": "a", "fn": "f", "out": "ENGINE_RPM_BUS"}])
    assert names(resolve(base, rich)[("machine", "sim")]) == ["traction"]


# --- L5 / L6 ----------------------------------------------------------------

def test_l5_two_authors_of_a_channel_in_a_stage_are_refused():
    with pytest.raises(ChainError, match="DUMP_BUS"):
        resolve(chain("dump", "DUMP_BUS"), chain("other", "DUMP_BUS"))


def test_l5_the_same_channel_may_be_written_by_the_two_levels_of_a_chain():
    resolve(chain("dump", "DUMP_BUS"), chain("dump", "DUMP_BUS", level="sim"))


def test_l6_reading_what_a_neighbour_writes_is_refused():
    a = chain("subgear", "SUBGEAR_CTRL", stage="input", in_="SUBGEAR_CTRL")
    b = chain("cruise", "CRUISE_CTRL", stage="input", in_="CRUISE_CTRL",
              steps=[{"name": "gate", "fn": "f", "in": "SUBGEAR_CTRL"}])
    with pytest.raises(ChainError, match="SUBGEAR_CTRL"):
        resolve(a, b)


def test_l6_a_chain_reads_its_own_output():
    resolve(chain("cruise", "CRUISE_CTRL", stage="input", in_="CRUISE_CTRL"))


def test_l6_reading_another_stage_is_free():
    a = chain("traction", "TRACTION_BUS", in_="ACCEL_CTRL")
    b = chain("throttle", "ACCEL_CTRL", stage="input", in_="THROTTLE_STICK",
              steps=[{"name": "speed", "fn": "f", "in": "TRACTION_BUS"}])
    resolve(a, b)


# --- L7 ---------------------------------------------------------------------

def test_l7_a_chain_without_its_flags_replaces_nothing():
    base = chain("dump", "DUMP_BUS")
    mach = chain("dump", "DUMP_BUS", where=MACHINE, requires=["MACHINE_M"])
    assert resolve(base, mach)[("machine", "minimal")] == [base]
    assert resolve(base, mach, flags=["MACHINE_M"])[("machine", "minimal")] == [mach]


# --- the generated header of the stages -------------------------------------

def test_the_stages_header_lists_each_stage_and_level():
    layers = resolve(chain("steering", "STEERING_BUS"), chain("steering", "STEERING_BUS", level="sim"),
                     chain("brake", "BRAKE_CTRL", stage="input", in_="BRAKE_STICK"))
    text = render_stages(layers)
    assert "#include <combus_chain_steering.h>" in text
    assert "#include <combus_chain_steering_sim.h>" in text
    assert "#include <combus_chain_brake.h>" in text
    assert "kInputMinimalChains[] = {\n\tkBrakeChain," in text
    assert "kMachineMinimalChains[] = {\n\tkSteeringChain," in text
    assert "kMachineSimChains[] = {\n\tkSteeringSimChain," in text
    assert "kInputSimChains[] = {\n\tkBrakeChain," in text


def test_an_empty_stage_gives_a_null_array_of_zero_chains():
    text = render_stages(resolve(chain("dump", "DUMP_BUS")))
    assert "static constexpr uint8_t kInputMinimalChainCount = 0u;" in text
    assert "CbChain* const kInputMinimalChains = nullptr;" in text


def test_the_stages_header_resets_the_states_of_the_sim_level():
    layers = resolve(chain("dump", "DUMP_BUS"), chain("dump", "DUMP_BUS", level="sim"))
    text = render_stages(layers)
    assert "inline void combus_chains_reset(bool sim)" in text
    assert "resetDumpSimChain();" in text


def test_a_chain_shared_by_the_two_levels_keeps_its_state_at_the_switch():
    layers = resolve(chain("dump", "DUMP_BUS"), chain("dump", "DUMP_BUS", level="sim"),
                     chain("brake", "BRAKE_CTRL", stage="input", in_="BRAKE_STICK"))
    text = render_stages(layers)
    assert "resetBrakeChain();" not in text
    assert "resetDumpChain();" in text
