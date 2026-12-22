"""Monkey test of the generation: random nodes, random channels, random mistakes.

The builder is given nodes it was never tuned on, and must either refuse them with an
error of its own, or generate files that keep the rules of the directions
(doc/archives/2026-12 - ComBus directions.md):

  - the main board produces the whole BASE (`uplink`), the extensions receive it
    (`downlink`); a `both_or` channel is `both` everywhere; `betweenNodes` is gone;
  - a SYSTEM channel has the producer it declares and the mirror elsewhere;
  - every board of a node has the same BASE view and the same SYSTEM contract (MD5);
  - the same input gives the same bytes, in any order;
  - a wrong declaration (`direction`, `downlink_pt`, a direction of the wrong scope, a
    `nodeDirection` on the BASE of a type, a remote or a coupler on an extension, no
    main board, two) is always refused, never silently accepted;
  - nothing but a documented error comes out.

Two families, by seed parity: synthetic channels (any shape, any mistake), and the real
machine types of the repository on nodes of 1 to 4 boards.  Two more run on their own: the
links of a coupler, and the catalogue of BASE models picked by a type and by couplers.

COMBUS_MONKEY_SEEDS (default 120) and COMBUS_MONKEY_SEED0 (default 0) set the run.
"""

from __future__ import annotations

import os
import random
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.canon import ChannelError, canonize
from scripts.combus_builder.diffusion import DiffusionError, diffuse_system_channels
from scripts.combus_builder.flags import BuildContext
from scripts.combus_builder.generator import GeneratorError, check_main_boards, find_main_board, generate
from scripts.combus_builder.links import (
    LinkError,
    compute_coupler_link,
    inject_coupler_channels,
    link_md5,
    remote_channels,
    remote_commands,
)
from scripts.combus_builder.node_context import NodeContext
from scripts.combus_builder.links import load_coupler_channels, load_machine_type_config
from scripts.combus_builder.parser import discover_and_parse
from scripts.combus_builder.tests._cpp_compiler import find_cpp_compiler

SRC = REPO_ROOT / "src"
N_SEEDS = int(os.environ.get("COMBUS_MONKEY_SEEDS", "120"))
SEED0 = int(os.environ.get("COMBUS_MONKEY_SEED0", "0"))
SEEDS = [pytest.param(s, id=f"seed={s}") for s in range(SEED0, SEED0 + N_SEEDS)]

DOCUMENTED = (ChannelError, DiffusionError, GeneratorError, LinkError)
UP, DOWN, BOTH, NONE = "Uplink", "Downlink", "Both", "None"


# =============================================================================
# Reading what was generated
# =============================================================================

def _flows(out: Path) -> dict[str, str]:
    """{channel id: betweenBoards} of combus.cpp."""
    flows = {}
    for line in (out / "combus.cpp").read_text(encoding="utf-8").splitlines():
        m = re.search(r"\.betweenBoards = Direction::(\w+) \}.*// (\w+)$", line)
        if m:
            flows[m.group(2)] = m.group(1)
    return flows


def _ids(out: Path, name: str) -> list[str]:
    return re.findall(r"^\s+(\w+) = \d+,$", (out / name).read_text(encoding="utf-8"), re.M)


def _md5(out: Path, name: str) -> str:
    return re.search(r'"([0-9a-f]{32})"', (out / name).read_text(encoding="utf-8")).group(1)


def _all_bytes(out: Path) -> dict[str, bytes]:
    return {p.name: p.read_bytes() for p in sorted(out.iterdir()) if p.is_file()}


def _ctx(flags, buildroot=SRC) -> BuildContext:
    return BuildContext(buildroot=buildroot, defines=frozenset(flags), defines_with_value={},
                        cppdefines_source="override")


# =============================================================================
# The pipeline of a node, as the hook runs it
# =============================================================================

