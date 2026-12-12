#!/usr/bin/env python3
"""
combus_builder/chains.py — a `.cbchain` file: one subsystem, written as ONE chain with an
`in`, an `out` and one section per stage; generated as C++.

A chain is written in YAML.  Its bus `out` is read and written again at each stage, so
that the value it carries is the one of the point of the stack where it is read:

    chain: brake
    in:  BRAKE_STICK
    out: BRAKE_BUS

    processing:                          # runs at every level
      requires: [HAS_REMOTE, HAS_INPUT_PROC]
      steps:
        - { name: abs,   fn: cb_abs_fn }
        - { name: scale, fn: cb_scale_fn, cfg: { inMax: CbusSide, outMax: CbusMaxVal } }

    simulation:                          # runs at the `sim` level only
      requires: [HAS_SIM_PROC]
      steps: [...]                       # or `module: name`

A section without `steps` is a plain copy.  The first section of the chain reads `in`,
the next ones read `out` again.  A step may read a secondary channel (`in:`), either as
it is at this point of the stack, or as it was at the end of the previous loop
(`in: BUS@prev`).

The builder checks the chain against the sheets of the processors (proc_sheet.py) and
the channels of the node, then writes ONE self-contained header per chain and stage,
`combus_chain_<name>_<stage>.h`: the configuration of each step, its own state, the array
of processors and the descriptor of the section.

The flags of `requires` guard the whole content of a header: the chain exists on the
boards that define them, as the channels of a `.cb` do.  See doc/WIP - ComBus
processors.md, section 5.9.
"""

from __future__ import annotations

import difflib
import re
from dataclasses import dataclass, field
from pathlib import Path

from .parser import parse_yaml_file
from .proc_sheet import ProcSheetError, Sheet, constants_used, render_cfg

STAGES = ("processing", "simulation")
CHAIN_KEYS = ("chain", "requires", "in", "out", "channels") + STAGES
SECTION_KEYS = ("requires", "steps", "module", "cfg")
REQUIRED_KEYS = ("chain", "in", "out")
STEP_KEYS = ("name", "fn", "cfg", "in", "out")
PREV_SUFFIX = "@prev"

_IDENT = re.compile(r"^[a-z][a-z0-9_]*$")
_KIND_ENUM = {"analog": "AnalogComBusID", "digital": "DigitalComBusID"}


class ChainError(Exception):
    """A `.cbchain` file is invalid, or names something that does not exist."""


@dataclass(frozen=True)
class Step:
    """One step of a section: a processor, its configuration, its secondary channels."""
    name: str
    fn: str
    cfg: dict | None
    in_ch: str | None
    out_ch: str | None
    in_prev: bool = False     # the input is read as it was at the end of the previous loop


@dataclass(frozen=True)
class Section:
    """What a chain does at one stage: steps of processors, or a module."""
    stage: str
    requires: list[str] = field(default_factory=list)
    steps: list[Step] = field(default_factory=list)
    module: str | None = None
    cfg: dict | None = None            # the configuration of the module

    @property
    def is_copy(self) -> bool:
        """No step and no module: the value of the pipeline passes unchanged."""
        return not self.steps and self.module is None


@dataclass(frozen=True)
class Chain:
    """A chain as written in its file."""
    name: str
    requires: list[str]
    in_ch: str
    out_ch: str
    sections: dict[str, Section] = field(default_factory=dict)
    path: Path = Path("?")


# =============================================================================
# 1. READING
# =============================================================================

def _parse_step(raw, where: str, seen: set[str]) -> Step:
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

    in_ch, in_prev = raw.get("in"), False
    if isinstance(in_ch, str) and in_ch.endswith(PREV_SUFFIX):
        in_ch, in_prev = in_ch[:-len(PREV_SUFFIX)], True
    return Step(sname, raw["fn"], cfg, in_ch, raw.get("out"), in_prev)


