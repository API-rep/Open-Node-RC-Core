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
  - A chain reads, "this loop", the inputs, the buses of the EARLIER stages, and its own;
    never the bus another chain writes at the same stage.
  - A block (code that holds a whole section) reads the same, and also the buses the
    CHAINS of its own stage write: at a stage, the chains run first, then the blocks.
    It never reads a bus another block writes at its stage.
  - To read what a bus held at the end of the previous loop, a step writes `in: BUS@prev`,
    a block `field=BUS@prev` in its fiche.
"""

from __future__ import annotations

from dataclasses import dataclass, replace
from pathlib import Path

from .chains import BODY, STAGES, Chain, ChainError, Section, block_bindings, header_name, symbol_base
from .proc_sheet import BlockInfo

# Where a chain is written, the closest to the machine last: it wins.
_ORIGINS = (("core/config/combus/chains/", 0), ("core/config/machines/", 1), ("machines/", 2))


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
    raise ChainError(f"{rel}: a chain lives in core/config/combus/chains/, core/config/machines/<type>/ or machines/")


def outputs(unit: Unit) -> set[str]:
    """The buses a section writes."""
    if unit.block is not None:
        return {bus for _f, bus in block_bindings(unit.chain, unit.stage, unit.block)[1]}
    return {unit.chain.out_ch} | {s.out_ch for s in unit.section.steps if s.out_ch}


def reads_now(unit: Unit) -> set[str]:
    """The buses a section reads as they are at its point of the stack (not `@prev`)."""
    if unit.block is not None:
        return {bus for _f, bus, prev in block_bindings(unit.chain, unit.stage, unit.block)[0] if not prev}
    return {unit.in_name} | {s.in_ch for s in unit.section.steps if s.in_ch and not s.in_prev}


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


def _check_authors_and_reads(units: dict[str, list[Unit]]) -> None:
    """One author per bus; who reads what, at which stage."""
    author: dict[str, str] = {}
    written_at: dict[str, dict[str, set[str]]] = {}           # bus -> stage -> {"chain", "block"}
    for stage in STAGES:
        for u in units[stage]:
            for bus in sorted(outputs(u)):
                if author.setdefault(bus, u.chain.name) != u.chain.name:
                    raise ChainError(f"{bus} is written by the chains '{author[bus]}' and '{u.chain.name}': "
                                     f"a bus has one author")
                written_at.setdefault(bus, {}).setdefault(stage, set()).add("block" if u.is_block else "chain")

    for stage in STAGES:
        for u in units[stage]:
            for bus in sorted(reads_now(u)):
                by = author.get(bus)
                if by is None or by == u.chain.name:
                    continue
                stages = written_at[bus]
                if stage in stages:
                    # The chains of a stage run before its blocks: a block may read what a chain wrote.
                    if u.is_block and stages[stage] == {"chain"}:
                        continue
                    raise ChainError(f"stage '{stage}': '{u.chain.name}' reads {bus}, which the chain '{by}' writes at "
                                     f"the same stage: a chain never reads the bus of a neighbour of its stage, "
                                     f"and a block reads only the buses of the chains of its stage")
                if not any(STAGES.index(s) < STAGES.index(stage) for s in stages):
                    raise ChainError(f"stage '{stage}': '{u.chain.name}' reads {bus} before the chain '{by}' writes it: "
                                     f"read it as it was at the end of the previous loop (`{bus}@prev`)")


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
        return {unit.in_name, unit.chain.out_ch} | {bus for _f, bus, _p in reads} | {bus for _f, bus in writes}
    buses = {unit.in_name, unit.chain.out_ch}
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
                                 f"({c2.in_ch} -> {c2.out_ch}, was {c1.in_ch} -> {c1.out_ch}): "
                                 f"a replacement keeps the in and out of the chain")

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

    _check_authors_and_reads(units)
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
