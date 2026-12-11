#!/usr/bin/env python3
"""
combus_builder/chains.py — a `.cbchain` file: one processing chain, generated as C++.

A chain is written in YAML: its input, its output and its steps (a processor and its
configuration).  The builder checks it against the sheets of the processors
(proc_sheet.py) and the channels of the node, then writes ONE self-contained header
per chain, `combus_chain_<name>.h`: the configuration of each step, its own state, the
array of processors and the descriptor of the chain.

    chain: brake_input
    requires: [HAS_REMOTE, HAS_INPUT_PROC]
    in:  BRAKE_STICK
    out: BRAKE_BUS
    steps:
      - { name: brake_center, fn: cb_center_fn, cfg: {} }
      - { name: brake_abs,    fn: cb_abs_fn }
      - { name: brake_scale,  fn: cb_scale_fn,  cfg: { inMax: 32768, outMax: 65535 } }

The flags of `requires` guard the whole content of the header: the chain exists on the
boards that define them, as the channels of a `.cb` do.  See doc/WIP - ComBus
processors.md, sections 5.2 and 5.5.
"""

from __future__ import annotations

import difflib
import re
from dataclasses import dataclass, field
from pathlib import Path

from .parser import parse_yaml_file
from .proc_sheet import ProcSheetError, Sheet, constants_used, render_cfg

CHAIN_KEYS = ("chain", "stage", "level", "requires", "in", "out", "steps", "channels")
LEVELS = ("minimal", "sim")
REQUIRED_KEYS = ("chain", "in", "out", "steps")
STEP_KEYS = ("name", "fn", "cfg", "in", "out")

_IDENT = re.compile(r"^[a-z][a-z0-9_]*$")
_KIND_ENUM = {"analog": "AnalogComBusID", "digital": "DigitalComBusID"}


class ChainError(Exception):
    """A `.cbchain` file is invalid, or names something that does not exist."""


@dataclass(frozen=True)
class Step:
    """One step of a chain: a processor, its configuration, its secondary channels."""
    name: str
    fn: str
    cfg: dict | None
    in_ch: str | None
    out_ch: str | None


@dataclass(frozen=True)
class Chain:
    """A chain as written in its file."""
    name: str
    stage: str | None
    requires: list[str]
    in_ch: str
    out_ch: str
    steps: list[Step] = field(default_factory=list)
    path: Path = Path("?")
    level: str = "minimal"


# =============================================================================
# 1. READING
# =============================================================================

def parse_chain(doc, path: Path) -> Chain:
    """Check the shape of a `.cbchain` document and return the chain."""
    where = Path(path).name
    if not isinstance(doc, dict):
        raise ChainError(f"{where}: a chain is a mapping")
    for key in doc:
        if key not in CHAIN_KEYS:
            raise ChainError(f"{where}: unknown key '{key}' (allowed: {', '.join(CHAIN_KEYS)})")
    for key in REQUIRED_KEYS:
        if key not in doc:
            raise ChainError(f"{where}: the key '{key}' is required")

    name = doc["chain"]
    if not isinstance(name, str) or not _IDENT.match(name):
        raise ChainError(f"{where}: the name of the chain '{name}' is not an identifier (lower case, digits, _)")

    requires = doc.get("requires") or []
    if not isinstance(requires, list) or not all(isinstance(r, str) for r in requires):
        raise ChainError(f"{where}: `requires` is a list of flags")

    raw_steps = doc["steps"]
    if not isinstance(raw_steps, list):
        raise ChainError(f"{where}: `steps` is a list (empty for a plain copy)")

    level = doc.get("level", "minimal")
    if level not in LEVELS:
        raise ChainError(f"{where}: the level is one of {', '.join(LEVELS)}, got {level!r}")

    steps: list[Step] = []
    seen: set[str] = set()
    for raw in raw_steps:
        if not isinstance(raw, dict):
            raise ChainError(f"{where}: a step is a mapping")
        for key in raw:
            if key not in STEP_KEYS:
                raise ChainError(f"{where}: step: unknown key '{key}' (allowed: {', '.join(STEP_KEYS)})")
        for key in ("name", "fn"):
            if key not in raw:
                raise ChainError(f"{where}: a step needs '{key}'")
        sname = raw["name"]
        if not isinstance(sname, str) or not _IDENT.match(sname):
            raise ChainError(f"{where}: the step name '{sname}' is not an identifier")
        if sname in seen:
            raise ChainError(f"{where}: the step name '{sname}' is used twice")
        seen.add(sname)
        cfg = raw.get("cfg")
        if cfg is not None and not isinstance(cfg, dict):
            raise ChainError(f"{where}: step '{sname}': `cfg` is a mapping of fields")
        steps.append(Step(sname, raw["fn"], cfg, raw.get("in"), raw.get("out")))

    return Chain(name, doc.get("stage"), list(requires), doc["in"], doc["out"], steps, Path(path), level)