def _generate_node(parsed, boards: dict[str, set[str]], root: Path) -> dict[str, Path]:
    """Diffusion, then per-board canonisation and generation.  {board: out dir}."""
    ctxs = {b: _ctx(f) for b, f in boards.items()}
    outs = {}
    if len(boards) == 1:
        (b,) = boards
        out = root / b
        generate(canonize(parsed).canonical_definitions, ctxs[b], out)
        return {b: out}
    check_main_boards(ctxs)
    main_ctx = find_main_board(ctxs)
    diffused = diffuse_system_channels(parsed, NodeContext(mother_env="m", boards=ctxs, is_node=True))
    for b in boards:
        out = root / b
        generate(canonize(diffused[b]).canonical_definitions, ctxs[b], out, node_mode=True, main_ctx=main_ctx)
        outs[b] = out
    return outs


# =============================================================================
# The independent oracle of the node rules (what the owner validated)
# =============================================================================

def _node_error_expected(boards: dict[str, set[str]]) -> bool:
    mains = [b for b, f in boards.items() if "IS_MAINBOARD" in f]
    if len(boards) < 2:
        return False
    if len(mains) != 1:
        return True
    for b, f in boards.items():
        if b != mains[0] and any(x == "HAS_REMOTE" or x.startswith(("HAS_REMOTE_", "HAS_COUPLER_")) for x in f):
            return True
    return False


# =============================================================================
# Family 1: synthetic channels
# =============================================================================

TOKENS_ANALOG = ["uplink", "downlink", "both", "none"]
TOKENS_DIGITAL = TOKENS_ANALOG + ["uplink_or", "downlink_or", "both_or"]


def _raw(cid, scope, type_, **fields):
    raw = {"id": cid, "infoName": cid.lower(), "type": type_, "scope": scope, "theme": "core",
           "value": "low" if type_ == "digital" else "CbusNeutral"}
    raw.update(fields)
    return raw


def _synthetic(rng: random.Random):
    """(boards, raw declarations, canon_invalid, base_direction, expected producers)."""
    n = rng.randint(2, 4)
    names = [f"b{i}" for i in range(n)]
    main = rng.choice(names)
    boards = {b: {f"IS_{b.upper()}"} | ({"IS_MAINBOARD"} if b == main else set()) for b in names}
    if rng.random() < 0.12:                                   # a mistake on the main board
        boards[rng.choice(names)] ^= {"IS_MAINBOARD"}
    if rng.random() < 0.12:                                   # a remote, or a coupler, on any board / on an extension
        boards[rng.choice(names)].add(rng.choice(["HAS_REMOTE", "HAS_REMOTE_PS4"]))
    if rng.random() < 0.08:
        boards[rng.choice([b for b in names if b != main])].add("HAS_COUPLER_SOCKET_X")

    decls, canon_invalid, base_direction = [], False, False
    system = {}                                               # id -> {board: token}
    for i in range(rng.randint(3, 14)):
        scope = rng.choice(["BASE", "SYSTEM", "SYSTEM", "BOARD"])
        type_ = rng.choice(["analog", "digital"])
        tokens = TOKENS_DIGITAL if type_ == "digital" else TOKENS_ANALOG
        cid = f"C{i}"
        if scope == "BASE":
            raw = _raw(cid, "BASE", type_)
            roll = rng.random()
            if roll < 0.12:
                raw["nodeDirection"] = rng.choice(tokens); base_direction = True
            elif roll < 0.17:
                raw["boardDirection"] = rng.choice(tokens); canon_invalid = True
            elif roll < 0.22:
                raw["direction"] = rng.choice(tokens); canon_invalid = True
            decls.append(raw)
        elif scope == "BOARD":
            raw = _raw(cid, "BOARD", type_)
            if rng.random() < 0.1:
                raw[rng.choice(["boardDirection", "nodeDirection", "direction"])] = "none"; canon_invalid = True
            decls.append(raw)
        else:
            producer = rng.choice(names)
            token = rng.choice(tokens)
            raw = _raw(cid, "SYSTEM", type_, boardDirection=token, requires=[f"IS_{producer.upper()}"])
            roll = rng.random()
            if roll < 0.08:
                raw["boardDirection"] = rng.choice(["downlink_pt", "both_pt", "sideways", "", 3]); canon_invalid = True
            elif roll < 0.13:
                raw.pop("boardDirection"); raw["direction"] = token; canon_invalid = True
            elif roll < 0.17:
                raw.pop("boardDirection"); canon_invalid = True            # SYSTEM without its direction
            elif roll < 0.21:
                raw["nodeDirection"] = "uplink"; canon_invalid = True
            decls.append(raw)
            system.setdefault(cid, {})[producer] = raw.get("boardDirection")
            if rng.random() < 0.2:                                           # a second board declares it as a receiver
                other = rng.choice([b for b in names if b != producer])
                twin = dict(raw)
                twin["boardDirection"] = "downlink_or" if type_ == "digital" and token.endswith("_or") else "downlink"
                twin["requires"] = [f"IS_{other.upper()}"]
                decls.append(twin)
                system[cid][other] = twin["boardDirection"]
    return boards, decls, canon_invalid, base_direction, system