def _parse_section(stage: str, raw, where: str, seen: set[str]) -> Section:
    if raw is None:
        return Section(stage)                       # `processing:` alone: a plain copy
    if not isinstance(raw, dict):
        raise ChainError(f"{where}: the section '{stage}' is a mapping")
    for key in raw:
        if key not in SECTION_KEYS:
            raise ChainError(f"{where}: section '{stage}': unknown key '{key}' (allowed: {', '.join(SECTION_KEYS)})")

    requires = raw.get("requires") or []
    if not isinstance(requires, list) or not all(isinstance(r, str) for r in requires):
        raise ChainError(f"{where}: section '{stage}': `requires` is a list of flags")

    module = raw.get("module")
    if module is not None and (not isinstance(module, str) or not _IDENT.match(module)):
        raise ChainError(f"{where}: section '{stage}': the module name '{module}' is not an identifier")
    if module is not None and raw.get("steps"):
        raise ChainError(f"{where}: section '{stage}': a section has `steps` or a `module`, not both")

    cfg = raw.get("cfg")
    if cfg is not None and module is None:
        raise ChainError(f"{where}: section '{stage}': `cfg` configures a `module` (a step has its own `cfg`)")
    if cfg is not None and not isinstance(cfg, dict):
        raise ChainError(f"{where}: section '{stage}': `cfg` is a mapping of fields")

    raw_steps = raw.get("steps") or []
    if not isinstance(raw_steps, list):
        raise ChainError(f"{where}: section '{stage}': `steps` is a list")
    steps = [_parse_step(s, where, seen) for s in raw_steps]
    return Section(stage, list(requires), steps, module, cfg)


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

    for key in ("in", "out"):
        if not isinstance(doc[key], str) or doc[key].endswith(PREV_SUFFIX):
            raise ChainError(f"{where}: `{key}` is the name of a channel (the previous loop is read by a step)")

    requires = doc.get("requires") or []
    if not isinstance(requires, list) or not all(isinstance(r, str) for r in requires):
        raise ChainError(f"{where}: `requires` is a list of flags")

    sections: dict[str, Section] = {}
    seen: set[str] = set()                           # step names are unique in the whole chain
    for stage in STAGES:
        if stage in doc:
            sections[stage] = _parse_section(stage, doc[stage], where, seen)
    if not sections:
        raise ChainError(f"{where}: a chain has at least one section ({', '.join(STAGES)})")

    return Chain(name, list(requires), doc["in"], doc["out"], sections, Path(path))


def load_chains(paths: list[Path]) -> list[Chain]:
    """Read several `.cbchain` files; in a folder, a chain is written once."""
    chains: list[Chain] = []
    where: dict[tuple, Path] = {}
    for path in paths:
        _p, _label, data = parse_yaml_file(Path(path))
        chain = parse_chain(data, Path(path))
        key = (chain.name, Path(path).parent)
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


def symbol_base(chain: Chain, stage: str) -> str:
    """The base of the C++ names of a section: `BrakeProcessing`, `SteeringSimulation`."""
    return _camel(chain.name) + _camel(stage)


def header_name(chain: Chain, stage: str) -> str:
    """The generated header of a section."""
    return f"combus_chain_{chain.name}_{stage}.h"


def guard_flags(chain: Chain, stage: str) -> list[str]:
    """The flags a section needs: those of the chain, then those of the section."""
    flags = list(chain.requires)
    flags += [f for f in chain.sections[stage].requires if f not in flags]
    return flags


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


def _include_of(path: Path | None, src_root: Path, label: str) -> str:
    """The `#include` path of a header, relative to the source root."""
    if path is None:
        raise ChainError(f"{label}: no header")
    try:
        return path.resolve().relative_to(Path(src_root).resolve()).as_posix()
    except ValueError as e:
        raise ChainError(f"{label}: the header is not under {src_root}") from e


