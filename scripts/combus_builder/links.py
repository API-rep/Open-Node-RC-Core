#!/usr/bin/env python3
"""
combus_builder/links.py — links between nodes.

The contract of a link is a COUPLER, the norm of the link, like a standard
plug (src/core/config/couplers/<name>/*.cb).  A node is a machine (IS_MACHINE)
or a remote (IS_REMOTE); a machine declares, per coupler, its side:

  - `-D HAS_COUPLER_SOCKET_<NAME>`: it has the socket, it carries (0 to n);
  - `-D HAS_COUPLER_PLUG_<NAME>`: it has the plug, it is carried (0 or 1).

The role of a node on a link is the side of its coupler, never a nature of
the node (a towed trommel is carried when hitched, stand-alone otherwise).
The builder reads the coupler apart (it never enters the ComBus by discovery)
and:

  - full contract: the frame of the link is every channel of the coupler;
  - a coupler is a brick of the machine: its `nodeDirection` is the one of
    the socket side, the hub of the star (machine-centric: `uplink` the value
    the machine computes and sends to the plug side, `downlink` received from
    it, `both_or` shared fault); the coupler alone says who emits, the BASE of
    the machine type writes no direction;
  - injection: the ComBus of the coupler merges into the ComBus of the node;
    a channel of the coupler unknown to the machine type is added at its safe
    value (an absent function stays safe): as written on the socket side,
    its side of the plug on the plug side (see _plug_view);
  - a channel of the same name in the machine type agrees on type, value and
    zeroAt, and takes the direction of the coupler (the type writes none); a
    channel of the coupler nobody emits is an error; one source per channel on
    the node (check_single_source, both_or excepted);
  - the common frame is sorted: analog then digital, stable before candidate,
    then the name (never the theme);
  - passive coupler: a coupler without link channel, only its
    local channels (a tool coupled by hand, a tiltable bucket): a local
    instance of the coupler, no link, no ComPeerLink; on the socket side only;
  - local channels: a channel of the coupler that requires the
    flag of one side of this coupler (HAS_COUPLER_SOCKET_<NAME> or
    HAS_COUPLER_PLUG_<NAME>) belongs to that side only (the button, the
    latched command, an engaged switch...): injected as written (the filter
    of `requires` keeps it on its side only), never on the link (neither in
    the frame nor in the MD5); its name starts with the name of the coupler
    (several couplers on one machine never clash); it is BOARD, or SYSTEM
    when it comes from another board of the node, never BASE (an input from
    the remote belongs to the input contract of the machine type); a link
    channel is BASE;
  - machine type: <type>.mtype lists the couplers the type supports;
    an instance needs its support; the remote link carries only what the remote
    sends (the inputs of the type only: a coupler adds no command, see
    remote_commands()), with its own MD5: the same with or without the coupler; names are generic
    and shared between couplers (one channel, no more bytes), local channels
    are prefixed;
  - the MD5 of the link carries the coupler and the side: each side announces
    MD5(coupler + its side) and expects MD5(coupler + the other side), so two
    sockets (or two plugs) linked by mistake refuse each other.

Each node then has a table from its ComBus to the common frame
(combus_peer_links.h, emitted by generator.generate()).
"""

from __future__ import annotations

import hashlib
import json
from dataclasses import dataclass, field, replace
from pathlib import Path

import yaml

from .canon import canonize
from .canon.channels import REMOTE_INPUT_FLAG, ChannelDefinition
from .catalogue import MODEL_FIELDS, check_no_local_base, load_pack, picked_documents
from .parser import CONFIG_EXTENSIONS, parse_yaml_file

SOCKET_FLAG_PREFIX = "HAS_COUPLER_SOCKET_"   # the side that carries (0 to n)
PLUG_FLAG_PREFIX = "HAS_COUPLER_PLUG_"       # the side that is carried (0 or 1)
REMOVED_PEER_FLAG_PREFIX = "COMBUS_PEER_"    # replaced by the couplers, refused explicitly

# Category of a node: exactly one per env.  A machine is a compiled node that
# is driven; a remote is a node that drives.  The place
# of a machine in the star is the side of each of its couplers, not a nature.
NODE_CATEGORIES = ("IS_MACHINE", "IS_REMOTE")

SOCKET, PLUG = "socket", "plug"               # the two sides of a coupler, the role of a node on its link
REMOTE_LINK_PREFIX = "remote_"                # the link machine <-> remote, per machine type

# The board that acquires the commands of the machine: the inputs of the type
# (BOARD, `requires: [HAS_REMOTE]`) exist on it only, and so does the remote link.
REMOTE_FLAG = REMOTE_INPUT_FLAG