def _system_expectation(declared: dict[str, str | None], boards):
    """Independent re-statement of the diffusion rules: ('error',) or {board: Direction} (None: not checked)."""
    toks = list(declared.values())
    up = [b for b, t in declared.items() if t in ("uplink", "uplink_or")]
    down = [b for b, t in declared.items() if t in ("downlink", "downlink_or")]
    both = [b for b, t in declared.items() if t in ("both", "both_or")]
    if both and (up or down):
        return ("error",)
    if len(up) >= 2:
        return ("error",)
    if both:
        return {b: (BOTH if (b in both or b not in declared) else NONE) for b in boards}
    if len(up) == 1:
        return {b: (UP if b == up[0] else DOWN) for b in boards}
    if down:
        return {b: (DOWN if b in down else NONE) for b in boards}
    return {b: NONE for b in boards}


def _run_synthetic(seed: int, tmp: Path):
    rng = random.Random(seed)
    boards, decls, canon_invalid, base_direction, system = _synthetic(rng)
    parsed = [(Path(f"c{i}.cb"), "channel_def", {"channels": [d]}) for i, d in enumerate(decls)]
    node_bad = _node_error_expected(boards)

    expected_system = {cid: _system_expectation(d, list(boards)) for cid, d in system.items()}
    conflict = any(e == ("error",) for e in expected_system.values())

    try:
        outs = _generate_node(parsed, boards, tmp / "a")
    except DOCUMENTED as e:
        assert node_bad or canon_invalid or base_direction or conflict, \
            f"seed {seed}: a valid node was refused: {type(e).__name__}: {str(e)[:300]}"
        if node_bad:
            assert isinstance(e, GeneratorError), f"seed {seed}: the main board error is a {type(e).__name__}"
        return "refused"
    assert not node_bad, f"seed {seed}: a node with a wrong main board was accepted: {boards}"
    assert not canon_invalid, f"seed {seed}: a wrong direction was accepted"
    assert not base_direction, f"seed {seed}: a nodeDirection on the BASE of a type was accepted"
    assert not conflict, f"seed {seed}: two producers were accepted"

    main = next(b for b, f in boards.items() if "IS_MAINBOARD" in f)
    for b, out in outs.items():
        flows = _flows(out)
        assert "betweenNodes" not in (out / "combus.cpp").read_text(encoding="utf-8")
        for d in decls:
            if d["scope"] == "BASE":
                assert flows[d["id"]] == (UP if b == main else DOWN), f"seed {seed}: BASE {d['id']} on {b}"
            elif d["scope"] == "BOARD":
                assert flows[d["id"]] == NONE, f"seed {seed}: BOARD {d['id']} on {b}"
        for cid, exp in expected_system.items():
            if exp[b] != NONE or cid in flows:
                assert flows.get(cid, NONE) == exp[b], f"seed {seed}: SYSTEM {cid} on {b}: {flows.get(cid)} != {exp[b]}"
    # Two shapes make the boards disagree on the SYSTEM contract, both of the diffusion before this
    # work (known limits, reported to the owner): a dead channel (received, produced by nobody) keeps
    # `none` on the boards that do not receive it (rule 6); a `none` channel declared on some boards
    # only exists there.
    dead = any(any(t in ("downlink", "downlink_or") for t in d.values())
               and not any(t in ("uplink", "uplink_or", "both", "both_or") for t in d.values())
               for d in system.values())
    partial_none = any(t == "none" and len(d) < len(boards) for d in system.values() for t in d.values())
    _same_contract(seed, outs, system_md5=not (dead or partial_none))
    _deterministic(seed, parsed, boards, outs, tmp)
    return "generated"


