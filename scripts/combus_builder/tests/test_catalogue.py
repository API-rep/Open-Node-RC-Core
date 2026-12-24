"""The catalogue of BASE channel models, picked by the machine types and the couplers.

Rules validated by the owner (doc/WIP - Common channels.md, 2026-12-07):
  C1  a model is the complete definition of a BASE channel, in the catalogue
      (core/config/combus/channels/), read apart: only the models picked enter a node;
  C2  the catalogue holds validated BASE only: no candidate, no requires, no direction,
      no other scope; an id once;
  C3  a BASE channel is a model of the catalogue, or a local candidate (`candidate: true`);
  C4  a machine type picks its models in the `base` section of its .mtype (a name, or
      `{ id: NAME }`); an unknown name, a name twice, a parameter: refused;
  C5  a coupler picks its models in <name>/<name>.coupler, with `nodeDirection` required;
      only BASE: its local channels stay complete definitions (.cb);
  C6  the BASE of a node is the .mtype plus the couplers declared by the node;
  C7  a choice redefines nothing of the model (type, value, zeroAt, theme, infoName);
  C8  a name of the catalogue is not declared again elsewhere.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.canon import ChannelError, canonize
from scripts.combus_builder.links import LinkError, load_coupler_channels, load_machine_type_config, load_type_base_channels
from scripts.combus_builder.parser import discover_and_parse

MODEL = """channels:
  - id: {id}
    infoName: "{id} model"
    type: {type}
    scope: BASE
    theme: core
    value: {value}
{extra}"""


def _model(id_, type_="analog", value="0", extra=""):
    """A model; an analog one at its logical zero by default (`zeroAt: start`, 0: test_safe_value.py)."""
    return MODEL.format(id=id_, type=type_, value=value, extra=extra)


def _tree(tmp_path, models, mtype="", couplers=None, cb=None):
    """A source tree: the catalogue (file name -> text), a type `t` with its .mtype, couplers {name: {file: text}}."""
    src = tmp_path / "src"
    for name, text in models.items():
        (src / "core/config/combus/channels").mkdir(parents=True, exist_ok=True)
        (src / "core/config/combus/channels" / name).write_text(text, encoding="utf-8")
    tdir = src / "core/config/machines/t"
    tdir.mkdir(parents=True, exist_ok=True)
    (tdir / "t.mtype").write_text(mtype, encoding="utf-8")
    for name, text in (cb or {}).items():
        (tdir / name).write_text(text, encoding="utf-8")
    for cname, files in (couplers or {}).items():
        cdir = src / "core/config/couplers" / cname
        cdir.mkdir(parents=True, exist_ok=True)
        for fname, text in files.items():
            (cdir / fname).write_text(text, encoding="utf-8")
    return tmp_path


def _ids(parsed):
    return sorted(raw["id"] for _p, _t, doc in parsed if isinstance(doc, dict) for raw in doc.get("channels", []))


MODELS = {"brake.cb": _model("BRAKE_BUS", value=0), "light.cb": _model("LIGHTS", "digital", "low")}


# =============================================================================
# C1: a model is read apart; the picked ones enter the node
# =============================================================================

def test_a_picked_model_enters_the_node_and_the_others_do_not(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n")
    _, _, parsed = discover_and_parse(project_root=root, machine_type="t")
    assert _ids(parsed) == ["BRAKE_BUS"]


def test_the_picked_model_keeps_its_catalogue_file_as_its_source(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n")
    _, _, parsed = discover_and_parse(project_root=root, machine_type="t")
    (path,) = [p for p, _t, doc in parsed if _ids([(p, _t, doc)]) == ["BRAKE_BUS"]]
    assert path.parts[-5:-1] == ("core", "config", "combus", "channels")


def test_without_a_machine_type_no_model_enters(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n")
    _, _, parsed = discover_and_parse(project_root=root)
    assert _ids(parsed) == []


def test_a_picked_model_is_a_valid_base_channel(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n  - LIGHTS\n")
    _, _, parsed = discover_and_parse(project_root=root, machine_type="t")
    chs = {c.id: c for c in canonize(parsed).canonical_definitions}
    assert (chs["BRAKE_BUS"].scope, chs["BRAKE_BUS"].type, chs["BRAKE_BUS"].value) == ("BASE", "analog", 0)
    assert (chs["LIGHTS"].scope, chs["LIGHTS"].type) == ("BASE", "digital")


# =============================================================================
# C2: the catalogue holds validated BASE only
# =============================================================================

@pytest.mark.parametrize("field,line", [
    ("candidate", "    candidate: true\n"),
    ("requires", "    requires: [HAS_X]\n"),
    ("nodeDirection", "    nodeDirection: uplink\n"),
    ("boardDirection", "    boardDirection: uplink\n"),
    ("direction", "    direction: uplink\n"),
    ("safeAtInit", "    safeAtInit: false\n"),
])
def test_a_model_refuses_what_belongs_to_the_use(tmp_path, field, line):
    root = _tree(tmp_path, {"bad.cb": _model("BAD_BUS", extra=line)}, mtype="base:\n  - BAD_BUS\n")
    with pytest.raises(ChannelError, match=field):
        discover_and_parse(project_root=root, machine_type="t")


@pytest.mark.parametrize("scope", ["SYSTEM", "BOARD"])
def test_a_model_is_a_base_channel(tmp_path, scope):
    text = _model("BAD_BUS").replace("scope: BASE", f"scope: {scope}")
    root = _tree(tmp_path, {"bad.cb": text}, mtype="base:\n  - BAD_BUS\n")
    with pytest.raises(ChannelError, match="BASE"):
        discover_and_parse(project_root=root, machine_type="t")


def test_a_model_id_is_unique_in_the_catalogue(tmp_path):
    root = _tree(tmp_path, {"a.cb": _model("X_BUS"), "b.cb": _model("X_BUS")}, mtype="base:\n  - X_BUS\n")
    with pytest.raises(ChannelError, match="two files|X_BUS"):
        discover_and_parse(project_root=root, machine_type="t")


# =============================================================================
# C4: a type picks its models in its .mtype
# =============================================================================

def test_the_mtype_lists_what_the_type_picks(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n  - { id: LIGHTS }\n")
    assert load_machine_type_config(root / "src", "t").base == ("BRAKE_BUS", "LIGHTS")


def test_a_type_without_a_base_section_picks_nothing(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="couplers:\n  socket: []\n")
    assert load_machine_type_config(root / "src", "t").base == ()


def test_an_unknown_model_is_refused(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - NO_SUCH_BUS\n")
    with pytest.raises(ChannelError, match="NO_SUCH_BUS.*catalogue|catalogue.*NO_SUCH_BUS"):
        discover_and_parse(project_root=root, machine_type="t")


def test_a_model_picked_twice_is_refused(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n  - BRAKE_BUS\n")
    with pytest.raises(LinkError, match="BRAKE_BUS.*twice|twice.*BRAKE_BUS"):
        load_machine_type_config(root / "src", "t")


def test_a_type_has_no_parameter_to_give(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - { id: BRAKE_BUS, nodeDirection: uplink }\n")
    with pytest.raises(LinkError, match="nodeDirection"):
        load_machine_type_config(root / "src", "t")


@pytest.mark.parametrize("body", ["base: BRAKE_BUS\n", "base:\n  - 3\n", "base:\n  - { nodeDirection: uplink }\n",
                                  "base:\n  - [BRAKE_BUS]\n", "base: {BRAKE_BUS: x}\n"])
def test_a_malformed_base_section_is_refused(tmp_path, body):
    root = _tree(tmp_path, MODELS, mtype=body)
    with pytest.raises(LinkError, match="base"):
        load_machine_type_config(root / "src", "t")


def test_a_mtype_still_refuses_an_unknown_field(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="wheels: 4\n")
    with pytest.raises(LinkError, match="wheels"):
        load_machine_type_config(root / "src", "t")


def test_the_base_of_a_type_comes_from_its_picks(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n")
    assert [c.id for c in load_type_base_channels(root / "src", "t")] == ["BRAKE_BUS"]


# =============================================================================
# C7: a choice redefines nothing
# =============================================================================

@pytest.mark.parametrize("field,value", [("type", "digital"), ("value", "low"), ("zeroAt", "neutral"),
                                         ("theme", "light"), ("infoName", "other")])
def test_a_choice_redefines_nothing_of_the_model(tmp_path, field, value):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - { id: BRAKE_BUS, " + field + ": " + value + " }\n")
    with pytest.raises(LinkError, match="redefine"):
        load_machine_type_config(root / "src", "t")


# =============================================================================
# C5: a coupler picks its models, with the direction
# =============================================================================

COUPLER = "base:\n  - { id: BRAKE_BUS, nodeDirection: uplink }\n  - { id: LIGHTS, nodeDirection: downlink }\n"


def test_a_coupler_picks_models_with_their_direction(tmp_path):
    root = _tree(tmp_path, MODELS, couplers={"hitch": {"hitch.coupler": COUPLER}})
    chs = {c.id: c for c in load_coupler_channels(root / "src", "hitch")}
    assert chs["BRAKE_BUS"].direction == frozenset({"uplink"})
    assert chs["LIGHTS"].direction == frozenset({"downlink"})
    assert chs["BRAKE_BUS"].scope == "BASE" and chs["BRAKE_BUS"].value == 0


def test_a_coupler_choice_needs_its_direction(tmp_path):
    root = _tree(tmp_path, MODELS, couplers={"hitch": {"hitch.coupler": "base:\n  - BRAKE_BUS\n"}})
    with pytest.raises(LinkError, match="nodeDirection"):
        load_coupler_channels(root / "src", "hitch")


def test_a_coupler_refuses_an_unknown_or_repeated_model(tmp_path):
    root = _tree(tmp_path, MODELS, couplers={
        "a": {"a.coupler": "base:\n  - { id: NO_BUS, nodeDirection: uplink }\n"},
        "b": {"b.coupler": "base:\n  - { id: BRAKE_BUS, nodeDirection: uplink }\n  - { id: BRAKE_BUS, nodeDirection: downlink }\n"}})
    with pytest.raises(ChannelError, match="NO_BUS"):
        load_coupler_channels(root / "src", "a")
    with pytest.raises(LinkError, match="BRAKE_BUS"):
        load_coupler_channels(root / "src", "b")


def test_a_coupler_keeps_its_local_channels_as_complete_definitions(tmp_path):
    local = ("channels:\n  - id: HITCH_CMD\n    infoName: cmd\n    type: digital\n    scope: BOARD\n    theme: coupler\n"
             "    value: low\n    requires: [HAS_COUPLER_SOCKET_HITCH]\n")
    root = _tree(tmp_path, MODELS, couplers={"hitch": {"hitch.coupler": COUPLER, "hitch.cb": local}})
    ids = sorted(c.id for c in load_coupler_channels(root / "src", "hitch"))
    assert ids == ["BRAKE_BUS", "HITCH_CMD", "LIGHTS"]


# =============================================================================
# C8: a name of the catalogue is not declared again
# =============================================================================

@pytest.mark.parametrize("scope", ["BASE", "SYSTEM"])
def test_a_name_of_the_catalogue_is_not_declared_again(tmp_path, scope):
    extra = "    boardDirection: uplink\n" if scope == "SYSTEM" else ""
    text = _model("BRAKE_BUS", extra=extra).replace("scope: BASE", f"scope: {scope}")   # the same channel, declared again
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n", cb={"again.cb": text})
    with pytest.raises(ChannelError, match="BRAKE_BUS"):
        _, _, parsed = discover_and_parse(project_root=root, machine_type="t")
        canonize(parsed)


# =============================================================================
# C3: a BASE channel is a model, or a local candidate
# =============================================================================

def test_a_base_channel_outside_the_catalogue_is_refused(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n", cb={"local.cb": _model("LOCAL_BUS")})
    with pytest.raises(ChannelError, match="LOCAL_BUS.*catalogue|catalogue.*LOCAL_BUS"):
        discover_and_parse(project_root=root, machine_type="t")


def test_a_candidate_base_channel_may_stay_local(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n",
                 cb={"local.cb": _model("LOCAL_BUS", extra="    candidate: true\n")})
    _, _, parsed = discover_and_parse(project_root=root, machine_type="t")
    assert _ids(parsed) == ["BRAKE_BUS", "LOCAL_BUS"]


@pytest.mark.parametrize("scope,extra", [("SYSTEM", "    boardDirection: uplink\n"), ("BOARD", "")])
def test_the_other_scopes_are_declared_where_they_always_were(tmp_path, scope, extra):
    text = _model("OTHER_X", extra=extra).replace("scope: BASE", f"scope: {scope}")
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n", cb={"other.cb": text})
    _, _, parsed = discover_and_parse(project_root=root, machine_type="t")
    assert _ids(parsed) == ["BRAKE_BUS", "OTHER_X"]


def test_a_type_folder_does_not_hide_a_base_channel_from_the_diagnostics(tmp_path):
    root = _tree(tmp_path, MODELS, mtype="base:\n  - BRAKE_BUS\n", cb={"local.cb": _model("LOCAL_BUS")})
    with pytest.raises(ChannelError, match="LOCAL_BUS"):
        load_type_base_channels(root / "src", "t")


def test_a_coupler_defines_no_base_channel_itself(tmp_path):
    root = _tree(tmp_path, MODELS, couplers={"hitch": {"hitch.coupler": COUPLER, "hitch.cb": _model("HITCH_BUS")}})
    with pytest.raises(ChannelError, match="HITCH_BUS"):
        load_coupler_channels(root / "src", "hitch")