_UP, _DOWN = "uplink", "downlink"
_SWAP = {_UP: _DOWN, _DOWN: _UP}


class LinkError(Exception):
    """A link between two nodes cannot be built (contract conflict)."""


@dataclass(frozen=True)
class LinkChannel:
    """One channel of the common frame of a link."""
    id: str
    type: str                 # "analog" | "digital"
    candidate: bool
    value: str                # rendered default value (C++ literal), the safe value of the coupler
    flow: str                 # "to_peer" | "from_peer" | "both" | "or"
    token: str                # surface direction in the coupler, socket view (for the MD5)
    zero_at_neutral: bool = False  # logical zero at CbusNeutral, the same on both sides


@dataclass
class LinkSet:
    """The channel set of a link through a coupler, in wire order."""
    coupler: str
    role: str                 # SOCKET | PLUG: the side of this node on the link
    channels: list[LinkChannel] = field(default_factory=list)


# =============================================================================
# Category, sides and second reading
# =============================================================================

def _define_names(ctx_or_defines) -> set[str]:
    if hasattr(ctx_or_defines, "defines"):
        return set(ctx_or_defines.defines) | set(getattr(ctx_or_defines, "defines_with_value", {}) or {})
    return set(ctx_or_defines)


def coupler_sides(ctx_or_defines) -> dict[str, str]:
    """Couplers declared by the node and their side ({name: SOCKET | PLUG}), names as directory names.

    LinkError when a coupler is declared on both sides (a node never carries
    itself) or when the node has more than one plug (it is carried by one at
    a time).
    """
    names = _define_names(ctx_or_defines)
    sockets = {n[len(SOCKET_FLAG_PREFIX):].lower() for n in names if n.startswith(SOCKET_FLAG_PREFIX)}
    plugs = {n[len(PLUG_FLAG_PREFIX):].lower() for n in names if n.startswith(PLUG_FLAG_PREFIX)}
    both = sorted(sockets & plugs)
    if both:
        raise LinkError(f"coupler {both[0]!r} declared on both sides: a node never carries itself")
    if len(plugs) > 1:
        raise LinkError(f"several plugs ({', '.join(sorted(plugs))}): a node is carried by one coupler at a time")
    sides = {name: SOCKET for name in sockets}
    sides.update({name: PLUG for name in plugs})
    return dict(sorted(sides.items()))


def node_category(defines) -> str:
    """Category of the node (IS_MACHINE or IS_REMOTE), checked against its couplers; LinkError if wrong."""
    names = _define_names(defines)
    removed = sorted(d for d in names if d.startswith(REMOVED_PEER_FLAG_PREFIX))
    if removed:
        raise LinkError(f"{', '.join(removed)}: COMBUS_PEER_<TYPE> is removed, "
                        f"declare the side of the coupler (-D {SOCKET_FLAG_PREFIX}<NAME> or {PLUG_FLAG_PREFIX}<NAME>)")
    found = sorted(n for n in NODE_CATEGORIES if n in names)
    if not found:
        raise LinkError(f"no category set (expected exactly one of {', '.join(NODE_CATEGORIES)})")
    if len(found) > 1:
        raise LinkError(f"several categories set ({', '.join(found)}): a node is a machine or a remote")
    category = found[0]
    sides = coupler_sides(names)
    if category == "IS_REMOTE" and sides:
        raise LinkError(f"IS_REMOTE carries no coupler ({', '.join(sides)}): a remote drives, it is not coupled")
    return category


def _folder_channels(folder: Path, extra=()) -> list[ChannelDefinition]:
    """The channels of every configuration file of a folder, read apart from the discovery.

    `extra`: parsed documents added to the folder's own (the models a type or a coupler picks).
    """
    files = sorted(p for p in folder.rglob("*") if p.suffix.lower() in CONFIG_EXTENSIONS)
    own = [parse_yaml_file(p) for p in files]
    check_no_local_base(own)                       # a BASE channel is a model: picked, never defined here
    return canonize(own + list(extra)).canonical_definitions


def load_type_base_channels(buildroot: Path, type_dir: str) -> list[ChannelDefinition]:
    """Read the BASE channels (the models its .mtype picks) and the inputs of a machine type apart (tests and diagnostics)."""
    folder = Path(buildroot) / "core" / "config" / "machines" / type_dir
    if not folder.is_dir():
        raise LinkError(f"machine type {type_dir!r}: no profile folder {folder}")
    base = load_machine_type_config(buildroot, type_dir).base
    picked = picked_documents(buildroot, [(name, {}) for name in base])
    return [ch for ch in _folder_channels(folder, picked) if ch.scope == "BASE" or is_remote_input(ch)]


