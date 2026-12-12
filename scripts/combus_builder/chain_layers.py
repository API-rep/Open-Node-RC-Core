#!/usr/bin/env python3
"""
combus_builder/chain_layers.py — the stack of the chains.

A chain (one subsystem) has a section per STAGE: `processing` runs at every level,
`simulation` only at the `sim` level.  The identity of a piece is (chain name, stage).

The same chain may be written again closer to the machine: core
(`core/config/combus/chains/`), then machine type (`core/config/machines/<type>/`), then
machine (`machines/`).  The closest piece wins, section by section: a file of the machine
may hold the `simulation` section only.

The rules are checked here, and written out as `combus_chains.h`: one array of sections
per stage.  See doc/WIP - ComBus processors.md, section 5.9.

  - A bus has ONE author: the chain whose `out` it is, or that writes it from a step.
  - A chain reads, "this loop", the inputs, the buses of the EARLIER stages, and its own;
    never the bus another chain writes at the same stage.
  - A module (code that holds a whole section) reads the same, and also the buses the
    CHAINS of its own stage write: at a stage, the chains run first, then the modules.
    It never reads a bus another module writes at its stage.
  - To read what a bus held at the end of the previous loop, a step writes `in: BUS@prev`,
    a module `field=BUS@prev` in its fiche.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

from .chains import STAGES, Chain, ChainError, Section, header_name, symbol_base
from .proc_sheet import ModuleInfo

# Where a chain is written, the closest to the machine last: it wins.
_ORIGINS = (("core/config/combus/chains/", 0), ("core/config/machines/", 1), ("machines/", 2))


@dataclass(frozen=True)
class Unit:
    """A section that runs on the board: the file that provides it, its stage, where it starts from."""
    chain: Chain
    stage: str
    in_name: str
    module: ModuleInfo | None = None     # the module that holds the section, if there is one

    @property
    def section(self) -> Section:
        return self.chain.sections[self.stage]

    @property
    def is_module(self) -> bool:
        return self.module is not None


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
    if unit.module is not None:
        return {bus for _f, bus in unit.module.writes}
    return {unit.chain.out_ch} | {s.out_ch for s in unit.section.steps if s.out_ch}


def reads_now(unit: Unit) -> set[str]:
    """The buses a section reads as they are at its point of the stack (not `@prev`)."""
    if unit.module is not None:
        return {bus for _f, bus, prev in unit.module.reads if not prev}
    return {unit.in_name} | {s.in_ch for s in unit.section.steps if s.in_ch and not s.in_prev}


def _side_outputs(chain: Chain, stage: str, modules: dict[str, ModuleInfo]) -> set[str]:
    """The buses a section writes besides the `out` of its chain."""
    section = chain.sections[stage]
    if section.module is not None:
        info = modules.get(section.module)
        return {bus for _f, bus in info.writes} - {chain.out_ch} if info else set()
    return {s.out_ch for s in section.steps if s.out_ch}


def _check_replaces(new: Chain, old: Chain, stage: str, modules: dict[str, ModuleInfo]) -> None:
    lost = sorted(_side_outputs(old, stage, modules) - _side_outputs(new, stage, modules))
    if lost:
        raise ChainError(f"{new.path.name} replaces the section '{stage}' of {old.path.name} ('{old.name}') but does "
                         f"not write {', '.join(lost)}: a replacement writes at least what it replaces")


def _check_authors_and_reads(units: dict[str, list[Unit]]) -> None:
    """One author per bus; who reads what, at which stage."""
    author: dict[str, str] = {}
    written_at: dict[str, dict[str, set[str]]] = {}           # bus -> stage -> {"chain", "module"}
    for stage in STAGES:
        for u in units[stage]:
            for bus in sorted(outputs(u)):
                if author.setdefault(bus, u.chain.name) != u.chain.name:
                    raise ChainError(f"{bus} is written by the chains '{author[bus]}' and '{u.chain.name}': "
                                     f"a bus has one author")
                written_at.setdefault(bus, {}).setdefault(stage, set()).add("module" if u.is_module else "chain")

    for stage in STAGES:
        for u in units[stage]:
            for bus in sorted(reads_now(u)):
                by = author.get(bus)
                if by is None or by == u.chain.name:
                    continue
                stages = written_at[bus]
                if stage in stages:
                    # The chains of a stage run before its modules: a module may read what a chain wrote.
                    if u.is_module and stages[stage] == {"chain"}:
                        continue
                    raise ChainError(f"stage '{stage}': '{u.chain.name}' reads {bus}, which the chain '{by}' writes at "
                                     f"the same stage: a chain never reads the bus of a neighbour of its stage, "
                                     f"and a module reads only the buses of the chains of its stage")
                if not any(STAGES.index(s) < STAGES.index(stage) for s in stages):
                    raise ChainError(f"stage '{stage}': '{u.chain.name}' reads {bus} before the chain '{by}' writes it: "
                                     f"read it as it was at the end of the previous loop (`{bus}@prev`)")


def resolve_layers(chains: list[Chain], src_root: Path, flags: set[str],
                   modules: dict[str, ModuleInfo] | None = None) -> dict[str, list[Unit]]:
    """The sections that run on the board, for each stage, after replacements and checks, sorted by name.

    `modules`: the modules of the sheets, by name; a section may name one only if it is there.
    """
    modules = modules or {}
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
                _check_replaces(pieces[-1][1], lower, stage, modules)
            top = pieces[-1][1]
            in_name = top.in_ch if stage == first_stage[name] else top.out_ch
            held = top.sections[stage].module
            if held is not None:
                if held not in modules:
                    raise ChainError(f"{top.path.name}: section '{stage}': the module '{held}' is unknown")
                if top.out_ch not in {bus for _f, bus in modules[held].writes}:
                    raise ChainError(f"{top.path.name}: the module '{held}' does not write `{top.out_ch}`, "
                                     f"the output of the chain '{name}'")
                found.append(Unit(top, stage, in_name, modules[held]))
                continue
            if top.sections[stage].is_copy and in_name == top.out_ch:
                continue                                     # a copy of a bus onto itself: nothing to run
            found.append(Unit(top, stage, in_name))
        units[stage] = found

    _check_authors_and_reads(units)
    return units


def render_stages(layers: dict[str, list[Unit]]) -> str:
    """The text of `combus_chains.h`: the chains and the modules of each stage."""
    used = {header_name(u.chain, u.stage) for units in layers.values() for u in units}

    out = ["// GENERATED by the ComBus Builder: the chains and the modules of each stage. Do not edit.", "",
           "#pragma once", "", "#include <cstdint>", "", "#include <struct/combus_proc_struct.h>  // CbChain, CbModule"]
    out += [f"#include <{name}>" for name in sorted(used)]
    out += ["", ""]

    for stage in STAGES:
        for kind, label, ctype in ((False, "Chain", "CbChain"), (True, "Module", "CbModule")):
            units = [u for u in layers.get(stage, []) if u.is_module == kind]
            name = f"k{stage.capitalize()}{label}"
            if units:
                out.append(f"static {ctype} {name}s[] = {{")
                out += [f"\tk{symbol_base(u.chain, u.stage)}Chain," for u in units]
                out.append("};")
            else:
                out.append(f"static {ctype}* const {name}s = nullptr;")
            out.append(f"static constexpr uint8_t {name}Count = {len(units)}u;")
            out.append("")

    out += ["", "/** @brief Give the simulation sections a fresh state (zero): the level is entered, or the machine is not running. */",
            "", "inline void combus_simulation_reset()", "{"]
    out += [f"\treset{symbol_base(u.chain, u.stage)}Chain();" for u in layers.get("simulation", [])]
    out += ["}", "",
            "/** @brief Give every section a fresh state. */", "",
            "inline void combus_chains_reset()", "{"]
    out += [f"\treset{symbol_base(u.chain, u.stage)}Chain();" for stage in STAGES for u in layers.get(stage, [])]
    out += ["}"]
    return "\n".join(out) + "\n"

# EOF chain_layers.py
