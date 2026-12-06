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
  R11 an extension takes the couplers of the main board: the main board broadcasts the
      BASE, so the channels a coupler brings are broadcast too and every board of the
      node has them (same contract); only the main board has the link, its local
      channels and its chain.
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
from scripts.combus_builder.parser import discover_and_parse
from scripts.combus_builder.flags import BuildContext
from scripts.combus_builder.generator import (
    GeneratorError,
    between_boards,
    check_main_boards,
    find_main_board,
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

@pytest.mark.parametrize("token", ["downlink", "uplink", "none"])
def test_the_base_of_a_machine_type_refuses_node_direction(tmp_path, token):
    """Whatever the word, `none` included: the field itself is refused, not only a direction it would give."""
    chs = _canon(_raw("BRAKE_BUS", nodeDirection=token))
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
    assert ".flow = { .betweenBoards = Direction::Uplink }" in _flow_line(main, "THROTTLE")
    assert ".flow = { .betweenBoards = Direction::Downlink }" in _flow_line(ext, "THROTTLE")
    assert ".flow = { .betweenBoards = Direction::Uplink }" in _flow_line(main, "RUNLEVEL_X")
    assert ".flow = { .betweenBoards = Direction::None }" in _flow_line(ext, "LOCAL_X")
    assert "betweenNodes" not in (main / "combus.cpp").read_text(encoding="utf-8")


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


# =============================================================================
# R11: the extensions take the couplers of the main board
# =============================================================================

SRC = Path(__file__).resolve().parents[3] / "src"
M_TRACTOR = {"IS_MACHINE", "MACHINE_TYPE_TEST_TRACTOR"}
M_TRAILER = {"IS_MACHINE", "MACHINE_TYPE_TEST_TRAILER"}
_TYPE_CACHE: dict = {}


def _node_outputs(type_dir, boards, root):
    """The files of every board of a node, as the hook generates them (diffusion, then one generate() per board)."""
    if type_dir not in _TYPE_CACHE:
        _TYPE_CACHE[type_dir] = discover_and_parse(project_root=SRC.parent, machine_type=type_dir)[2]
    ctxs = {b: BuildContext(buildroot=SRC, defines=frozenset(flags), defines_with_value={}, cppdefines_source="override")
            for b, flags in boards.items()}
    check_main_boards(ctxs)
    main_ctx = find_main_board(ctxs)
    diffused = diffuse_system_channels(_TYPE_CACHE[type_dir], NodeContext(mother_env="m", boards=ctxs, is_node=True))
    outs = {}
    for b in boards:
        outs[b] = root / b
        generate(canonize(diffused[b]).canonical_definitions, ctxs[b], outs[b], node_mode=True, main_ctx=main_ctx)
    return outs


def _ids_of(out):
    return (out / "combus_ids.h").read_text(encoding="utf-8")


def _md5_of(out, name):
    import re
    return re.search(r'"([0-9a-f]{32})"', (out / name).read_text(encoding="utf-8")).group(1)


def test_an_extension_has_the_coupler_channels_of_the_main_board(tmp_path):
    outs = _node_outputs("test_tractor", {
        "main": M_TRACTOR | {"IS_MAINBOARD", "HAS_COUPLER_SOCKET_TEST_COUPLER"},
        "ext": M_TRACTOR}, tmp_path)
    for channel in ("TEST_BRAKE_BUS", "TEST_TILT_ANGLE", "TEST_AXLE_LOAD", "TEST_COUPLED_FAIL"):
        assert channel in _ids_of(outs["ext"]), channel
    assert _md5_of(outs["ext"], "combus_base_md5.h") == _md5_of(outs["main"], "combus_base_md5.h")
    assert _md5_of(outs["ext"], "combus_system_md5.h") == _md5_of(outs["main"], "combus_system_md5.h")


def test_the_main_board_broadcasts_what_the_coupler_brings(tmp_path):
    """The tilt received from the plug is produced by the main board and received by the extension; the shared fault is shared."""
    outs = _node_outputs("test_tractor", {
        "main": M_TRACTOR | {"IS_MAINBOARD", "HAS_COUPLER_SOCKET_TEST_COUPLER"},
        "ext": M_TRACTOR}, tmp_path)
    main, ext = _flows_of(outs["main"]), _flows_of(outs["ext"])
    assert (main["TEST_TILT_ANGLE"], ext["TEST_TILT_ANGLE"]) == (UP_, DOWN_)
    assert (main["TEST_BRAKE_BUS"], ext["TEST_BRAKE_BUS"]) == (UP_, DOWN_)
    assert (main["TEST_COUPLED_FAIL"], ext["TEST_COUPLED_FAIL"]) == (BOTH_, BOTH_)


UP_, DOWN_, BOTH_ = "Uplink", "Downlink", "Both"


def _flows_of(out):
    import re
    flows = {}
    for line in (out / "combus.cpp").read_text(encoding="utf-8").splitlines():
        m = re.search(r"\.betweenBoards = Direction::(\w+) \}.*// (\w+)$", line)
        if m:
            flows[m.group(2)] = m.group(1)
    return flows


def test_only_the_main_board_has_the_link_the_local_channels_and_the_chain_flags(tmp_path):
    outs = _node_outputs("test_tractor", {
        "main": M_TRACTOR | {"IS_MAINBOARD", "HAS_COUPLER_SOCKET_TEST_COUPLER", "HAS_REMOTE"},
        "ext": M_TRACTOR}, tmp_path)
    main_links = (outs["main"] / "combus_peer_links.h").read_text(encoding="utf-8")
    ext_links = (outs["ext"] / "combus_peer_links.h").read_text(encoding="utf-8")
    assert "namespace TestCoupler {" in main_links
    assert "namespace TestCoupler {" not in ext_links and "kRemoteLink" not in ext_links
    assert "TEST_COUPLER_CMD" in _ids_of(outs["main"]) and "TEST_COUPLER_CMD" not in _ids_of(outs["ext"])


def test_the_plug_side_is_inherited_as_it_is_on_the_main_board(tmp_path):
    outs = _node_outputs("test_trailer", {
        "main": M_TRAILER | {"IS_MAINBOARD", "HAS_COUPLER_PLUG_TEST_COUPLER"},
        "ext": M_TRAILER}, tmp_path)
    assert _md5_of(outs["ext"], "combus_base_md5.h") == _md5_of(outs["main"], "combus_base_md5.h")
    assert _md5_of(outs["ext"], "combus_system_md5.h") == _md5_of(outs["main"], "combus_system_md5.h")


def test_a_passive_coupler_of_the_main_board_adds_nothing_to_the_extension(tmp_path):
    outs = _node_outputs("test_tractor", {
        "main": M_TRACTOR | {"IS_MAINBOARD", "HAS_COUPLER_SOCKET_TEST_TOOL"},
        "ext": M_TRACTOR}, tmp_path)
    assert "TEST_TOOL_" in _ids_of(outs["main"]) and "TEST_TOOL_" not in _ids_of(outs["ext"])
    assert _md5_of(outs["ext"], "combus_base_md5.h") == _md5_of(outs["main"], "combus_base_md5.h")


def test_an_extension_of_a_node_without_a_coupler_gets_none(tmp_path):
    outs = _node_outputs("test_tractor", {"main": M_TRACTOR | {"IS_MAINBOARD"}, "ext": M_TRACTOR}, tmp_path)
    assert "TEST_TILT_ANGLE" not in _ids_of(outs["ext"])
    assert _md5_of(outs["ext"], "combus_base_md5.h") == _md5_of(outs["main"], "combus_base_md5.h")


def test_the_couplers_of_every_extension_are_those_of_the_main_board(tmp_path):
    outs = _node_outputs("test_tractor", {
        "e1": M_TRACTOR, "main": M_TRACTOR | {"IS_MAINBOARD", "HAS_COUPLER_SOCKET_TEST_COUPLER"}, "e2": M_TRACTOR}, tmp_path)
    assert _ids_of(outs["e1"]) == _ids_of(outs["e2"])
    assert "TEST_TILT_ANGLE" in _ids_of(outs["e1"])
    assert _md5_of(outs["e1"], "combus_system_md5.h") == _md5_of(outs["e2"], "combus_system_md5.h") == _md5_of(outs["main"], "combus_system_md5.h")