def _side_flags(name: str) -> frozenset[str]:
    return frozenset({SOCKET_FLAG_PREFIX + name.upper(), PLUG_FLAG_PREFIX + name.upper()})


def is_local_channel(ch: ChannelDefinition, name: str) -> bool:
    """A local channel of the coupler `name`: it requires the flag of one of its sides, never on the link."""
    return bool(ch.requires & _side_flags(name))


def is_passive_coupler(coupler_chs, name: str) -> bool:
    """A passive coupler: no link channel, only local channels."""
    return all(is_local_channel(ch, name) for ch in coupler_chs)


def load_coupler_channels(buildroot: Path, name: str) -> list[ChannelDefinition]:
    """Read the channels of a coupler apart: link channels BASE, local channels prefixed by the coupler."""
    folder = Path(buildroot) / "core" / "config" / "couplers" / name
    if not folder.is_dir():
        raise LinkError(f"coupler {name!r}: no folder {folder}")
    descriptor = folder / f"{name}.coupler"
    picks = []
    if descriptor.is_file():
        data = yaml.safe_load(descriptor.read_text(encoding="utf-8")) or {}
        unknown = set(data) - {"base"}
        if unknown:
            raise LinkError(f"{descriptor.name}: unknown field(s) {sorted(unknown)}")
        picks = parse_picks(data.get("base"), descriptor, allowed=("nodeDirection",), required=("nodeDirection",),
                            buildroot=buildroot)
    channels = _folder_channels(folder, picked_documents(buildroot, picks))
    if not channels:
        raise LinkError(f"coupler {name!r}: no channel in {folder} (a passive coupler has at least its local channels)")
    prefix = name.upper() + "_"
    for ch in channels:
        sides = ch.requires & _side_flags(name)
        if len(sides) > 1:
            raise LinkError(f"coupler {name!r}: channel {ch.id!r} requires both sides, a local channel "
                            f"belongs to one side")
        if sides:
            if not ch.id.startswith(prefix):
                raise LinkError(f"coupler {name!r}: local channel {ch.id!r} must start with {prefix} "
                                f"(several couplers on one machine never clash)")
            if ch.scope not in ("BOARD", "SYSTEM"):
                raise LinkError(f"coupler {name!r}: local channel {ch.id!r} is {ch.scope}, a local channel "
                                f"is BOARD or SYSTEM (an input from the remote belongs to the machine type)")
            continue
        if ch.scope != "BASE":
            raise LinkError(f"coupler {name!r}: channel {ch.id!r} is {ch.scope}, a link channel is BASE "
                            f"(a local channel requires {SOCKET_FLAG_PREFIX}{name.upper()} or "
                            f"{PLUG_FLAG_PREFIX}{name.upper()})")
    return channels


# =============================================================================
# Injection
# =============================================================================

def _token(ch: ChannelDefinition) -> str:
    """Surface direction token of a canonical channel (uplink, both_or, ...)."""
    d = ch.direction | ch.direction_or
    base = {frozenset({_UP}): "uplink", frozenset({_DOWN}): "downlink",
            frozenset({_UP, _DOWN}): "both"}.get(frozenset(d), "none")
    return base + ("_or" if ch.direction_or else "")


def _plug_view(ch: ChannelDefinition) -> ChannelDefinition:
    """A channel of a coupler (written from the socket side) seen from the plug side.

    The socket side emits it (`uplink`): the plug side receives it
    (`downlink`).  The socket side receives it (`downlink`): the plug side
    emits it (`uplink`).  `both` stays; the OR directions swap.
    """
    if ch.direction_or:
        seen = replace(ch, direction_or=frozenset(_SWAP[d] for d in ch.direction_or))
    elif ch.direction == frozenset({_UP}):
        seen = replace(ch, direction=frozenset({_DOWN}))
    elif ch.direction == frozenset({_DOWN}):
        seen = replace(ch, direction=frozenset({_UP}))
    else:
        seen = ch
    raw = dict(ch.raw)
    raw["nodeDirection"] = _token(seen)
    return replace(seen, raw=raw)


