#!/usr/bin/env python3
"""
combus_builder/chain_layers.py — the stack of the chains.

A chain (one subsystem) has up to three STAGES: its body runs at every level (it is the
`minimal` chain); `processing` and `simulation` run at the `sim` level only.  The identity
of a piece is (chain name, stage).

The same chain may be written again closer to the machine: core
(`core/config/combus/chains/`), then machine type (`core/config/machines/<type>/`), then
machine (`machines/`).  The closest piece wins, stage by stage: a file of the machine
may hold the `simulation` stage only.

The rules are checked here, and written out as `combus_chains.h`: the chains and the
blocks of each stage.  See doc/WIP - ComBus processors.md, section 5.9.

  - A bus has ONE author: the chain whose `out` it is, or that writes it from a step.
  - The thread of a chain (its `in`, its `out`, the side buses it writes) is read now, as the
    stages hand it on.  Every other bus is read as it was at the end of the previous loop: the
    chains talk to each other with one loop of delay, so the order in which they run, in a
    stage or from one stage to the next, never matters.
  - The `in` of a chain is an input, or its own bus: not the bus another chain writes.
"""

from __future__ import annotations

from dataclasses import dataclass, replace
from pathlib import Path

from .chains import BODY, STAGES, Chain, ChainError, Section, block_bindings, header_name, symbol_base
from .proc_sheet import BlockInfo

# Where a chain is written, the closest to the machine last: it wins.
_ORIGINS = (("core/system/modules/", 0), ("core/config/combus/chains/", 1), ("core/config/machines/", 2), ("machines/", 3))


@dataclass(frozen=True)
class Unit:
    """A section that runs on the board: the file that provides it, its stage, where it starts from."""
    chain: Chain
    stage: str
    in_name: str
    block: BlockInfo | None = None     # the block that holds the section, if there is one

    @property
    def section(self) -> Section:
        return self.chain.sections[self.stage]

    @property
    def is_block(self) -> bool:
        return self.block is not None


def _rank(chain: Chain, src_root: Path) -> int:
    try:
        rel = Path(chain.path).relative_to(Path(src_root)).as_posix()
    except ValueError as e:
        raise ChainError(f"{chain.path}: the chain is not under {src_root}") from e
    for prefix, rank in _ORIGINS:
        if rel.startswith(prefix):
            return rank
    raise ChainError(f"{rel}: a chain lives in core/system/modules/, core/config/combus/chains/, "
                     f"core/config/machines/<type>/ or machines/")


def outputs(unit: Unit) -> set[str]:
    """The buses a section writes."""
    if unit.block is not None:
        return {bus for _f, bus in block_bindings(unit.chain, unit.stage, unit.block)[1]}
    return {unit.chain.out_ch} | {s.out_ch for s in unit.section.steps if s.out_ch}


def _side_outputs(chain: Chain, stage: str, blocks: dict[str, BlockInfo]) -> set[str]:
    """The buses a section writes besides the `out` of its chain."""
    section = chain.sections[stage]
    if section.block is not None:
        info = blocks.get(section.block)
        return {bus for _f, bus in block_bindings(chain, stage, info)[1]} - {chain.out_ch} if info else set()
    return {s.out_ch for s in section.steps if s.out_ch}


def _check_replaces(new: Chain, old: Chain, stage: str, blocks: dict[str, BlockInfo]) -> None:
    lost = sorted(_side_outputs(old, stage, blocks) - _side_outputs(new, stage, blocks))
    if lost:
        raise ChainError(f"{new.path.name} replaces the section '{stage}' of {old.path.name} ('{old.name}') but does "
                         f"not write {', '.join(lost)}: a replacement writes at least what it replaces")


def _structure(chain: Chain) -> dict:
    """What a chain is made of, without its configurations: its stages, their steps and their block."""
    return {stage: (tuple((s.name, s.fn, s.in_ch, s.out_ch, tuple(s.requires)) for s in sec.steps),
                    sec.block, tuple(sorted(sec.reads.items())), tuple(sorted(sec.writes.items())),
                    tuple(sec.requires))
            for stage, sec in chain.sections.items()}


def _configs(chain: Chain) -> dict:
    """The configurations of a chain: of each step, and of each block, by stage."""
    return {stage: ({s.name: s.cfg for s in sec.steps}, sec.cfg) for stage, sec in chain.sections.items()}


def _config_changed(new: tuple, old: tuple | None) -> bool:
    """A configuration the old stage had is changed: of a step it kept, or of its block."""
    if old is None:
        return False
    new_steps, new_block = new
    old_steps, old_block = old
    if any(name in new_steps and new_steps[name] != cfg for name, cfg in old_steps.items()):
        return True
    return old_block is not None and new_block is not None and new_block != old_block


