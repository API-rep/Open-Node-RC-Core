#!/usr/bin/env python3
"""
combus_builder/chain_layers.py — the layers of the chains.

A chain belongs to a STAGE (`input`: from the remote to the cockpit; `machine`: from the
cockpit to the actuators) and to a LEVEL (`minimal`, or `sim`).  The `sim` level of a
stage is its `minimal` level where the chains of the same name are replaced.

The same chain may be written again closer to the machine: core
(`core/config/combus/chains/`), then machine type (`core/config/machines/<type>/`), then
machine (`machines/`).  The closest one wins, whole.

The rules are checked here, and written out as `combus_chains.h`: one array of chains per
stage and per level.  See doc/WIP - ComBus processors.md, sections 5.7 and 5.8.
"""

from __future__ import annotations

from pathlib import Path

from .chains import LEVELS, Chain, ChainError, header_name, symbol_base

STAGES = ("input", "machine")

# Where a chain is written, the closest to the machine last: it wins.
_ORIGINS = (("core/config/combus/chains/", 0), ("core/config/machines/", 1), ("machines/", 2))


def _rank(chain: Chain, src_root: Path) -> int:
    try:
        rel = Path(chain.path).relative_to(Path(src_root)).as_posix()
    except ValueError as e:
        raise ChainError(f"{chain.path}: the chain is not under {src_root}") from e
    for prefix, rank in _ORIGINS:
        if rel.startswith(prefix):
            return rank
    raise ChainError(f"{rel}: a chain lives in core/config/combus/chains/, core/config/machines/<type>/ or machines/")


def outputs(chain: Chain) -> set[str]:
    """The channels a chain writes."""
    return {chain.out_ch} | {s.out_ch for s in chain.steps if s.out_ch}


def reads(chain: Chain) -> set[str]:
    """The channels a chain reads."""
    return {chain.in_ch} | {s.in_ch for s in chain.steps if s.in_ch}


def _check_replaces(new: Chain, old: Chain) -> None:
    lost = sorted(outputs(old) - outputs(new))
    if lost:
        raise ChainError(f"{new.path.name} replaces {old.path.name} ('{old.name}') but does not write "
                         f"{', '.join(lost)}: a replacement writes at least what it replaces")


def _check_stage_set(stage: str, level: str, chains: list[Chain]) -> None:
    author: dict[str, Chain] = {}
    for c in chains:
        for channel in sorted(outputs(c)):
            if channel in author:
                raise ChainError(f"stage '{stage}', level '{level}': {channel} is written by '{author[channel].name}' "
                                 f"and by '{c.name}': a channel has one author")
            author[channel] = c
    for c in chains:
        for channel in sorted(reads(c) - outputs(c)):
            if channel in author and author[channel] is not c:
                raise ChainError(f"stage '{stage}', level '{level}': '{c.name}' reads {channel}, which its neighbour "
                                 f"'{author[channel].name}' writes: a chain never reads a neighbour of its stage")


def resolve_layers(chains: list[Chain], src_root: Path, flags: set[str]) -> dict[tuple[str, str], list[Chain]]:
    """The chains of each (stage, level), after replacements and checks, sorted by name."""
    active = [c for c in chains if all(r in flags for r in c.requires)]

    written: dict[tuple[str, str, str], list[tuple[int, Chain]]] = {}
    stage_of: dict[str, str] = {}
    for c in active:
        if c.stage not in STAGES:
            raise ChainError(f"{c.path.name}: the stage of a chain is one of {', '.join(STAGES)}, got {c.stage!r}")
        if stage_of.setdefault(c.name, c.stage) != c.stage:
            raise ChainError(f"{c.path.name}: the chain '{c.name}' is in two stages")
        written.setdefault((c.stage, c.level, c.name), []).append((_rank(c, src_root), c))

    winners: dict[tuple[str, str, str], Chain] = {}
    for key, candidates in written.items():
        candidates.sort(key=lambda rc: rc[0])
        top_rank, top = candidates[-1]
        same = [c for r, c in candidates if r == top_rank]
        if len(same) > 1:
            raise ChainError(f"the chain '{key[2]}' (level {key[1]}) is written twice at the same place: "
                             f"{same[0].path} and {same[1].path}")
        for _rank_, lower in candidates[:-1]:
            _check_replaces(top, lower)
        winners[key] = top

    result: dict[tuple[str, str], list[Chain]] = {}
    for stage in STAGES:
        minimal = {name: c for (s, lvl, name), c in winners.items() if s == stage and lvl == "minimal"}
        sim = dict(minimal)
        for (s, lvl, name), c in winners.items():
            if s == stage and lvl == "sim":
                if name in minimal:
                    _check_replaces(c, minimal[name])
                sim[name] = c
        for level, table in zip(LEVELS, (minimal, sim)):
            ordered = [table[name] for name in sorted(table)]
            _check_stage_set(stage, level, ordered)
            result[(stage, level)] = ordered
    return result


def render_stages(layers: dict[tuple[str, str], list[Chain]]) -> str:
    """The text of `combus_chains.h`: the arrays of chains of each stage and level."""
    used: dict[str, Chain] = {}
    for chains in layers.values():
        for c in chains:
            used[header_name(c)] = c

    out = ["// GENERATED by the ComBus Builder: the chains of each stage and level. Do not edit.", "",
           "#pragma once", "", "#include <cstdint>", "", "#include <struct/combus_proc_struct.h>  // CbChain"]
    out += [f"#include <{name}>" for name in sorted(used)]
    out += ["", ""]

    for stage in STAGES:
        for level in LEVELS:
            chains = layers.get((stage, level), [])
            name = f"k{stage.capitalize()}{level.capitalize()}Chain"
            if chains:
                out.append(f"static CbChain {name}s[] = {{")
                out += [f"\tk{symbol_base(c)}Chain," for c in chains]
                out.append("};")
            else:
                out.append(f"static CbChain* const {name}s = nullptr;")
            out.append(f"static constexpr uint8_t {name}Count = {len(chains)}u;")
            out.append("")

    out += ["", "/** @brief Give the chains of the level being entered a fresh state. */", "",
            "inline void combus_chains_reset(bool sim)", "{"]
    for entered, left, test in (("sim", "minimal", "sim"), ("minimal", "sim", "!sim")):
        calls = []
        for stage in STAGES:
            other = {header_name(c) for c in layers.get((stage, left), [])}
            calls += [f"\t\treset{symbol_base(c)}Chain();" for c in layers.get((stage, entered), [])
                      if header_name(c) not in other]
        if calls:
            out += [f"\tif ({test}) {{"] + calls + ["\t}"]
    out += ["\t(void)sim;", "}"]
    return "\n".join(out) + "\n"

# EOF chain_layers.py