def inject_coupler_channels(channels, coupler_chs, name: str, side: str) -> list[ChannelDefinition]:
    """The channels of the node, plus the channels of the coupler `name` it does not declare.

    The ComBus of the coupler merges into the ComBus of the node: a channel
    unknown to the machine type is added at its safe value, nobody writes it
    (an absent function stays safe).  As written on the socket side, its side
    of the plug on the plug side; a local channel as written.  A channel the
    node declares keeps its declaration, and takes the direction of the
    coupler, which the BASE of a machine type never writes (a `both_or`
    channel stays shared by OR between the boards); compute_coupler_link()
    checks the agreement of the rest.
    """
    sided = {ch.id: (ch if (side == SOCKET or is_local_channel(ch, name)) else _plug_view(ch)) for ch in coupler_chs}
    known = {ch.id for ch in channels}
    merged = []
    for ch in channels:
        c = sided.get(ch.id)
        if c is not None and ch.scope == "BASE" and not is_local_channel(c, name):
            ch = replace(ch, direction=c.direction, direction_or=c.direction_or)
        merged.append(ch)
    return merged + [c for cid, c in sided.items() if cid not in known]


# =============================================================================
# Remote
# =============================================================================

def is_remote_input(ch: ChannelDefinition) -> bool:
    """An input of the machine type: BOARD, created by HAS_REMOTE on the board that acquires the commands."""
    return ch.scope == "BOARD" and REMOTE_FLAG in ch.requires


def _remote_input_view(ch: ChannelDefinition) -> ChannelDefinition:
    """An input of the machine type seen from the remote: a BASE channel it sends (`uplink`), always there."""
    raw = {k: v for k, v in ch.raw.items() if k not in ("requires", "safeAtInit")}   # a policy of the machine
    raw["scope"], raw["nodeDirection"] = "BASE", "uplink"
    return replace(ch, scope="BASE", direction=frozenset({_UP}), requires=frozenset(), raw=raw)


def remote_channels(channels, machine_type: str) -> list[ChannelDefinition]:
    """The ComBus of a remote driving `machine_type`.

    The inputs of the machine type, which the remote sends
    (_remote_input_view); never the BASE of the type (the machine computes
    it, the remote has no mirror of it); the other SYSTEM and BOARD channels
    of the machine type stay inside the machine; the other channels (core,
    remote) are kept.  The contract of the link is its own MD5
    (compute_remote_link).
    """
    from .machine_type import is_machine_type_path

    out = []
    for ch in channels:
        if is_remote_input(ch):
            out.append(_remote_input_view(ch))
        elif ch.scope == "BASE":
            continue
        elif not is_machine_type_path(ch.source_path, [machine_type]):
            out.append(ch)
    return out


# =============================================================================
# Machine type configuration and contract with the remote
# =============================================================================

@dataclass(frozen=True)
class MachineTypeConfig:
    """The couplers a machine type supports and the BASE models it picks (<type>.mtype), its contract."""
    socket: tuple[str, ...] = ()
    plug: tuple[str, ...] = ()
    base: tuple[str, ...] = ()      # the models of the catalogue the type picks (catalogue.py)


def _check_params(where: Path, what: str, params: dict, allowed: tuple[str, ...], required: tuple[str, ...]) -> None:
    """The parameters of a choice: never a field of the model, only those allowed, the required ones present."""
    for key in params:
        if key in MODEL_FIELDS:
            raise LinkError(f"{where.name}: `base` entry {what}: `{key}` is the model's, a choice redefines nothing of it")
        if key not in allowed:
            raise LinkError(f"{where.name}: `base` entry {what}: `{key}` is not accepted here "
                            f"(allowed: {', '.join(allowed) or 'none'})")
    for key in required:
        if key not in params:
            raise LinkError(f"{where.name}: `base` entry {what}: `{key}` is required")