# =============================================================================
# Family 2: the real machine types, on nodes of 1 to 4 boards
# =============================================================================

REAL_TYPES = {
    "dumper_truck": ("MACHINE_TYPE_DUMPER_TRUCK", ["HAS_REMOTE", "HAS_REMOTE_PS4", "HAS_FAILSAFE", "HAS_RUNLEVEL_MANAGER",
                                                    "HAS_INPUT_PROC", "HAS_SIM_PROC", "HAS_IGNIT_KEY", "HAS_FAILSAFE_VBAT",
                                                    "HAS_FAILSAFE_BOARD_LINK", "HAS_FAILSAFE_NODE_LINK"]),
    "test_tractor": ("MACHINE_TYPE_TEST_TRACTOR", ["HAS_REMOTE", "HAS_COUPLER_SOCKET_TEST_COUPLER", "HAS_COUPLER_SOCKET_TEST_TOOL",
                                                    "HAS_TEST_COUPLER_ENGAGED_SW", "HAS_FAILSAFE"]),
    "test_trailer": ("MACHINE_TYPE_TEST_TRAILER", ["HAS_COUPLER_PLUG_TEST_COUPLER", "HAS_FAILSAFE"]),
    "test_lights": ("MACHINE_TYPE_TEST_LIGHTS", []),
}
_PARSED_CACHE: dict[str, list] = {}


def _real_parsed(type_dir: str):
    if type_dir not in _PARSED_CACHE:
        _PARSED_CACHE[type_dir] = discover_and_parse(project_root=REPO_ROOT, machine_type=type_dir)[2]
    return _PARSED_CACHE[type_dir]


def _run_real(seed: int, tmp: Path):
    rng = random.Random(seed)
    type_dir = rng.choice(sorted(REAL_TYPES))
    type_flag, pool = REAL_TYPES[type_dir]
    n = rng.randint(1, 4)
    names = [f"b{i}" for i in range(n)]
    main = rng.choice(names)
    boards = {}
    for b in names:
        flags = {"IS_MACHINE", type_flag}
        if b == main:
            if n > 1 or rng.random() < 0.5:                    # a board alone is the main board, flag or not
                flags.add("IS_MAINBOARD")
            flags |= {f for f in pool if rng.random() < 0.4}
        else:
            flags |= {f for f in pool if f in ("HAS_FAILSAFE", "HAS_FAILSAFE_BOARD_LINK", "HAS_FAILSAFE_VBAT") and rng.random() < 0.4}
        boards[b] = flags
    if n > 1 and rng.random() < 0.15:                          # a mistake
        boards[rng.choice(names)] ^= {"IS_MAINBOARD"}
    if n > 1 and pool and rng.random() < 0.15:
        boards[rng.choice(names)].add(rng.choice(pool))

    parsed = _real_parsed(type_dir)
    node_bad = _node_error_expected(boards)
    try:
        outs = _generate_node(parsed, boards, tmp / "a")
    except DOCUMENTED as e:
        if node_bad:
            assert isinstance(e, GeneratorError), f"seed {seed}: the main board error is a {type(e).__name__}"
        return "refused"
    assert not node_bad, f"seed {seed}: a node with a wrong main board was accepted: {boards}"
    main = next((b for b, f in boards.items() if "IS_MAINBOARD" in f), names[0])

    for b, out in outs.items():
        text = (out / "combus.cpp").read_text(encoding="utf-8")
        assert "betweenNodes" not in text
        flows = _flows(out)
        for cid in _ids(out, "combus_base_ids.h"):
            # the extensions take the couplers of the main board; the passive tool adds no link channel
            coupled = any(f & {"HAS_COUPLER_SOCKET_TEST_COUPLER", "HAS_COUPLER_PLUG_TEST_COUPLER"} for f in boards.values())
            if cid == "TEST_COUPLED_FAIL" and coupled:         # the shared fault of the convoy: both_or in the coupler, on every board
                assert flows[cid] == BOTH, f"seed {seed}: {type_dir} {cid} on {b}: {flows[cid]}"
            elif cid in flows:
                assert flows[cid] == (UP if b == main else DOWN), f"seed {seed}: {type_dir} BASE {cid} on {b}: {flows[cid]}"
    _same_contract(seed, outs)
    _deterministic(seed, parsed, boards, outs, tmp)
    if len(outs) == 1 and seed % 25 == 1:
        _compiles(next(iter(outs.values())))
    return "generated"