def _check_protection(new: Chain, old: Chain) -> None:
    """A replacement changes only what the `protected:` of the chain it replaces lets it change."""
    if old.protected == "full":
        raise ChainError(f"{new.path.name} replaces {old.path.name} ('{old.name}'), which is `protected: full`: "
                         f"it cannot be replaced")
    # A replacement may write some stages only: each one it writes is compared with the one it replaces.
    old_s, new_s = _structure(old), _structure(new)
    old_c, new_c = _configs(old), _configs(new)
    if old.protected == "chainOnly" and any(new_s[st] != old_s.get(st) for st in new_s):
        raise ChainError(f"{new.path.name} replaces {old.path.name} ('{old.name}'), which is `protected: chainOnly`: "
                         f"only the configurations may change, not the steps, the block or the stages")
    if old.protected == "configOnly" and any(_config_changed(new_c[st], old_c.get(st)) for st in new_c):
        raise ChainError(f"{new.path.name} replaces {old.path.name} ('{old.name}'), which is `protected: configOnly`: "
                         f"the configurations may not change")


def _check_authors(units: dict[str, list[Unit]]) -> None:
    """One author per bus; the `in` of a chain is not the bus another chain writes."""
    author: dict[str, str] = {}
    for stage in STAGES:
        for u in units[stage]:
            for bus in sorted(outputs(u)):
                if author.setdefault(bus, u.chain.name) != u.chain.name:
                    raise ChainError(f"{bus} is written by the chains '{author[bus]}' and '{u.chain.name}': "
                                     f"a bus has one author")

    for stage in STAGES:
        for u in units[stage]:
            by = author.get(u.chain.in_ch)
            if by is not None and by != u.chain.name:
                raise ChainError(f"{u.chain.path.name}: `in: {u.chain.in_ch}` is a bus the chain '{by}' writes: the `in` of "
                                 f"a chain is an input or its own bus, a step or a block reads the bus of another chain")


def _with_active_steps(chain: Chain, stage: str, flags: set[str]) -> Chain:
    """The chain with, at `stage`, only the steps whose own flags are all defined.

    The outer `requires` is stronger: the chain and the section are already selected when this
    is called, so a step never revives what they left out.
    """
    section = chain.sections[stage]
    steps = [s for s in section.steps if all(f in flags for f in s.requires)]
    if len(steps) == len(section.steps):
        return chain
    sections = dict(chain.sections)
    sections[stage] = replace(section, steps=steps)
    return replace(chain, sections=sections)


def referenced(unit: Unit) -> set[str]:
    """Every bus a section names: its in, its out, the buses of its steps or of its block."""
    if unit.block is not None:
        reads, writes = block_bindings(unit.chain, unit.stage, unit.block)
        return ({b for b in (unit.in_name, unit.chain.out_ch) if b is not None}
                | {bus for _f, bus, _p in reads} | {bus for _f, bus in writes})
    buses = {b for b in (unit.in_name, unit.chain.out_ch) if b is not None}
    for s in unit.section.steps:
        buses |= {b for b in (s.in_ch, s.out_ch) if b}
    return buses


def _check_channels_exist(units: dict[str, list[Unit]], definitions, flags: set[str]) -> None:
    """A section that runs names only channels that exist in this build.

    A channel with a `requires` exists when all its flags are defined.  Naming one that does not
    is refused here, with the flags to add to the chain, the section or the step, instead of a
    C++ error about a missing identifier.
    """
    required = {d.id: sorted(d.requires) for d in definitions if d.requires}
    for stage in STAGES:
        for u in units[stage]:
            for bus in sorted(referenced(u)):
                missing = [f for f in required.get(bus, []) if f not in flags]
                if missing:
                    raise ChainError(f"{u.chain.path.name}: section '{stage}' names {bus}, which exists only with "
                                     f"{', '.join(missing)}: give the chain, the section or the step the same `requires`")