def load_chains(paths: list[Path]) -> list[Chain]:
    """Read several `.cbchain` files; in a folder, a chain is written once per level."""
    chains: list[Chain] = []
    where: dict[tuple, Path] = {}
    for path in paths:
        _p, _label, data = parse_yaml_file(Path(path))
        chain = parse_chain(data, Path(path))
        key = (chain.name, chain.level, Path(path).parent)
        if key in where:
            raise ChainError(f"the chain '{chain.name}' is written twice: {where[key]} and {path}")
        where[key] = Path(path)
        chains.append(chain)
    return chains


# =============================================================================
# 2. WRITING
# =============================================================================

def _camel(name: str) -> str:
    return "".join(part.capitalize() for part in name.split("_"))


def symbol_base(chain: Chain) -> str:
    """The base of the C++ names of a chain: `Steering`, or `SteeringSim` for its sim level."""
    return _camel(chain.name) + ("Sim" if chain.level == "sim" else "")


def header_name(chain: Chain) -> str:
    """The generated header of a chain."""
    return f"combus_chain_{chain.name}{'_sim' if chain.level == 'sim' else ''}.h"


def _suggest(name: str, known) -> str:
    near = difflib.get_close_matches(str(name), list(known), n=1)
    return f" (did you mean '{near[0]}'?)" if near else ""


def _channel(chain: Chain, role: str, name: str, kinds: dict[str, str]) -> str:
    """`AnalogComBusID::NAME` or `DigitalComBusID::NAME`, for a channel that exists."""
    if name not in kinds:
        raise ChainError(f"{chain.path.name}: {role} '{name}' is not a channel{_suggest(name, kinds)}")
    enum = _KIND_ENUM.get(kinds[name])
    if enum is None:
        raise ChainError(f"{chain.path.name}: {role} '{name}' is of type {kinds[name]}, which a chain cannot read")
    return f"{enum}::{name}"


