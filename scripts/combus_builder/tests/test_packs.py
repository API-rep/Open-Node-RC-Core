"""The packs of channels: groups of models of the catalogue, taken or left whole.

Rules validated by the owner (doc/WIP - Light rework.md, §3 decies, 2026-12-27):
  K1  a pack is one file, core/config/combus/sets/<name>.cbset, the name of the file its id:
      `infoName`, `nodeDirection` (a default), `channels` (a non-empty list of models);
  K2  a pack redefines nothing: it names models of the catalogue, each once;
  K3  `- set: <name>` in a `base` section unfolds the pack at its place;
  K4  a model already present (named directly, or by a pack above) keeps its first place: a
      model named directly and by a pack is one channel;
  K5  on a coupler, the pack gives its `nodeDirection` as a default, a choice may give its own;
  K6  refused: an unknown pack, an unknown model in a pack, a pack twice, a model twice in a
      pack, a file with more than one pack, a pack without channels, a coupler pack without
      a direction, a model that comes twice with other parameters.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.canon import ChannelError
from scripts.combus_builder.links import LinkError, load_coupler_channels, load_machine_type_config

MODEL = """  - id: {id}
    infoName: "{id} model"
    type: digital
    scope: BASE
    theme: core
    value: low
"""

MODELS = ("A_BUS", "B_BUS", "C_BUS", "D_BUS")


def _tree(tmp_path, packs, mtype="", couplers=None):
    """A source tree: the catalogue (A_BUS to D_BUS), packs {name: text}, a type `t`, couplers {name: text}."""
    src = tmp_path / "src"
    cat = src / "core/config/combus/channels"
    cat.mkdir(parents=True)
    (cat / "models.cb").write_text("channels:\n" + "".join(MODEL.format(id=m) for m in MODELS), encoding="utf-8")
    sets = src / "core/config/combus/sets"
    sets.mkdir(parents=True)
    for name, text in packs.items():
        (sets / f"{name}.cbset").write_text(text, encoding="utf-8")
    tdir = src / "core/config/machines/t"
    tdir.mkdir(parents=True)
    (tdir / "t.mtype").write_text(mtype, encoding="utf-8")
    for cname, text in (couplers or {}).items():
        cdir = src / "core/config/couplers" / cname
        cdir.mkdir(parents=True)
        (cdir / f"{cname}.coupler").write_text(text, encoding="utf-8")
    return src


AB = "channels:\n  - A_BUS\n  - B_BUS\n"
AB_UP = "nodeDirection: uplink\nchannels:\n  - A_BUS\n  - B_BUS\n"


def _base(src):
    return load_machine_type_config(src, "t").base


# =============================================================================
# K1, K3: a pack, unfolded at its place
# =============================================================================

def test_a_pack_is_unfolded_at_its_place(tmp_path):
    src = _tree(tmp_path, {"ab": AB}, mtype="base:\n  - C_BUS\n  - set: ab\n  - D_BUS\n")
    assert _base(src) == ("C_BUS", "A_BUS", "B_BUS", "D_BUS")


def test_the_order_of_a_pack_is_the_order_of_its_file(tmp_path):
    src = _tree(tmp_path, {"ba": "channels:\n  - B_BUS\n  - A_BUS\n"}, mtype="base:\n  - set: ba\n")
    assert _base(src) == ("B_BUS", "A_BUS")


# =============================================================================
# K4: a model named directly and by a pack is one channel, at its first place
# =============================================================================

def test_a_model_named_before_a_pack_keeps_its_place(tmp_path):
    src = _tree(tmp_path, {"ab": AB}, mtype="base:\n  - B_BUS\n  - C_BUS\n  - set: ab\n")
    assert _base(src) == ("B_BUS", "C_BUS", "A_BUS")


def test_a_model_named_after_a_pack_keeps_the_place_of_the_pack(tmp_path):
    src = _tree(tmp_path, {"ab": AB}, mtype="base:\n  - set: ab\n  - B_BUS\n")
    assert _base(src) == ("A_BUS", "B_BUS")


def test_two_packs_sharing_a_model_give_one_channel(tmp_path):
    src = _tree(tmp_path, {"ab": AB, "bc": "channels:\n  - B_BUS\n  - C_BUS\n"},
                mtype="base:\n  - set: ab\n  - set: bc\n")
    assert _base(src) == ("A_BUS", "B_BUS", "C_BUS")


def test_a_model_named_directly_twice_is_still_refused(tmp_path):
    src = _tree(tmp_path, {}, mtype="base:\n  - A_BUS\n  - A_BUS\n")
    with pytest.raises(LinkError, match="picked twice"):
        _base(src)


# =============================================================================
# K5: on a coupler, the direction of a pack
# =============================================================================

def test_a_coupler_pack_gives_its_default_direction(tmp_path):
    src = _tree(tmp_path, {"ab": AB_UP}, couplers={"hitch": "base:\n  - set: ab\n"})
    chs = {c.id: c for c in load_coupler_channels(src, "hitch")}
    assert chs["A_BUS"].direction == frozenset({"uplink"})
    assert chs["B_BUS"].direction == frozenset({"uplink"})


def test_a_coupler_choice_overrides_the_direction_of_a_pack(tmp_path):
    src = _tree(tmp_path, {"ab": AB_UP}, couplers={"hitch": "base:\n  - set: ab\n    nodeDirection: downlink\n"})
    chs = {c.id: c for c in load_coupler_channels(src, "hitch")}
    assert chs["A_BUS"].direction == frozenset({"downlink"})


def test_a_coupler_pack_without_a_direction_is_refused(tmp_path):
    src = _tree(tmp_path, {"ab": AB}, couplers={"hitch": "base:\n  - set: ab\n"})
    with pytest.raises(LinkError, match="nodeDirection"):
        load_coupler_channels(src, "hitch")


def test_a_model_with_two_directions_is_refused(tmp_path):
    src = _tree(tmp_path, {"ab": AB_UP},
                couplers={"hitch": "base:\n  - { id: A_BUS, nodeDirection: downlink }\n  - set: ab\n"})
    with pytest.raises(LinkError, match="other parameters"):
        load_coupler_channels(src, "hitch")


def test_a_model_with_the_same_direction_is_one_channel(tmp_path):
    src = _tree(tmp_path, {"ab": AB_UP},
                couplers={"hitch": "base:\n  - { id: A_BUS, nodeDirection: uplink }\n  - set: ab\n"})
    assert sorted(c.id for c in load_coupler_channels(src, "hitch")) == ["A_BUS", "B_BUS"]


# =============================================================================
# K6: what is refused
# =============================================================================

def test_an_unknown_pack_is_refused(tmp_path):
    src = _tree(tmp_path, {}, mtype="base:\n  - set: nothing\n")
    with pytest.raises(ChannelError, match="nothing"):
        _base(src)


def test_an_unknown_model_in_a_pack_is_refused(tmp_path):
    src = _tree(tmp_path, {"bad": "channels:\n  - A_BUS\n  - Z_BUS\n"}, mtype="base:\n  - set: bad\n")
    with pytest.raises(ChannelError, match="Z_BUS"):
        _base(src)


def test_a_pack_taken_twice_is_refused(tmp_path):
    src = _tree(tmp_path, {"ab": AB}, mtype="base:\n  - set: ab\n  - set: ab\n")
    with pytest.raises(LinkError, match="twice"):
        _base(src)


def test_a_model_twice_in_a_pack_is_refused(tmp_path):
    src = _tree(tmp_path, {"aa": "channels:\n  - A_BUS\n  - A_BUS\n"}, mtype="base:\n  - set: aa\n")
    with pytest.raises(ChannelError, match="twice"):
        _base(src)


@pytest.mark.parametrize("text", [
    "sets:\n  - id: x\n    channels: [A_BUS]\n",
    "id: x\nchannels:\n  - A_BUS\n",
])
def test_a_file_holds_one_pack_named_by_the_file(tmp_path, text):
    src = _tree(tmp_path, {"x": text}, mtype="base:\n  - set: x\n")
    with pytest.raises(ChannelError, match="one pack per file"):
        _base(src)


@pytest.mark.parametrize("text", ["channels: []\n", "infoName: x\n", "channels: A_BUS\n"])
def test_a_pack_has_a_list_of_models(tmp_path, text):
    src = _tree(tmp_path, {"x": text}, mtype="base:\n  - set: x\n")
    with pytest.raises(ChannelError, match="non-empty list"):
        _base(src)


def test_a_pack_redefines_nothing_of_its_models(tmp_path):
    src = _tree(tmp_path, {"ab": AB}, mtype="base:\n  - set: ab\n    type: analog\n")
    with pytest.raises(LinkError, match="redefines nothing"):
        _base(src)


# =============================================================================
# The real packs of the project, and the dumper
# =============================================================================

SRC = REPO_ROOT / "src"


def test_the_dumper_takes_the_13_pin_base_and_the_pack_of_a_truck():
    base = load_machine_type_config(SRC, "dumper_truck").base
    for model in ("LIGHTS_BUS", "INDICATOR_LEFT_BUS", "INDICATOR_RIGHT_BUS", "HAZARDS_BUS", "FOG_REAR_BUS",
                  "LOW_BEAM_BUS", "HIGH_BEAM_BUS", "BEACON_BUS", "WORK_LIGHTS_BUS", "CAB_LIGHT_BUS"):
        assert model in base, model
    assert base.count("BRAKE_BUS") == 1 and base.count("DIRECTION_BUS") == 1
    assert base.index("BRAKE_BUS") < base.index("LIGHTS_BUS"), "BRAKE_BUS keeps its place among the movements"


def test_the_13_pin_base_is_uplink_by_the_norm():
    from scripts.combus_builder.catalogue import load_pack
    pack = load_pack(SRC, "light_13pin")
    assert pack.node_direction == "uplink"
    assert pack.channels[:4] == ("LIGHTS_BUS", "INDICATOR_LEFT_BUS", "INDICATOR_RIGHT_BUS", "HAZARDS_BUS")
