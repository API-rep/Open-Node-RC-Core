"""The two directions of a channel: `nodeDirection` and `boardDirection`.

Rules validated by the owner (doc/WIP - ComBus directions.md, 2026-12-06):
  R1  `nodeDirection` is written in the `.cb` of a COUPLER only, seen from the
      socket; `downlink_pt` is gone (in a coupler it becomes `uplink`).
  R2  the whole BASE is broadcast from the main board to the extensions; a
      BASE refuses `boardDirection`; a `both_or` channel of a coupler stays
      shared by OR between all the boards of the node.
  R3  `nodeDirection` is refused on a BASE of the machine type.
  R4  a SYSTEM writes `boardDirection` only (seen from the board that declares
      it); a BOARD writes no direction.
  R5  HAS_REMOTE, HAS_REMOTE_* and HAS_COUPLER_* need IS_MAINBOARD; a node has
      exactly one main board.
  R6  `direction` is refused everywhere.
  R7  a SYSTEM declared on several boards is coherent (diffusion).
  R8  the remote link carries the inputs of the type only.
  R9  the remote has no mirror of the BASE of the type.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.canon import canonize
from scripts.combus_builder.canon.channels import ChannelValidationError
from scripts.combus_builder.diffusion import DiffusionConflictError, diffuse_system_channels
from scripts.combus_builder.flags import BuildContext
from scripts.combus_builder.generator import (
    GeneratorError,
    between_boards,
    check_main_boards,
    generate,
)
from scripts.combus_builder.links import (
    LinkError,
    check_supported_couplers,
    compute_coupler_link,
    inject_coupler_channels,
    remote_channels,
    remote_commands,
)
from scripts.combus_builder.node_context import NodeContext

UP, DOWN, BOTH, NONE = frozenset({"uplink"}), frozenset({"downlink"}), frozenset({"uplink", "downlink"}), frozenset()


def _raw(id_="X", scope="BASE", type_="analog", **fields):
    out = {"id": id_, "infoName": id_.lower(), "type": type_, "scope": scope, "theme": "core", "value": "CbusNeutral"}
    if type_ == "digital":
        out["value"] = "low"
    out.update(fields)
    return out


def _canon(*raws):
    parsed = [(Path(f"ch{i}.cb"), "channel_def", {"channels": [r]}) for i, r in enumerate(raws)]
    return canonize(parsed).canonical_definitions


def _ctx(*flags):
    return BuildContext(buildroot=Path("."), defines=frozenset(flags), defines_with_value={},
                        cppdefines_source="override")


def _flow_line(tmp_path, channel_id):
    text = (tmp_path / "combus.cpp").read_text(encoding="utf-8")
    (line,) = [ln for ln in text.splitlines() if ln.rstrip().endswith(f"// {channel_id}")]
    return line


# =============================================================================
# R1, R6: the words of the .cb
# =============================================================================

@pytest.mark.parametrize("token,expected,expected_or", [
    ("uplink", UP, NONE), ("downlink", DOWN, NONE), ("both", BOTH, NONE), ("none", NONE, NONE),
    ("uplink_or", NONE, UP), ("both_or", NONE, BOTH),
])
def test_node_direction_of_a_base_channel(token, expected, expected_or):
    type_ = "digital" if token.endswith("_or") else "analog"
    (ch,) = _canon(_raw(type_=type_, nodeDirection=token))
    assert (ch.direction, ch.direction_or) == (expected, expected_or)


def test_a_base_channel_without_node_direction_has_none():
    (ch,) = _canon(_raw())
    assert ch.direction == NONE and ch.direction_or == NONE


@pytest.mark.parametrize("scope,extra", [
    ("BASE", {}), ("SYSTEM", {}), ("BOARD", {}),
])
@pytest.mark.parametrize("token", ["uplink", "downlink", "both", "none", "both_or"])
def test_the_old_direction_key_is_refused(scope, extra, token):
    type_ = "digital" if token.endswith("_or") else "analog"
    with pytest.raises(ChannelValidationError, match="nodeDirection.*boardDirection"):
        _canon(_raw(scope=scope, type_=type_, direction=token, **extra))


@pytest.mark.parametrize("key,scope", [("nodeDirection", "BASE"), ("boardDirection", "SYSTEM")])
def test_downlink_pt_is_refused(key, scope):
    with pytest.raises(ChannelValidationError, match="`downlink_pt` is removed.*uplink"):
        _canon(_raw(scope=scope, **{key: "downlink_pt"}))


@pytest.mark.parametrize("key,scope", [("nodeDirection", "BASE"), ("boardDirection", "SYSTEM")])
def test_both_pt_is_refused(key, scope):
    with pytest.raises(ChannelValidationError, match="`both_pt` is removed"):
        _canon(_raw(scope=scope, **{key: "both_pt"}))


# =============================================================================
# R2, R4: which scope writes which direction
# =============================================================================

@pytest.mark.parametrize("token", ["uplink", "downlink", "both"])
def test_a_base_channel_refuses_board_direction(token):
    with pytest.raises(ChannelValidationError, match="BASE.*boardDirection|boardDirection.*BASE"):
        _canon(_raw(boardDirection=token))


def test_a_both_or_base_channel_refuses_board_direction_too():
    """The OR stays shared between the boards, and it is derived from `nodeDirection: both_or`."""
    with pytest.raises(ChannelValidationError, match="boardDirection"):
        _canon(_raw(type_="digital", nodeDirection="both_or", boardDirection="both_or"))


def test_a_system_channel_writes_board_direction():
    (ch,) = _canon(_raw(scope="SYSTEM", boardDirection="uplink"))
    assert ch.direction == UP


def test_a_system_channel_needs_board_direction():
    with pytest.raises(ChannelValidationError, match="boardDirection"):
        _canon(_raw(scope="SYSTEM"))


def test_a_system_channel_refuses_node_direction():
    with pytest.raises(ChannelValidationError, match="nodeDirection"):
        _canon(_raw(scope="SYSTEM", boardDirection="uplink", nodeDirection="uplink"))


@pytest.mark.parametrize("key", ["nodeDirection", "boardDirection"])
def test_a_board_channel_writes_no_direction(key):
    with pytest.raises(ChannelValidationError, match=key):
        _canon(_raw(scope="BOARD", type_="digital", **{key: "none"}))


def test_a_board_channel_without_direction_is_valid():
    (ch,) = _canon(_raw(scope="BOARD", type_="digital"))
    assert ch.direction == NONE


# =============================================================================
# R3: no node direction on the BASE of a machine type
# =============================================================================

def test_the_base_of_a_machine_type_refuses_node_direction(tmp_path):
    chs = _canon(_raw("BRAKE_BUS", nodeDirection="downlink"))
    with pytest.raises(GeneratorError, match="BRAKE_BUS.*nodeDirection|nodeDirection.*BRAKE_BUS"):
        generate(chs, _ctx(), tmp_path)


# =============================================================================
# R2: betweenBoards
# =============================================================================

@pytest.mark.parametrize("role,expected", [("main", UP), ("ext", DOWN), ("remote", NONE)])
def test_a_base_channel_is_broadcast_from_the_main_board(role, expected):
    (ch,) = _canon(_raw())
    assert between_boards(ch, role) == expected


@pytest.mark.parametrize("role", ["main", "ext"])
def test_a_both_or_base_channel_is_shared_by_every_board(role):
    (ch,) = _canon(_raw(type_="digital", nodeDirection="both_or"))
    assert between_boards(ch, role) == BOTH


@pytest.mark.parametrize("token,expected", [("uplink", UP), ("downlink", DOWN), ("both", BOTH), ("none", NONE)])
@pytest.mark.parametrize("role", ["main", "ext"])
def test_a_system_channel_keeps_its_board_direction(token, expected, role):
    (ch,) = _canon(_raw(scope="SYSTEM", boardDirection=token))
    assert between_boards(ch, role) == expected


@pytest.mark.parametrize("role", ["main", "ext", "remote"])
def test_a_board_channel_has_no_direction_between_boards(role):
    (ch,) = _canon(_raw(scope="BOARD", type_="digital"))
    assert between_boards(ch, role) == NONE


def test_generated_arrays_of_a_main_board_and_of_an_extension(tmp_path):
    chs = _canon(_raw("THROTTLE"), _raw("RUNLEVEL_X", scope="SYSTEM", boardDirection="uplink"),
                 _raw("LOCAL_X", scope="BOARD", type_="digital"))
    main, ext = tmp_path / "main", tmp_path / "ext"
    generate(chs, _ctx("IS_MAINBOARD"), main, node_mode=True)
    generate(chs, _ctx(), ext, node_mode=True)
    assert ".betweenNodes = Direction::None, .betweenBoards = Direction::Uplink" in _flow_line(main, "THROTTLE")
    assert ".betweenNodes = Direction::None, .betweenBoards = Direction::Downlink" in _flow_line(ext, "THROTTLE")
    assert ".betweenNodes = Direction::None, .betweenBoards = Direction::Uplink" in _flow_line(main, "RUNLEVEL_X")
    assert ".betweenNodes = Direction::None, .betweenBoards = Direction::None" in _flow_line(ext, "LOCAL_X")


def test_a_single_board_env_is_the_main_board_of_its_node(tmp_path):
    generate(_canon(_raw("THROTTLE")), _ctx(), tmp_path)           # no flag, not in node mode
    assert ".betweenBoards = Direction::Uplink" in _flow_line(tmp_path, "THROTTLE")


# =============================================================================
# R5: the main board
# =============================================================================

def test_a_node_with_one_main_board_is_accepted():
    check_main_boards({None: _ctx("HAS_REMOTE", "IS_MAINBOARD"),    # the mother env is not a board
                       "mainboard": _ctx("IS_MAINBOARD", "HAS_REMOTE", "HAS_REMOTE_PS4"),
                       "extboard": _ctx()})


@pytest.mark.parametrize("flag", ["HAS_REMOTE", "HAS_REMOTE_PS4", "HAS_COUPLER_SOCKET_TEST_COUPLER",
                                  "HAS_COUPLER_PLUG_TEST_COUPLER"])
def test_an_extension_refuses_what_belongs_to_the_main_board(flag):
    with pytest.raises(GeneratorError, match=f"extboard.*{flag}"):
        check_main_boards({"mainboard": _ctx("IS_MAINBOARD"), "extboard": _ctx(flag)})


def test_two_main_boards_are_refused():
    with pytest.raises(GeneratorError, match="mainboard.*extboard|extboard.*mainboard"):
        check_main_boards({"mainboard": _ctx("IS_MAINBOARD"), "extboard": _ctx("IS_MAINBOARD")})


def test_a_node_without_a_main_board_is_refused():
    with pytest.raises(GeneratorError, match="no main board"):
        check_main_boards({"a": _ctx(), "b": _ctx()})


def test_a_flag_that_only_looks_like_a_remote_flag_is_not_refused():
    check_main_boards({"mainboard": _ctx("IS_MAINBOARD"), "extboard": _ctx("HAS_REMOTELY_NOTHING")})


# =============================================================================
# R4, R7: the diffusion reads `boardDirection`
# =============================================================================

def _node(**boards):
    ctxs = {name: _ctx(*flags) for name, flags in boards.items()}
    return NodeContext(mother_env="mother", boards=ctxs, is_node=True)


def _system_parsed(*decls):
    return [(Path("sys.cb"), "channel_def", {"channels": list(decls)})]


def test_a_board_direction_is_mirrored_on_the_other_board():
    parsed = _system_parsed(_raw("SHARED", scope="SYSTEM", boardDirection="uplink", requires=["IS_MAINBOARD"]))
    out = diffuse_system_channels(parsed, _node(mainboard=["IS_MAINBOARD"], extboard=[]))
    (_, _, doc) = [e for e in out["extboard"] if e[2]["channels"][0]["id"] == "SHARED"][0]
    assert doc["channels"][0]["boardDirection"] == "downlink"
    assert "direction" not in doc["channels"][0]


def test_two_board_uplinks_are_a_conflict():
    parsed = _system_parsed(_raw("SHARED", scope="SYSTEM", boardDirection="uplink"))
    with pytest.raises(DiffusionConflictError):
        diffuse_system_channels(parsed, _node(mainboard=["IS_MAINBOARD"], extboard=[]))


# =============================================================================
# R8, R9: the links
# =============================================================================

def _coupler(*raws):
    return _canon(*raws)


def _link_of(coupler_chs, side, type_chs=()):
    node = inject_coupler_channels(list(type_chs), coupler_chs, "c", side)
    return compute_coupler_link("c", coupler_chs, node, side)


@pytest.mark.parametrize("token,socket_flow,plug_flow", [
    ("uplink", "to_peer", "from_peer"),
    ("downlink", "from_peer", "to_peer"),
    ("both", "both", "both"),
])
def test_the_flow_of_a_link_comes_from_the_coupler_alone(token, socket_flow, plug_flow):
    coupler = _coupler(_raw("X", nodeDirection=token))
    assert _link_of(coupler, "socket", _canon(_raw("X"))).channels[0].flow == socket_flow
    assert _link_of(coupler, "plug", _canon(_raw("X"))).channels[0].flow == plug_flow


def test_a_both_or_channel_of_a_coupler_is_shared():
    coupler = _coupler(_raw("FAIL", type_="digital", nodeDirection="both_or"))
    assert _link_of(coupler, "socket").channels[0].flow == "or"
    assert _link_of(coupler, "plug").channels[0].flow == "or"


def test_a_coupler_channel_nobody_emits_is_refused():
    coupler = _coupler(_raw("X", nodeDirection="none"))
    with pytest.raises(LinkError, match="X"):
        _link_of(coupler, "socket")


def test_the_node_channel_takes_its_direction_from_the_coupler():
    """The type declares no direction: the OR of its `both_or` channel comes from the coupler."""
    coupler = _coupler(_raw("FAIL", type_="digital", nodeDirection="both_or"))
    node = inject_coupler_channels(_canon(_raw("FAIL", type_="digital")), coupler, "c", "socket")
    (ch,) = node
    assert ch.direction_or == BOTH
    assert between_boards(ch, "ext") == BOTH


def test_the_remote_link_carries_the_inputs_only():
    inputs = _canon(_raw("THROTTLE_STICK", scope="BOARD", requires=["HAS_REMOTE"]))
    coupler = {"c": _coupler(_raw("BRAKE", nodeDirection="uplink"), _raw("TILT", nodeDirection="downlink"))}
    commands = remote_commands(inputs, coupler)
    assert [c.id for c in commands] == ["THROTTLE_STICK"]


def test_the_supported_couplers_agree_on_a_shared_name():
    a = _coupler(_raw("X", nodeDirection="uplink"))
    b = _coupler(_raw("X", type_="digital", nodeDirection="uplink"))
    with pytest.raises(LinkError, match="X"):
        check_supported_couplers({"a": a, "b": b})


def test_the_remote_keeps_its_inputs_and_not_the_base_of_the_type():
    chs = _canon(_raw("BRAKE_BUS"),
                 _raw("THROTTLE_STICK", scope="BOARD", requires=["HAS_REMOTE"]),
                 _raw("RUNLEVEL_X", scope="SYSTEM", boardDirection="uplink"))
    ids = {c.id for c in remote_channels(chs, "dumper_truck")}
    assert "THROTTLE_STICK" in ids
    assert "BRAKE_BUS" not in ids