def render_chain(chain: Chain, sheet: Sheet, kinds: dict[str, str], src_root: Path) -> str:
    """The text of `combus_chain_<name>.h`."""
    where = chain.path.name
    cname = symbol_base(chain)
    in_id = _channel(chain, "the input", chain.in_ch, kinds)
    out_id = _channel(chain, "the output", chain.out_ch, kinds)

    includes: list[str] = []
    uses_norm = False
    cfg_blocks: list[str] = []
    state_lines: list[str] = []
    proc_blocks: list[str] = []

    for step in chain.steps:
        label = f"{where}: step '{step.name}'"
        info = sheet.procs.get(step.fn)
        if info is None:
            raise ChainError(f"{label}: the processor '{step.fn}' is unknown{_suggest(step.fn, sheet.procs)}")
        if info.path is None:
            raise ChainError(f"{label}: the processor '{step.fn}' has no header")
        try:
            inc = info.path.resolve().relative_to(Path(src_root).resolve()).as_posix()
        except ValueError as e:
            raise ChainError(f"{label}: the header of '{step.fn}' is not under {src_root}") from e
        if inc not in includes:
            includes.append(inc)

        sname = cname + _camel(step.name)
        lines = [f"\t{{ .name = \"{step.name}\","]
        if step.in_ch is not None:
            lines.append(f"\t  .inCh  = {_channel(chain, f'the input of step {step.name}', step.in_ch, kinds)},")
        if step.out_ch is not None:
            lines.append(f"\t  .outCh = {_channel(chain, f'the output of step {step.name}', step.out_ch, kinds)},")
        lines.append(f"\t  .fn    = {step.fn},")

        if info.cfg is None:
            if step.cfg is not None:
                raise ChainError(f"{label}: '{step.fn}' has no configuration, remove `cfg`")
        else:
            if step.cfg is None:
                raise ChainError(f"{label}: '{step.fn}' has a configuration ({info.cfg}): write its `cfg`")
            try:
                body = render_cfg(sheet, info.cfg, step.cfg, where=label)
            except ProcSheetError as e:
                raise ChainError(str(e)) from e
            uses_norm = uses_norm or bool(constants_used(body))
            sym = f"k{sname}Cfg"
            cfg_blocks.append(f"static constexpr {info.cfg} {sym} {{" + (f"\n{body}\n" if body else "") + "};")
            lines.append(f"\t  .cfg   = &{sym},")

        if info.state is not None:
            ssym = f"g{sname}State"
            state_lines.append(f"static {info.state} {ssym} {{}};")
            lines.append(f"\t  .state = &{ssym},")
        lines.append("\t},")
        proc_blocks.append("\n".join(lines))

    out: list[str] = []
    out.append(f"// GENERATED by the ComBus Builder from {where}: do not edit.")
    out.append("")
    out.append("#pragma once")
    out.append("")
    if chain.requires:
        out.append("#if " + " && ".join(f"defined({flag})" for flag in chain.requires))
        out.append("")
    out.append("#include <cstdint>")
    out.append("#include <iterator>   // std::size")
    out.append("")
    out.append("#include <combus.h>                  // AnalogComBusID, DigitalComBusID (generated)")
    out.append("#include <struct/combus_proc_struct.h>  // CbProc, CbChain")
    for inc in includes:
        out.append(f"#include <{inc}>")
    if uses_norm:
        out.append("#include <core/system/combus/combus_res.h>   // the constants of the bus norm (CbusSide, CbusMaxVal...)")
    out.append("")
    out.append("")
    if cfg_blocks:
        out.append("\n\n".join(cfg_blocks))
        out.append("")
    if state_lines:
        out.append("\n".join(state_lines))
        out.append("")
    out.append("")
    if proc_blocks:
        out.append(f"static CbProc k{cname}Procs[] = {{")
        out.append("\n".join(proc_blocks))
        out.append("};")
        out.append("")
        out.append("")
    out.append(f"static CbChain k{cname}Chain = {{")
    out.append(f"\t.name      = \"{chain.name}\",")
    out.append(f"\t.inCh      = {in_id},")
    out.append(f"\t.outCh     = {out_id},")
    if proc_blocks:
        out.append(f"\t.procs     = k{cname}Procs,")
        out.append(f"\t.procCount = static_cast<uint8_t>(std::size(k{cname}Procs)),")
    else:
        out.append("\t.procs     = nullptr,")
        out.append("\t.procCount = 0u,")
    out.append("};")
    out.append("")
    out.append(f"static inline void reset{cname}Chain()")
    out.append("{")
    for line in state_lines:
        out.append(f"\t{line.split()[2]} = {{}};")
    out.append("}")
    if chain.requires:
        out.append("")
        out.append("#endif")
    return "\n".join(out) + "\n"


def emit_chains(chains: list[Chain], sheet: Sheet, kinds: dict[str, str], src_root: Path, out_dir: Path) -> list[Path]:
    """Write `combus_chain_<name>.h` for each chain into `out_dir`; return the paths."""
    from .generator import _safe_write   # local: generator imports this module
    written: list[Path] = []
    for chain in chains:
        path = Path(out_dir) / header_name(chain)
        _safe_write(path, render_chain(chain, sheet, kinds, src_root))
        written.append(path)
    return written

# EOF chains.py