# =============================================================================
# Shared checks
# =============================================================================

def _same_contract(seed, outs: dict[str, Path], system_md5: bool = True, base: bool = True):
    """Every board of a node has the same BASE view and the same SYSTEM contract."""
    items = list(outs.items())
    first_b, first = items[0]
    for b, out in items[1:]:
        if base:
            assert _ids(out, "combus_base_ids.h") == _ids(first, "combus_base_ids.h"), f"seed {seed}: the BASE view of {b} differs from {first_b}"
            assert _md5(out, "combus_base_md5.h") == _md5(first, "combus_base_md5.h"), f"seed {seed}: BASE MD5 of {b}"
        if system_md5:
            assert _md5(out, "combus_system_md5.h") == _md5(first, "combus_system_md5.h"), f"seed {seed}: SYSTEM MD5 of {b}"


def _deterministic(seed, parsed, boards, outs, tmp: Path):
    shuffled = list(parsed)
    random.Random(seed + 7).shuffle(shuffled)
    again = _generate_node(shuffled, boards, tmp / "b")
    for b in outs:
        assert _all_bytes(outs[b]) == _all_bytes(again[b]), f"seed {seed}: board {b}: the output depends on the order"


def _compiles(out: Path):
    found = find_cpp_compiler()
    if found is None:
        return
    main = out / "main.cpp"
    main.write_text('#include "combus.cpp"' + chr(10), encoding="utf-8")
    cmd = [*found[0], "-std=gnu++17", "-DESP32", "-fsyntax-only", f"-I{out}", f"-I{SRC}", f"-I{REPO_ROOT / 'include'}"]
    cmd += [f"-I{p}" for p in (REPO_ROOT / ".pio" / "libdeps").glob("*/common_defs*/include") if (p / "pin_defs.h").exists()]
    res = subprocess.run([*cmd, str(main)], capture_output=True, text=True)
    assert res.returncode == 0, res.stderr[:1200]


# =============================================================================
# The tests
# =============================================================================

@pytest.mark.parametrize("seed", SEEDS)
def test_monkey_generation(seed):
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        (_run_synthetic if seed % 2 == 0 else _run_real)(seed, tmp)


# =============================================================================
# Family 3: the links of a coupler and the link of the remote, with random channels
# =============================================================================

MIRROR = {"to_peer": "from_peer", "from_peer": "to_peer", "both": "both", "or": "or"}
SOCKET_FLOW = {"uplink": "to_peer", "downlink": "from_peer", "both": "both", "both_or": "or",
               "uplink_or": "to_peer", "downlink_or": "from_peer"}