def parse_picks(entries, where: Path, *, allowed: tuple[str, ...] = (), required: tuple[str, ...] = (),
                buildroot: Path | None = None, origins: dict[str, str] | None = None):
    """The `base` section of a .mtype or of a .coupler: [(model id, {parameters})].

    An entry is a model name, `{ id: NAME, <parameter>: ... }`, or a pack, `{ set: NAME,
    <parameter>: ... }`, unfolded at its place (catalogue.load_pack()).  `allowed` lists the
    parameters of the use (a coupler's `nodeDirection`), `required` those that must be
    written; a pack gives its own `nodeDirection` as a default.

    The order is the order of the choices; a model already present (named directly, or
    brought by a pack above) keeps its first place: a model named directly and by a pack is
    one channel.  Refused (LinkError): a section that is not a list, an entry that is
    neither a name, nor a mapping with an `id`, nor a pack; a model named directly twice; a
    pack twice; a model that comes twice with other parameters; a parameter that is not
    allowed here, one that is required and missing, and any field of the model itself (a
    choice redefines nothing of it).

    `origins`, optional: filled with where each model comes from, at its first place: `""`
    named directly, or the name of its pack (the trace of combus_opt.h, optional.py).
    """
    if entries is None:
        return []
    if not isinstance(entries, list):
        raise LinkError(f"{where.name}: `base` is a list of model names, got {type(entries).__name__}")

    picks: list[tuple[str, dict]] = []
    params_of: dict[str, dict] = {}       # the parameters a model came with, at its first place
    direct: set[str] = set()              # the models named directly
    packs: set[str] = set()

    def add(name: str, params: dict, what: str, pack: str = "") -> None:
        if name in params_of:
            if params_of[name] != params:
                raise LinkError(f"{where.name}: `base`: model {name!r} comes twice with other parameters "
                                f"({params_of[name]} and {params}, {what})")
            return                        # already present: it keeps its first place
        params_of[name] = params
        picks.append((name, params))
        if origins is not None:
            origins[name] = pack

    for entry in entries:
        if isinstance(entry, dict) and "set" in entry:
            pack_name = entry["set"]
            if not isinstance(pack_name, str):
                raise LinkError(f"{where.name}: `base` entry {entry!r}: `set` is the name of a pack")
            if buildroot is None:
                raise LinkError(f"{where.name}: `base` entry {entry!r}: a pack needs the build root")
            if pack_name in packs:
                raise LinkError(f"{where.name}: `base`: pack {pack_name!r} taken twice")
            packs.add(pack_name)
            pack = load_pack(buildroot, pack_name)

            params = {k: v for k, v in entry.items() if k != "set"}
            if pack.node_direction is not None and "nodeDirection" in allowed and "nodeDirection" not in params:
                params["nodeDirection"] = pack.node_direction
            _check_params(where, f"set {pack_name!r}", params, allowed, required)

            for name in pack.channels:
                add(name, dict(params), f"pack {pack_name!r}", pack_name)
            continue

        if isinstance(entry, str):
            name, params = entry, {}
        elif isinstance(entry, dict) and isinstance(entry.get("id"), str):
            name = entry["id"]
            params = {k: v for k, v in entry.items() if k != "id"}
        else:
            raise LinkError(f"{where.name}: `base` entry {entry!r} must be a model name, `{{ id: NAME }}` or `{{ set: PACK }}`")
        if name in direct:
            raise LinkError(f"{where.name}: `base`: model {name!r} picked twice")
        direct.add(name)
        _check_params(where, repr(name), params, allowed, required)
        add(name, params, "named directly")
    return picks


def load_machine_type_config(buildroot: Path, type_dir: str) -> MachineTypeConfig:
    """Read core/config/machines/<type>/<type>.mtype; no file: no coupler supported."""
    path = Path(buildroot) / "core" / "config" / "machines" / type_dir / f"{type_dir}.mtype"
    if not path.is_file():
        return MachineTypeConfig()
    data = yaml.safe_load(path.read_text(encoding="utf-8")) or {}
    unknown = set(data) - {"couplers", "base"}
    if unknown:
        raise LinkError(f"{path.name}: unknown field(s) {sorted(unknown)}")
    couplers = data.get("couplers") or {}
    unknown = set(couplers) - {SOCKET, PLUG}
    if unknown:
        raise LinkError(f"{path.name}: couplers: unknown side(s) {sorted(unknown)}")
    base = tuple(name for name, _params in parse_picks(data.get("base"), path, buildroot=buildroot))
    return MachineTypeConfig(socket=tuple(couplers.get(SOCKET) or ()), plug=tuple(couplers.get(PLUG) or ()), base=base)


def _plug_sourced(coupler_chs, name: str) -> list[ChannelDefinition]:
    """Link channels the plug side sends (`downlink` written from the socket side)."""
    return [c for c in coupler_chs if not is_local_channel(c, name) and not c.direction_or
            and c.direction == frozenset({_DOWN})]


def _delivered_to_plug(coupler_chs, name: str) -> list[ChannelDefinition]:
    """Link channels a plug side receives (`uplink` written from the socket side)."""
    return [c for c in coupler_chs if not is_local_channel(c, name) and not c.direction_or
            and c.direction == frozenset({_UP})]