def _render_module(chain: Chain, stage: str, sheet: Sheet, kinds: dict[str, str], src_root: Path) -> str:
    """The text of `combus_chain_<name>_<stage>.h` for a section held by a module."""
    where = chain.path.name
    section = chain.sections[stage]
    cname = symbol_base(chain, stage)

    info = sheet.modules.get(section.module)
    if info is None:
        raise ChainError(f"{where}: section '{stage}': the module '{section.module}' is unknown"
                         f"{_suggest(section.module, sheet.modules)}")
    label = f"{where}: module '{info.fn}'"
    include = _include_of(info.path, src_root, label)

    if chain.out_ch not in [bus for _f, bus in info.writes]:
        raise ChainError(f"{label}: the module does not write `{chain.out_ch}`, the output of the chain: "
                         f"add it to its `@writes`")

    def binding(field_name: str, bus: str, prev: bool) -> str:
        enum_id = _channel(chain, f"the bus of the field '{field_name}'", bus, kinds)
        return f"\t{{ offsetof({info.io}, {field_name}), {enum_id}, {'true' if prev else 'false'} }},"

    reads = [binding(f, bus, prev) for f, bus, prev in info.reads]
    writes = [binding(f, bus, False) for f, bus in info.writes]

    cfg_block = ""
    if info.cfg is None:
        if section.cfg is not None:
            raise ChainError(f"{label}: has no configuration, remove `cfg`")
    else:
        if section.cfg is None:
            raise ChainError(f"{label}: has a configuration ({info.cfg}): write its `cfg`")
        try:
            body = render_cfg(sheet, info.cfg, section.cfg, where=label)
        except ProcSheetError as e:
            raise ChainError(str(e)) from e
        cfg_block = f"static constexpr {info.cfg} k{cname}Cfg {{" + (f"\n{body}\n" if body else "") + "};\n"
    uses_norm = bool(cfg_block) and bool(constants_used(cfg_block))

    args = []
    if info.cfg is not None:
        args.append(f"*static_cast<const {info.cfg}*>(cfg)")
    if info.state is not None:
        args.append(f"*static_cast<{info.state}*>(state)")
    args.append(f"*static_cast<{info.io}*>(io)")

    flags = guard_flags(chain, stage)
    out: list[str] = [f"// GENERATED by the ComBus Builder from {where} (section {stage}, module {info.fn}): do not edit.",
                      "", "#pragma once", ""]
    if flags:
        out += ["#if " + " && ".join(f"defined({flag})" for flag in flags), ""]
    out += ["#include <cstddef>   // offsetof", "#include <cstdint>", "",
            "#include <combus.h>                  // AnalogComBusID, DigitalComBusID (generated)",
            "#include <struct/combus_proc_struct.h>  // CbModule, CbModuleBinding",
            f"#include <{include}>"]
    if uses_norm:
        out.append("#include <core/system/combus/combus_res.h>   // the constants of the bus norm (CbusSide, CbusMaxVal...)")
    out += ["", ""]
    if cfg_block:
        out += [cfg_block]
    if info.state is not None:
        out.append(f"static {info.state} g{cname}State {{}};")
    out += [f"static {info.io} g{cname}Io {{}};", "", ""]
    out += [f"static const CbModuleBinding k{cname}Reads[] = {{"] + reads + ["};", ""]
    out += [f"static const CbModuleBinding k{cname}Writes[] = {{"] + writes + ["};", "", ""]
    out += [f"static void k{cname}Call(const void* cfg, void* state, void* io)", "{",
            "\t(void)cfg; (void)state;", f"\t{info.fn}({', '.join(args)});", "}", "", ""]
    out += [f"static CbModule k{cname}Chain = {{",
            f"\t.name       = \"{chain.name}\",",
            f"\t.fn         = k{cname}Call,",
            f"\t.cfg        = {'&k' + cname + 'Cfg' if info.cfg is not None else 'nullptr'},",
            f"\t.state      = {'&g' + cname + 'State' if info.state is not None else 'nullptr'},",
            f"\t.io         = &g{cname}Io,",
            f"\t.reads      = k{cname}Reads,",
            f"\t.readCount  = static_cast<uint8_t>(sizeof(k{cname}Reads) / sizeof(k{cname}Reads[0])),",
            f"\t.writes     = k{cname}Writes,",
            f"\t.writeCount = static_cast<uint8_t>(sizeof(k{cname}Writes) / sizeof(k{cname}Writes[0])),",
            "};", "",
            f"static inline void reset{cname}Chain()", "{"]
    if info.state is not None:
        out.append(f"\tg{cname}State = {{}};")
    out += [f"\tg{cname}Io = {{}};", "}"]
    if flags:
        out += ["", "#endif"]
    return "\n".join(out) + "\n"


def render_section(chain: Chain, stage: str, in_name: str, sheet: Sheet, kinds: dict[str, str],
                   src_root: Path) -> str:
    """The text of `combus_chain_<name>_<stage>.h`; `in_name` is the channel the section starts from."""
    where = chain.path.name
    section = chain.sections[stage]
    if section.module is not None:
        return _render_module(chain, stage, sheet, kinds, src_root)
    cname = symbol_base(chain, stage)
    in_id = _channel(chain, "the input", in_name, kinds)
    out_id = _channel(chain, "the output", chain.out_ch, kinds)

    includes: list[str] = []
    uses_norm = False
    cfg_blocks: list[str] = []
    state_lines: list[str] = []
    proc_blocks: list[str] = []

    for step in section.steps:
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
            if step.in_prev:
                lines.append("\t  .inPrev = true,")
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

    flags = guard_flags(chain, stage)
    out: list[str] = []
    out.append(f"// GENERATED by the ComBus Builder from {where} (section {stage}): do not edit.")
    out.append("")
    out.append("#pragma once")
    out.append("")
    if flags:
        out.append("#if " + " && ".join(f"defined({flag})" for flag in flags))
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
    if flags:
        out.append("")
        out.append("#endif")
    return "\n".join(out) + "\n"


def emit_sections(units, sheet: Sheet, kinds: dict[str, str], src_root: Path, out_dir: Path) -> list[Path]:
    """Write `combus_chain_<name>_<stage>.h` for each (chain, stage, in_name) of `units`; return the paths."""
    from .generator import _safe_write   # local: generator imports this module
    written: list[Path] = []
    for chain, stage, in_name in units:
        path = Path(out_dir) / header_name(chain, stage)
        _safe_write(path, render_section(chain, stage, in_name, sheet, kinds, src_root))
        written.append(path)
    return written

# EOF chains.py