def _run_links(seed: int):
    rng = random.Random(seed)
    coupler_raws, type_raws = [], []
    for i in range(rng.randint(1, 6)):
        type_ = rng.choice(["analog", "digital"])
        token = rng.choice(TOKENS_DIGITAL if type_ == "digital" else TOKENS_ANALOG)
        coupler_raws.append(_raw(f"K{i}", "BASE", type_, nodeDirection=token))
        if rng.random() < 0.6:                                  # the machine type declares it too, without a direction
            type_raws.append(_raw(f"K{i}", "BASE", type_))
    inputs = [_raw(f"IN{i}", "BOARD", rng.choice(["analog", "digital"]), requires=["HAS_REMOTE"]) for i in range(rng.randint(0, 4))]
    others = [_raw(f"B{i}", "BASE", "analog") for i in range(rng.randint(0, 3))] +              [_raw(f"S{i}", "SYSTEM", "digital", boardDirection="uplink") for i in range(rng.randint(0, 2))]
    coupler = canonize([(Path(f"k{i}.cb"), "channel_def", {"channels": [r]}) for i, r in enumerate(coupler_raws)]).canonical_definitions
    type_all = canonize([(Path(f"t{i}.cb"), "channel_def", {"channels": [r]})
                         for i, r in enumerate(type_raws + inputs + others)]).canonical_definitions
    type_base = [c for c in type_all if c.scope == "BASE" and c.id.startswith("K")]
    none_channel = any(r["nodeDirection"] == "none" for r in coupler_raws)

    links = {}
    for side in ("socket", "plug"):
        node = inject_coupler_channels(type_all, coupler, "c", side)
        try:
            links[side] = compute_coupler_link("c", coupler, node, side)
        except LinkError:
            assert none_channel, f"seed {seed}: a coupler without a `none` channel refused on the {side}"
            return "refused"
    assert not none_channel, f"seed {seed}: a channel nobody emits was accepted"
    for ch in links["socket"].channels:
        token = next(r["nodeDirection"] for r in coupler_raws if r["id"] == ch.id)
        assert ch.flow == SOCKET_FLOW[token], f"seed {seed}: {ch.id} {token} on the socket: {ch.flow}"
        plug = next(c for c in links["plug"].channels if c.id == ch.id)
        assert plug.flow == MIRROR[ch.flow], f"seed {seed}: {ch.id}: socket {ch.flow}, plug {plug.flow}"
    assert link_md5(links["socket"]) == link_md5(links["plug"], peer=True), f"seed {seed}: the sides do not expect each other"
    assert link_md5(links["socket"]) != link_md5(links["plug"]), f"seed {seed}: the two sides announce the same MD5"
    node = inject_coupler_channels(type_all, coupler, "c", "socket")
    for c in node:                                              # the node takes the direction of the coupler
        if c.id in {r["id"] for r in coupler_raws} and c.scope == "BASE":
            token = next(r["nodeDirection"] for r in coupler_raws if r["id"] == c.id)
            assert c.direction_or == (frozenset({"uplink", "downlink"}) if token == "both_or" else
                                      frozenset({"uplink"}) if token == "uplink_or" else
                                      frozenset({"downlink"}) if token == "downlink_or" else frozenset()), f"seed {seed}: {c.id}"

    input_ids = sorted(r["id"] for r in inputs)
    assert [c.id for c in remote_commands(type_all, {"c": coupler})] == input_ids, f"seed {seed}: the remote link carries more than the inputs"
    remote_base = [c.id for c in remote_channels(type_all + type_base, "dumper_truck") if c.scope == "BASE"]
    assert sorted(remote_base) == input_ids, f"seed {seed}: the remote has a BASE that is not an input: {remote_base}"
    return "generated"


@pytest.mark.parametrize("seed", SEEDS)
def test_monkey_links(seed):
    _run_links(seed)


# =============================================================================
# Family 4: the catalogue of models, picked by a type and by couplers
# =============================================================================