def check_supported_couplers(supported: dict) -> None:
    """Generic names, one meaning: LinkError otherwise.

    The same name in two couplers is one channel: same type, value and zeroAt.
    """
    from .generator import _render_value

    seen: dict[str, tuple[str, ChannelDefinition]] = {}
    for name, chs in supported.items():
        for c in chs:
            if is_local_channel(c, name):
                continue
            if c.id in seen:
                other, o = seen[c.id]
                if (o.type, _render_value(o, o.type), o.zero_at_neutral) != \
                        (c.type, _render_value(c, c.type), c.zero_at_neutral):
                    raise LinkError(f"channel {c.id!r}: couplers {other!r} and {name!r} disagree "
                                    f"(same name, one channel: same type, value and zeroAt)")
            else:
                seen[c.id] = (name, c)


def remote_commands(channels, supported: dict, plugs: dict | None = None) -> list[ChannelDefinition]:
    """What the remote sends, machine view: the only channels of the remote link.

    The inputs of the machine type (is_remote_input), never what a plug side
    sends, nor what the plug of this type receives (one source per channel;
    who commands a carried machine left stand-alone is an open question, WIP
    Remote firmware).  A coupler adds no command: the machine computes what
    it sends to the plug, from its inputs.
    """
    from_plug = {c.id for name, chs in supported.items() for c in _plug_sourced(chs, name)}
    from_plug |= {c.id for name, chs in (plugs or {}).items() for c in _delivered_to_plug(chs, name)}
    commands = {c.id: c for c in channels if is_remote_input(c) and c.id not in from_plug}
    return [commands[cid] for cid in sorted(commands)]


def compute_remote_link(machine_type: str, commands, side: str) -> LinkSet:
    """The link machine (SOCKET) <-> remote (PLUG): the commands, sent by the remote."""
    from .generator import _contract_value

    link = LinkSet(coupler=REMOTE_LINK_PREFIX + machine_type, role=side)
    for c in commands:
        link.channels.append(LinkChannel(id=c.id, type=c.type, candidate=c.candidate,
                                         value=_contract_value(c, c.type),
                                         flow="from_peer" if side == SOCKET else "to_peer",
                                         token=_token(c), zero_at_neutral=c.zero_at_neutral))
    link.channels.sort(key=lambda c: (0 if c.type == "analog" else 1, c.candidate, c.id))
    return link


# =============================================================================
# Link set
# =============================================================================

def _flow(c: ChannelDefinition, local_is_socket: bool) -> str:
    """Flow of one channel of a coupler on the link, for the local end; LinkError if it does not flow.

    `c` is the channel as the coupler writes it (the socket side).  The
    coupler alone says who emits: `uplink`, the socket side; `downlink`, the
    plug side; `both` and `both_or`, both; a `none` channel flows nowhere.
    """
    if c.direction_or:
        token = _token(c)
        if token == "both_or":
            return "or"
        socket_emits = token == "uplink_or"
    elif c.direction == frozenset({_UP, _DOWN}):
        return "both"
    elif c.direction == frozenset({_UP}):
        socket_emits = True
    elif c.direction == frozenset({_DOWN}):
        socket_emits = False
    else:
        raise LinkError(f"channel {c.id!r}: nobody emits it: every channel of a coupler must flow "
                        f"(write its `nodeDirection`)")
    return "to_peer" if socket_emits == local_is_socket else "from_peer"


def compute_coupler_link(name: str, coupler_chs, local_chs, side: str) -> LinkSet:
    """Channel set of the link through a coupler, in wire order: the full coupler.

    local_chs: the BASE channels of the node, coupler channels injected
    (inject_coupler_channels); side: SOCKET or PLUG, the side of this node.
    """
    from .generator import _contract_value

    if side not in (SOCKET, PLUG):
        raise LinkError(f"coupler {name!r}: unknown side {side!r}")
    local_is_socket = side == SOCKET
    local = {ch.id: ch for ch in local_chs if ch.scope == "BASE"}
    link = LinkSet(coupler=name, role=side)

    for c in sorted((ch for ch in coupler_chs if not is_local_channel(ch, name)), key=lambda ch: ch.id):
        a = local.get(c.id)
        if a is None:
            raise LinkError(f"coupler {name!r}: channel {c.id!r} missing from the node (not injected)")
        if a.type != c.type:
            raise LinkError(f"channel {c.id!r}: {a.type} in the node, {c.type} in the coupler {name!r}")
        va, vc = _contract_value(a, a.type), _contract_value(c, c.type)
        if va != vc:
            raise LinkError(f"channel {c.id!r}: default value {va} in the node, {vc} in the coupler {name!r}")
        if a.zero_at_neutral != c.zero_at_neutral:
            raise LinkError(f"channel {c.id!r}: zeroAt differs between the node and the coupler {name!r} "
                            f"(the two ends would read the same raw value differently)")
        link.channels.append(LinkChannel(id=c.id, type=c.type, candidate=c.candidate, value=vc,
                                         flow=_flow(c, local_is_socket), token=_token(c),
                                         zero_at_neutral=c.zero_at_neutral))

    link.channels.sort(key=lambda c: (0 if c.type == "analog" else 1, c.candidate, c.id))
    return link