def resolve_layers(chains: list[Chain], src_root: Path, flags: set[str],
                   blocks: dict[str, BlockInfo] | None = None, definitions=None) -> dict[str, list[Unit]]:
    """The sections that run on the board, for each stage, after replacements and checks, sorted by name.

    `blocks`: the blocks of the sheets, by name; a section may name one only if it is there.
    `definitions`: the channel definitions of the build (with their `requires`); when given, a section
    that names a channel which does not exist with these flags is refused.
    """
    blocks = blocks or {}
    # What does not depend on the flags: the first stage of a chain reads `in`, the next ones read `out`.
    first_stage: dict[str, str] = {}
    for c in chains:
        for stage in STAGES:
            known = first_stage.get(c.name)
            if stage in c.sections and (known is None or STAGES.index(stage) < STAGES.index(known)):
                first_stage[c.name] = stage

    active = [c for c in chains if all(r in flags for r in c.requires)]
    by_name: dict[str, list[tuple[int, Chain]]] = {}
    for c in active:
        by_name.setdefault(c.name, []).append((_rank(c, src_root), c))

    for name, candidates in by_name.items():
        candidates.sort(key=lambda rc: rc[0])
        for (r1, c1), (r2, c2) in zip(candidates, candidates[1:]):
            if r1 == r2:
                raise ChainError(f"the chain '{name}' is written twice at the same place: {c1.path} and {c2.path}")
            if (c1.in_ch, c1.out_ch) != (c2.in_ch, c2.out_ch):
                raise ChainError(f"{c2.path.name} replaces {c1.path.name} ('{name}') with another in/out "
                                 f"({c2.in_ch or 'none'} -> {c2.out_ch}, was {c1.in_ch or 'none'} -> {c1.out_ch}): "
                                 f"a replacement keeps the in and out of the chain")
        # The protection of a piece holds against every closer one, not only the next: a copy in between
        # (without `protected:`) does not open what the piece below it closes.
        for i, (_r, upper) in enumerate(candidates):
            for _r2, lower in candidates[:i]:
                _check_protection(upper, lower)

    units: dict[str, list[Unit]] = {}
    for stage in STAGES:
        found: list[Unit] = []
        for name in sorted(by_name):
            pieces = [(r, c) for r, c in by_name[name]
                      if stage in c.sections and all(f in flags for f in c.sections[stage].requires)]
            if not pieces:
                continue
            for _r, lower in pieces[:-1]:
                _check_replaces(pieces[-1][1], lower, stage, blocks)
            top = _with_active_steps(pieces[-1][1], stage, flags)
            in_name = top.in_ch if stage == first_stage[name] else top.out_ch
            held = top.sections[stage].block
            if held is not None:
                if held not in blocks:
                    raise ChainError(f"{top.path.name}: section '{stage}': the block '{held}' is unknown")
                block_bindings(top, stage, blocks[held])           # every field bound, the out of the chain written
                found.append(Unit(top, stage, in_name, blocks[held]))
                continue
            if top.sections[stage].is_copy and in_name == top.out_ch:
                continue                                     # a copy of a bus onto itself: nothing to run
            found.append(Unit(top, stage, in_name))
        units[stage] = found

    _check_authors(units)
    if definitions is not None:
        _check_channels_exist(units, definitions, flags)
    return units


def render_stages(layers: dict[str, list[Unit]]) -> str:
    """The text of `combus_chains.h`: the chains and the blocks of each stage."""
    used = {header_name(u.chain, u.stage) for units in layers.values() for u in units}

    out = ["// GENERATED by the ComBus Builder: the chains and the blocks of each stage. Do not edit.", "",
           "#pragma once", "", "#include <cstdint>", "", "#include <struct/combus_proc_struct.h>  // CbChain, CbBlock"]
    out += [f"#include <{name}>" for name in sorted(used)]
    out += ["", ""]

    for stage in STAGES:
        for kind, label, ctype in ((False, "Chain", "CbChain"), (True, "Block", "CbBlock")):
            units = [u for u in layers.get(stage, []) if u.is_block == kind]
            name = f"k{stage.capitalize()}{label}"
            if units:
                out.append(f"static {ctype} {name}s[] = {{")
                out += [f"\tk{symbol_base(u.chain, u.stage)}Chain," for u in units]
                out.append("};")
            else:
                out.append(f"static {ctype}* const {name}s = nullptr;")
            out.append(f"static constexpr uint8_t {name}Count = {len(units)}u;")
            out.append("")

    out += ["", "/** @brief Give the stages of the `sim` level a fresh state (zero): the level is entered, or the machine is not running. */",
            "", "inline void combus_simulation_reset()", "{"]
    out += [f"\treset{symbol_base(u.chain, u.stage)}Chain();" for stage in STAGES if stage != BODY
            for u in layers.get(stage, [])]
    out += ["}", "",
            "/** @brief Give every section a fresh state. */", "",
            "inline void combus_chains_reset()", "{"]
    out += [f"\treset{symbol_base(u.chain, u.stage)}Chain();" for stage in STAGES for u in layers.get(stage, [])]
    out += ["}"]
    return "\n".join(out) + "\n"

# EOF chain_layers.py