def _write_tree(root: Path, rng: random.Random):
    """A random catalogue, a type `t` that picks from it, couplers that pick from it; the mistakes written down."""
    mistakes = []
    src = root / "src"
    (src / "core/config/combus/channels").mkdir(parents=True)
    models = {}
    for i in range(rng.randint(2, 8)):
        type_ = rng.choice(["analog", "digital"])
        theme = rng.choice(["core", "light", "failsafe"])
        zero = rng.choice([None, "neutral"]) if type_ == "analog" else None
        if type_ == "analog":                                 # at its logical zero, in one of its forms (test_safe_value.py)
            value = "CbusNeutral" if zero == "neutral" else rng.choice(["CbusMinVal", 0])
        else:
            value = "fault" if theme == "failsafe" else "low"   # an alarm is `fault`
        models[f"M{i}"] = {"type": type_, "theme": theme, "value": value, "zero": zero}
    for i, (mid, m) in enumerate(models.items()):
        extra = "" if m["zero"] is None else "    zeroAt: neutral\n"
        if rng.random() < 0.06:
            extra += rng.choice(["    candidate: true\n", "    requires: [HAS_X]\n", "    nodeDirection: uplink\n", "    safeAtInit: true\n"])
            mistakes.append("model with a field of the use")
        text = ("channels:\n  - id: " + mid + "\n    infoName: x\n    type: " + m["type"] + "\n    scope: BASE\n    theme: "
                + m["theme"] + "\n    value: " + str(m["value"]) + "\n" + extra)
        if rng.random() < 0.04:                               # a model that is not a BASE channel
            text = text.replace("scope: BASE", rng.choice(["scope: SYSTEM", "scope: BOARD"]))
            mistakes.append("model not BASE")
        (src / "core/config/combus/channels" / f"m{i}.cb").write_text(text, encoding="utf-8")
    if rng.random() < 0.05:                                   # the same id in two files
        (src / "core/config/combus/channels" / "dup.cb").write_text(
            "channels:\n  - id: M0\n    infoName: x\n    type: " + models["M0"]["type"] + "\n    scope: BASE\n    theme: core\n    value: 0\n", encoding="utf-8")
        mistakes.append("duplicate model")

    def picks_for(names, directions):
        entries = []
        for n in names:
            entry = {"id": n} if (directions or rng.random() < 0.3) else n
            entries.append((n, entry))
        return entries

    names = rng.sample(sorted(models), rng.randint(1, len(models)))
    entries = [(n, n) for n in names]
    if rng.random() < 0.08: entries.append(("NOPE", "NOPE")); mistakes.append("unknown model")
    if rng.random() < 0.08: entries.append((names[0], names[0])); mistakes.append("picked twice")
    if rng.random() < 0.06: entries.append(("M0", {"id": "M0", "nodeDirection": "uplink"})); mistakes.append("parameter in a type")
    if rng.random() < 0.06: entries.append((names[-1] + "x", {"id": names[-1], rng.choice(["type", "value", "zeroAt", "theme", "infoName"]): "x"})); mistakes.append("redefined field")
    tdir = src / "core/config/machines/t"
    tdir.mkdir(parents=True)
    def yml(e):
        return "  - " + (e if isinstance(e, str) else "{ " + ", ".join(f"{k}: {v}" for k, v in e.items()) + " }") + chr(10)
    if rng.random() < 0.04:                                   # not a list
        (tdir / "t.mtype").write_text("base: " + entries[0][0] + chr(10), encoding="utf-8")
        mistakes.append("base is not a list")
    else:
        (tdir / "t.mtype").write_text("base:" + chr(10) + "".join(yml(e) for _n, e in entries), encoding="utf-8")
    if rng.random() < 0.06:                                   # a BASE written outside the catalogue
        (tdir / "local.cb").write_text("channels:\n  - id: LOCAL_X\n    infoName: x\n    type: analog\n    scope: BASE\n    theme: core\n    value: 0\n", encoding="utf-8")
        mistakes.append("local BASE")
    elif rng.random() < 0.06:                                 # a candidate stays local: allowed
        (tdir / "local.cb").write_text("channels:\n  - id: LOCAL_X\n    infoName: x\n    type: analog\n    scope: BASE\n    theme: core\n    value: 0\n    candidate: true\n", encoding="utf-8")

    couplers = {}
    for c in range(rng.randint(0, 2)):
        cname = f"c{c}"
        cnames = rng.sample(sorted(models), rng.randint(1, len(models)))
        lines = []
        for n in cnames:
            token = rng.choice(["uplink", "downlink", "both"]) if models[n]["type"] == "analog" else rng.choice(["uplink", "downlink", "both", "both_or"])
            if rng.random() < 0.08:
                lines.append("  - { id: " + n + " }" + chr(10)); mistakes.append("coupler without a direction")
            else:
                lines.append("  - { id: " + n + ", nodeDirection: " + token + " }" + chr(10))
                couplers.setdefault(cname, {})[n] = token
        cdir = src / "core/config/couplers" / cname
        cdir.mkdir(parents=True)
        (cdir / f"{cname}.coupler").write_text("base:" + chr(10) + "".join(lines), encoding="utf-8")
        couplers.setdefault(cname, {})
        if rng.random() < 0.05:
            (cdir / f"{cname}.cb").write_text("channels:\n  - id: " + cname.upper() + "_X\n    infoName: x\n    type: analog\n    scope: BASE\n    theme: core\n    value: 0\n", encoding="utf-8")
            mistakes.append("a coupler defines a BASE")
    return models, [n for n, _e in entries if n in models], couplers, mistakes


