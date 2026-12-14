"""The channels a `.cbchain` declares, and the channels it names.

Rules validated by the owner (doc/WIP - ComBus processors.md, rules of the chains):
  C1  BASE is instantiated by the machine type (the catalogue), SYSTEM by a module (a `.cb`).
  C2  A chain declares BOARD channels only, in its own file; it refers to a SYSTEM, a BOARD
      or a BASE, it does not declare them.
  C3  A channel of a chain has no `requires` of its own: it has the `requires` of its chain.
  C4  An id defined twice is an error, whatever the file: a chain cannot redefine a channel.
  C5  A section that runs names only channels that exist in the build: a channel with a
      `requires` that the section does not share is refused, with the flags to add.
"""

import sys
from pathlib import Path
from types import SimpleNamespace

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.canon.channels import (  # noqa: E402
    ChannelConflictError, ChannelValidationError, extract_channels_sections, merge_channels,
)
from scripts.combus_builder.chain_layers import resolve_layers  # noqa: E402
from scripts.combus_builder.chains import ChainError, parse_chain  # noqa: E402

CHAIN_PATH = Path("/p/src/core/config/machines/t/chains/a.cbchain")
CB_PATH = Path("/p/src/core/system/x/x.cb")
ROOT = Path("/p/src")


def channel(cid, scope="BOARD", **extra):
    return {"id": cid, "infoName": cid.lower(), "type": "digital", "scope": scope, "theme": "core", "value": "low", **extra}


def chain_doc(channels, requires=None):
    doc = {"chain": "a", "in": "A_STICK", "out": "A_BUS", "channels": channels}
    if requires:
        doc["requires"] = requires
    return doc


def extract(*docs):
    return extract_channels_sections(list(docs))


# --- C2 / C3 ----------------------------------------------------------------

def test_c2_a_chain_declares_a_board_channel_under_its_requires():
    sections = extract((CHAIN_PATH, "chain_def", chain_doc([channel("A_FLAG")], requires=["HAS_X"])))
    (path, section), = sections
    assert section[0]["requires"] == ["HAS_X"]                       # the flags of the chain are its flags


def test_c2_a_chain_without_requires_gives_a_channel_without_requires():
    (_path, section), = extract((CHAIN_PATH, "chain_def", chain_doc([channel("A_FLAG")])))
    assert "requires" not in section[0]


@pytest.mark.parametrize("scope", ["BASE", "SYSTEM"])
def test_c2_a_chain_does_not_declare_a_base_or_a_system_channel(scope):
    with pytest.raises(ChannelValidationError, match="BOARD channels only"):
        extract((CHAIN_PATH, "chain_def", chain_doc([channel("A_FLAG", scope=scope)])))


def test_c2_a_chain_channel_without_a_scope_is_refused():
    raw = channel("A_FLAG")
    del raw["scope"]
    with pytest.raises(ChannelValidationError, match="BOARD channels only"):
        extract((CHAIN_PATH, "chain_def", chain_doc([raw])))


def test_c2_a_cb_file_keeps_declaring_base_system_and_board():
    for scope in ("BASE", "SYSTEM", "BOARD"):
        extract((CB_PATH, "channel_def", {"channels": [channel("X_" + scope, scope=scope)]}))


def test_c3_a_chain_channel_with_its_own_requires_is_refused():
    with pytest.raises(ChannelValidationError, match="no `requires` of its own"):
        extract((CHAIN_PATH, "chain_def", chain_doc([channel("A_FLAG", requires=["HAS_Y"])], requires=["HAS_X"])))


# --- C4 ---------------------------------------------------------------------

def test_c4_a_chain_cannot_redefine_a_channel_of_a_cb():
    sections = extract((CB_PATH, "channel_def", {"channels": [channel("SAME")]}),
                       (CHAIN_PATH, "chain_def", chain_doc([channel("SAME")])))
    with pytest.raises(ChannelConflictError):
        merge_channels(sections)


def test_c4_a_board_channel_of_a_chain_cannot_take_the_name_of_a_system_one():
    sections = extract((CB_PATH, "channel_def", {"channels": [channel("SAME", scope="SYSTEM", boardDirection="none")]}),
                       (CHAIN_PATH, "chain_def", chain_doc([channel("SAME")])))
    with pytest.raises(ChannelConflictError):
        merge_channels(sections)


# --- C5 ---------------------------------------------------------------------

def chain(requires=None, step_requires=None, bus="A_STICK"):
    step = {"name": "one", "fn": "cb_abs_fn", "in": "OTHER_BUS"}
    if step_requires:
        step["requires"] = step_requires
    doc = {"chain": "a", "in": bus, "out": "A_BUS", "steps": [step]}
    if requires:
        doc["requires"] = requires
    return parse_chain(doc, CHAIN_PATH)


def defs(**requires):
    """Definitions: id -> its `requires`."""
    return [SimpleNamespace(id=i, requires=frozenset(r)) for i, r in requires.items()]


def test_c5_a_chain_that_names_a_channel_it_does_not_share_the_flags_of_is_refused():
    d = defs(OTHER_BUS=["HAS_X"], A_STICK=[], A_BUS=[])
    with pytest.raises(ChainError, match="OTHER_BUS.*HAS_X"):
        resolve_layers([chain()], ROOT, set(), None, d)


def test_c5_the_same_requires_on_the_chain_makes_it_exist():
    d = defs(OTHER_BUS=["HAS_X"], A_STICK=[], A_BUS=[])
    layers = resolve_layers([chain(requires=["HAS_X"])], ROOT, {"HAS_X"}, None, d)
    assert [u.chain.name for u in layers["body"]] == ["a"]


def test_c5_a_step_with_the_flags_of_its_channel_is_left_out_without_them_and_kept_with_them():
    d = defs(OTHER_BUS=["HAS_X"], A_STICK=[], A_BUS=[])
    c = chain(step_requires=["HAS_X"])
    out = resolve_layers([c], ROOT, set(), None, d)                  # the step is out: its channel is not named
    assert all(not u.chain.sections["body"].steps for u in out["body"]) or out["body"] == []
    kept = resolve_layers([c], ROOT, {"HAS_X"}, None, d)
    assert [s.name for u in kept["body"] for s in u.chain.sections["body"].steps] == ["one"]


def test_c5_without_definitions_nothing_is_checked():
    resolve_layers([chain()], ROOT, set())                           # the other tests of the stack do not give them