def check_single_source(links: list[LinkSet]) -> None:
    """One source per channel on the node: received on one of its links at most (both_or excepted)."""
    sources: dict[str, list[str]] = {}
    for link in links:
        for c in link.channels:
            if c.flow in ("from_peer", "both"):
                sources.setdefault(c.id, []).append(link.coupler)
    for cid, couplers in sorted(sources.items()):
        if len(couplers) > 1:
            raise LinkError(f"channel {cid!r}: received from several links ({', '.join(couplers)}): "
                            f"one source per channel")


def link_md5(link: LinkSet, stable: bool = False, peer: bool = False) -> str:
    """MD5 of the link: the coupler and a side (stable: without the candidates).

    peer=False: the MD5 this node announces (its own side); peer=True: the MD5
    it expects from the other end (the other side).
    """
    role = link.role if not peer else (PLUG if link.role == SOCKET else SOCKET)
    entries = []
    for c in link.channels:
        if stable and c.candidate:
            continue
        entry = {"id": c.id, "type": c.type, "candidate": c.candidate, "value": c.value, "dir": c.token}
        if c.zero_at_neutral:                    # hashed only when neutral
            entry["zeroAt"] = "neutral"
        entries.append(entry)
    payload = {"coupler": link.coupler, "role": role, "channels": entries}
    return hashlib.md5(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest()


# =============================================================================
# C++ rendering
# =============================================================================

def _cpp_ident(name: str) -> str:
    return "".join(part.capitalize() for part in name.split("_"))


def _md5_array(name: str, md5_hex: str) -> str:
    return f"static constexpr uint8_t {name} = {{ {', '.join(f'0x{x:02X}u' for x in bytes.fromhex(md5_hex))} }};"


def render_peer_links_header(links: list[LinkSet], ids_header: str = "combus_ids.h",
                             inputs: tuple[list[str], list[str]] = ((), ()),
                             rest: tuple[list[str], list[str]] = ((), ())) -> str:
    """combus_peer_links.h: per coupler, the MD5 and the table ComBus -> common frame.

    `inputs`: the IDs of the inputs of the machine type on this board (analog,
    digital; is_remote_input()), emitted as kRemoteAnalogInputs and
    kRemoteDigitalInputs: what a command source may write.  Empty off the
    board that acquires the commands (nullptr, count 0).

    `rest`: those of the inputs a source must find at rest before it drives
    (`safeAtInit`, true by default), emitted as kRemoteAnalogRestInputs and
    kRemoteDigitalRestInputs.
    """
    body = [
        "/******************************************************************************",
        " * GENERATED FILE - DO NOT EDIT.",
        " *",
        " * Generated by scripts/combus_builder/links.py.",
        " * Links between nodes: for each coupler of the node (-D HAS_COUPLER_SOCKET_<NAME> or _PLUG_<NAME>),",
        " * the common frame of the link (the full coupler, wire order) and the table",
        " * from this node's ComBus to that frame.",
        " ******************************************************************************/",
        "",
        "#pragma once",
        "",
        "#include <stdint.h>",
        "",
        "#include <core/system/combus/protocol/link/combus_peer_link_defs.h>   // ComPeerLink",
        f'#include "{ids_header}"',
        "",
        "namespace combus {",
        "namespace peer {",
        "",
    ]
    if not links:
        body.append("// No coupler declared for this node.")
        body.append("")
    for link in links:
        ns = _cpp_ident(link.coupler)
        analog = [c for c in link.channels if c.type == "analog"]
        digital = [c for c in link.channels if c.type == "digital"]
        body.append(f"/// Link through the {link.coupler} coupler, this node on the {link.role} side.")
        body.append(f"namespace {ns} {{")
        body.append("/// MD5 announced by this node (its side), and expected from the other end (the other side).")
        body.append(_md5_array("kAnnouncedMd5[16]    ", link_md5(link, stable=True)))
        body.append(_md5_array("kAnnouncedMd5Next[16]", link_md5(link)))
        body.append(_md5_array("kExpectedMd5[16]     ", link_md5(link, stable=True, peer=True)))
        body.append(_md5_array("kExpectedMd5Next[16] ", link_md5(link, peer=True)))
        body.append(f"static constexpr uint8_t kAnalogCount        = {len(analog)}u;")
        body.append(f"static constexpr uint8_t kDigitalCount       = {len(digital)}u;")
        body.append(f"static constexpr uint8_t kStableAnalogCount  = {sum(1 for c in analog if not c.candidate)}u;")
        body.append(f"static constexpr uint8_t kStableDigitalCount = {sum(1 for c in digital if not c.candidate)}u;")
        body.append("/// Wire position -> local channel ID.")
        body.append(f"static constexpr uint8_t kAnalog[] = {{ "
                    f"{', '.join(f'static_cast<uint8_t>(AnalogComBusID::{c.id})' for c in analog) or '0u'} }};")
        body.append(f"static constexpr uint8_t kDigital[] = {{ "
                    f"{', '.join(f'static_cast<uint8_t>(DigitalComBusID::{c.id})' for c in digital) or '0u'} }};")
        body.append("/// Wire position -> this node receives it on this link (true) or sends it (false).")
        body.append(f"static constexpr bool kAnalogRx[] = {{ "
                    f"{', '.join('true' if c.flow in ('from_peer', 'both', 'or') else 'false' for c in analog) or 'false'} }};")
        body.append(f"static constexpr bool kDigitalRx[] = {{ "
                    f"{', '.join('true' if c.flow in ('from_peer', 'both', 'or') else 'false' for c in digital) or 'false'} }};")
        body.append("/// The link, for the ComDev of this coupler (ComDev::peer).")
        body.append("static constexpr ComPeerLink kLink = {")
        body.append(f'    .coupler   = "{link.coupler}",')
        body.append(f"    .role      = ComLinkRole::{link.role.upper()},")
        body.append("    .announced = { .stable = kAnnouncedMd5, .next = kAnnouncedMd5Next },")
        body.append("    .expected  = { .stable = kExpectedMd5,  .next = kExpectedMd5Next },")
        body.append("    .analog    = { .count = kAnalogCount,  .stableCount = kStableAnalogCount,  "
                    ".ids = kAnalog,  .rx = kAnalogRx },")
        body.append("    .digital   = { .count = kDigitalCount, .stableCount = kStableDigitalCount, "
                    ".ids = kDigital, .rx = kDigitalRx },")
        body.append("};")
        body.append(f"}} // namespace {ns}")
        body.append("")
    for link in links:
        if link.coupler.startswith(REMOTE_LINK_PREFIX):
            body.append("/// The link machine <-> remote of this node, whatever the machine type.")
            body.append(f"static constexpr const ComPeerLink& kRemoteLink = {_cpp_ident(link.coupler)}::kLink;")
            body.append("")
    body.append("/// Largest table of the links between nodes of this board, 0 without any: with the SYSTEM set,")
    body.append("/// it sizes the RX buffers of a link (ComLinkRuntime).")
    for kind in ("analog", "digital"):
        biggest = max((sum(1 for c in link.channels if c.type == kind) for link in links), default=0)
        body.append(f"static constexpr uint8_t kMaxLink{kind.capitalize()}Count = {biggest}u;")
    body.append("")
    body.append("/// The inputs of the machine type on this board (BOARD, HAS_REMOTE): what a command source may write.")
    for kind, enum, ids in (("Analog", "AnalogComBusID", inputs[0]), ("Digital", "DigitalComBusID", inputs[1])):
        if ids:
            body.append(f"static constexpr {enum} kRemote{kind}Inputs[] = {{ "
                        f"{', '.join(f'{enum}::{cid}' for cid in ids)} }};")
        else:
            body.append(f"static constexpr const {enum}* kRemote{kind}Inputs = nullptr;")
        body.append(f"static constexpr uint8_t kRemote{kind}InputCount = {len(ids)}u;")
    body.append("")
    body.append("/// The inputs a source must find at rest, all at once, before it drives (safeAtInit).")
    for kind, enum, ids in (("Analog", "AnalogComBusID", rest[0]), ("Digital", "DigitalComBusID", rest[1])):
        if ids:
            body.append(f"static constexpr {enum} kRemote{kind}RestInputs[] = {{ "
                        f"{', '.join(f'{enum}::{cid}' for cid in ids)} }};")
        else:
            body.append(f"static constexpr const {enum}* kRemote{kind}RestInputs = nullptr;")
        body.append(f"static constexpr uint8_t kRemote{kind}RestInputCount = {len(ids)}u;")
    body.append("")
    body += ["} // namespace peer", "} // namespace combus", "", "// EOF"]
    return "\n".join(body) + "\n"