def _run_catalogue(seed: int, tmp: Path):
    rng = random.Random(seed)
    models, picked, couplers, mistakes = _write_tree(tmp, rng)
    src = tmp / "src"
    try:
        _, _, parsed = discover_and_parse(project_root=tmp, machine_type="t")
        chs = {c.id: c for c in canonize(parsed).canonical_definitions}
        cfg = load_machine_type_config(src, "t")
        loaded = {name: {c.id: c for c in load_coupler_channels(src, name)} for name in couplers}
    except (ChannelError, LinkError) as e:
        assert mistakes, f"seed {seed}: a valid tree was refused: {type(e).__name__}: {str(e)[:300]}"
        return "refused"
    assert not mistakes, f"seed {seed}: a mistake was accepted: {mistakes}"
    base = {i for i, c in chs.items() if c.scope == "BASE" and i != "LOCAL_X_NEXT"}
    assert base == set(picked), f"seed {seed}: the BASE of the type is not what it picks: {sorted(base)} / {sorted(picked)}"
    assert set(cfg.base) == set(picked)
    for cid in base:                                          # a choice redefines nothing of the model
        m = models[cid]
        assert (chs[cid].type, chs[cid].theme, chs[cid].zero_at_neutral) == (m["type"], m["theme"], m["zero"] == "neutral"), f"seed {seed}: {cid}"
    for name, written in couplers.items():                    # the direction is the one written, nothing else is
        assert set(i for i, c in loaded[name].items() if c.scope == "BASE") == set(written), f"seed {seed}: coupler {name}"
        for cid, token in written.items():
            want = {"uplink": ({"uplink"}, set()), "downlink": ({"downlink"}, set()), "both": ({"uplink", "downlink"}, set()),
                    "both_or": (set(), {"uplink", "downlink"})}[token]
            assert (set(loaded[name][cid].direction), set(loaded[name][cid].direction_or)) == want, f"seed {seed}: {name}.{cid}"
            assert (loaded[name][cid].type, loaded[name][cid].theme) == (models[cid]["type"], models[cid]["theme"])
    return "generated"


@pytest.mark.parametrize("seed", SEEDS)
def test_monkey_catalogue(seed):
    with tempfile.TemporaryDirectory() as td:
        _run_catalogue(seed, Path(td))


def test_the_catalogue_monkey_reaches_both_outcomes():
    seen = {"refused": 0, "generated": 0}
    for seed in range(SEED0, SEED0 + 150):
        with tempfile.TemporaryDirectory() as td:
            seen[_run_catalogue(seed, Path(td))] += 1
    assert seen["refused"] >= 15 and seen["generated"] >= 15, seen


def test_the_monkey_reaches_both_outcomes():
    """A monkey that only gets refused, or only generates, proves nothing."""
    seen = {"refused": 0, "generated": 0}
    for seed in range(SEED0, SEED0 + 60):
        with tempfile.TemporaryDirectory() as td:
            seen[(_run_synthetic if seed % 2 == 0 else _run_real)(seed, Path(td))] += 1
    assert seen["refused"] >= 10 and seen["generated"] >= 10, seen
