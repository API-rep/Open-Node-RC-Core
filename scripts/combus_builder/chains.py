#!/usr/bin/env python3
"""
combus_builder/chains.py — a `.cbchain` file: one subsystem, written as ONE chain with an
`in`, an `out` and up to three stages; generated as C++.

A chain is written in YAML.  Its bus `out` is read and written again at each stage, so
that the value it carries is the one of the point of the stack where it is read:

    chain: brake
    in:  BRAKE_STICK
    out: BRAKE_BUS
    requires: [HAS_REMOTE, HAS_INPUT_PROC]

    steps:                               # the BODY: every level, no key (a plain copy if absent)
      - abs:                             # the name of the step, its fields under it
          fn: cb_abs_fn
      - scale:
          fn: cb_scale_fn
          cfg:
            inMax: CbusSide
            outMax: CbusMaxVal

    processing:                          # the `sim` level only: the commands, split and held
      requires: [HAS_SIM_PROC]
      steps: [...]

    simulation:                          # the `sim` level only: the machine reacts
      requires: [HAS_SIM_PROC]
      block: name                       # or steps: [...]
      reads:  { field: BUS, other: BUS }        # the buses of a block, field by field
      writes: { result: BUS }

The body is the `minimal` chain; `body: none` removes it, for a chain that only exists at `sim`.
A stage without `steps` is a plain copy.  The first stage of the chain reads `in`, the
next ones read `out` again.  A step may read a secondary channel (`in:`).

The thread of a chain is its own: its `in`, its `out` and the side buses it writes are read
now, as the stages hand them on.  Every other bus, the ones another chain writes and the
inputs, is read as it was at the end of the previous loop (the snapshot of the head of the
loop): the chains talk to each other with one loop of delay, so that the order in which they
run never matters.  The inputs written by the code before the snapshot are not late.

The builder checks the chain against the sheets of the processors (proc_sheet.py) and
the channels of the node, then writes ONE self-contained header per chain and stage,
`combus_chain_<name>_<stage>.h` (stage: `body`, `processing`, `simulation`): the configuration
of each step, its own state, the array of processors and the descriptor of the section.

The flags of `requires` guard the whole content of a header: the chain exists on the
boards that define them, as the channels of a `.cb` do.  The outer `requires` always wins:
a chain without all its flags has no section and no step; a section without all its flags
has no step; a step (a contributor) may add its own flags, and is left out when they are
not all defined.  See doc/WIP - ComBus
processors.md, section 5.9.
"""

from __future__ import annotations

import difflib
import re
from dataclasses import dataclass, field
from pathlib import Path

from .parser import parse_yaml_file
from .proc_sheet import BlockInfo, ProcSheetError, Sheet, constants_used, render_cfg

BODY = "body"                                   # the chain itself: every level
SECTION_STAGES = ("processing", "simulation")   # the `sim` level only, written as a section
STAGES = (BODY,) + SECTION_STAGES
BODY_KEYS = ("steps", "block", "cfg", "reads", "writes")   # the body is written at the top of the file
CHAIN_KEYS = ("chain", "requires", "in", "out", "channels", "body", "protected") + BODY_KEYS + SECTION_STAGES
# What a replacement may change (`protected:`): `none` everything, `chainOnly` the configurations only (the
# chain, its steps and its block, is protected), `configOnly` the chain only (the configurations are
# protected), `full` nothing (the chain cannot be replaced).  `none` when the key is absent.
PROTECTIONS = ("none", "chainOnly", "configOnly", "full")
# A chain without a seed: `in: none` (the value starts from 0, its first step sets it).
NO_INPUT = "none"
SECTION_KEYS = ("requires", "steps", "block", "cfg", "reads", "writes")
REQUIRED_KEYS = ("chain", "in", "out")
STEP_KEYS = ("name", "fn", "cfg", "in", "out", "requires")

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
    requires: list[str] = field(default_factory=list)   # the flags the step needs, on top of those of its chain and section


@dataclass(frozen=True)
class Section:
    """What a chain does at one stage: steps of processors, or a block."""
    stage: str
    requires: list[str] = field(default_factory=list)
    steps: list[Step] = field(default_factory=list)
    block: str | None = None
    cfg: dict | None = None            # the configuration of the block
    reads: dict = field(default_factory=dict)    # field of the block -> bus
    writes: dict = field(default_factory=dict)   # field of the block -> bus

    @property
    def is_copy(self) -> bool:
        """No step and no block: the value of the pipeline passes unchanged."""
        return not self.steps and self.block is None


@dataclass(frozen=True)
class Chain:
    """A chain as written in its file."""
    name: str
    requires: list[str]
    in_ch: str | None                # None: `in: none`, the chain has no seed
    out_ch: str
    sections: dict[str, Section] = field(default_factory=dict)
    path: Path = Path("?")
    protected: str = "none"          # PROTECTIONS


# =============================================================================
# 1. READING
# =============================================================================

def _parse_step(raw, where: str, seen: set[str]) -> Step:
    if not isinstance(raw, dict):
        raise ChainError(f"{where}: a step is a mapping")
    # The form of the files: the name of the step is its key, its fields under it (`- abs:` then
    # `fn: cb_abs_fn` indented).  The form with a `name:` field is read too.
    if len(raw) == 1:
        (key, fields), = raw.items()
        if key not in STEP_KEYS:
            if not isinstance(fields, dict):
                raise ChainError(f"{where}: step '{key}': its fields are a mapping, under its name")
            if "name" in fields:
                raise ChainError(f"{where}: step '{key}': the name is the key of the step, not a field")
            raw = {"name": key, **fields}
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

    in_ch = raw.get("in")
    requires = raw.get("requires") or []
    if not isinstance(requires, list) or not all(isinstance(r, str) for r in requires):
        raise ChainError(f"{where}: step '{sname}': `requires` is a list of flags")

    return Step(sname, raw["fn"], cfg, in_ch, raw.get("out"), list(requires))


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

    block = raw.get("block")
    if block is not None and (not isinstance(block, str) or not _IDENT.match(block)):
        raise ChainError(f"{where}: section '{stage}': the block name '{block}' is not an identifier")
    if block is not None and raw.get("steps"):
        raise ChainError(f"{where}: section '{stage}': a section has `steps` or a `block`, not both")

    cfg = raw.get("cfg")
    if cfg is not None and block is None:
        raise ChainError(f"{where}: section '{stage}': `cfg` configures a `block` (a step has its own `cfg`)")
    if cfg is not None and not isinstance(cfg, dict):
        raise ChainError(f"{where}: section '{stage}': `cfg` is a mapping of fields")

    bound: dict[str, dict] = {}
    for key in ("reads", "writes"):
        value = raw.get(key)
        if value is None:
            bound[key] = {}
            continue
        if block is None:
            raise ChainError(f"{where}: section '{stage}': `{key}` binds the buses of a `block`")
        if not isinstance(value, dict) or not all(isinstance(k, str) and isinstance(v, str) for k, v in value.items()):
            raise ChainError(f"{where}: section '{stage}': `{key}` is a mapping `field: BUS`")
        bound[key] = value

    read_map = dict(bound["reads"])

    raw_steps = raw.get("steps") or []
    if not isinstance(raw_steps, list):
        raise ChainError(f"{where}: section '{stage}': `steps` is a list")
    steps = [_parse_step(s, where, seen) for s in raw_steps]
    return Section(stage, list(requires), steps, block, cfg, read_map, dict(bound["writes"]))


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
        if not isinstance(doc[key], str):
            raise ChainError(f"{where}: `{key}` is the name of a channel")
    if doc["out"] == NO_INPUT:
        raise ChainError(f"{where}: `out: none` is refused: a chain writes its `out` (only `in` may be `none`)")
    in_ch = None if doc["in"] == NO_INPUT else doc["in"]

    protected = doc.get("protected", "none")
    if protected not in PROTECTIONS:
        raise ChainError(f"{where}: `protected: {protected}` is unknown (allowed: {', '.join(PROTECTIONS)})")

    requires = doc.get("requires") or []
    if not isinstance(requires, list) or not all(isinstance(r, str) for r in requires):
        raise ChainError(f"{where}: `requires` is a list of flags")

    sections: dict[str, Section] = {}
    seen: set[str] = set()                           # step names are unique in the whole chain

    body_keys = {k: doc[k] for k in BODY_KEYS if k in doc}
    if "body" in doc:
        if doc["body"] != "none":
            raise ChainError(f"{where}: `body` is only written `body: none` (the body is the top of the file)")
        if body_keys:
            raise ChainError(f"{where}: `body: none` and {', '.join(body_keys)} at the top of the file: "
                             f"a chain without a body has none")
    else:
        sections[BODY] = _parse_section(BODY, body_keys, where, seen)

    for stage in SECTION_STAGES:
        if stage in doc:
            sections[stage] = _parse_section(stage, doc[stage], where, seen)
    if not sections:
        raise ChainError(f"{where}: a chain has at least one stage (the body, {', '.join(SECTION_STAGES)})")

    return Chain(name, list(requires), in_ch, doc["out"], sections, Path(path), protected)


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
    """The flags a stage needs: those of the chain, then those of its section (the body has none of its own)."""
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


def own_buses(chain: Chain) -> set[str]:
    """The thread of the chain: its `in`, its `out`, and every bus it writes from a step or a block.

    These are read now.  Any other bus is read in the snapshot of the previous loop.
    """
    own = {b for b in (chain.in_ch, chain.out_ch) if b is not None}
    for section in chain.sections.values():
        own |= {step.out_ch for step in section.steps if step.out_ch}
        own |= set(section.writes.values())
    return own


def block_bindings(chain: Chain, stage: str, info: BlockInfo):
    """The buses of a block, in the order of its fiche, as its chain binds them: `(reads, writes)`.

    `reads` is a list of `(field, bus, read in the snapshot of the previous loop)`, `writes` of
    `(field, bus)`.  Every field of the fiche is bound once, no other is, and the `out` of the chain is
    among the buses written.
    """
    section = chain.sections[stage]
    label = f"{chain.path.name}: section '{stage}': block '{info.fn}'"

    for key, bound, known in (("reads", section.reads, info.reads), ("writes", section.writes, info.writes)):
        missing = [f for f in known if f not in bound]
        if missing:
            raise ChainError(f"{label}: bind {', '.join(missing)} in `{key}:`")
        extra = [f for f in bound if f not in known]
        if extra:
            raise ChainError(f"{label}: `{key}:` binds '{extra[0]}', which the block does not {key[:-1]}"
                             f"{_suggest(extra[0], known)}")

    own = own_buses(chain)
    reads = [(f, section.reads[f], section.reads[f] not in own) for f in info.reads]
    writes = [(f, section.writes[f]) for f in info.writes]

    if chain.out_ch not in [bus for _f, bus in writes]:
        raise ChainError(f"{label}: no field is bound to `{chain.out_ch}`, the output of the chain: "
                         f"bind one of the fields it writes to it, in `writes:`")
    return reads, writes


def _render_block(chain: Chain, stage: str, sheet: Sheet, kinds: dict[str, str], src_root: Path) -> str:
    """The text of `combus_chain_<name>_<stage>.h` for a section held by a block."""
    where = chain.path.name
    section = chain.sections[stage]
    cname = symbol_base(chain, stage)

    info = sheet.blocks.get(section.block)
    if info is None:
        raise ChainError(f"{where}: section '{stage}': the block '{section.block}' is unknown"
                         f"{_suggest(section.block, sheet.blocks)}")
    label = f"{where}: block '{info.fn}'"
    include = _include_of(info.path, src_root, label)

    read_list, write_list = block_bindings(chain, stage, info)

    def binding(field_name: str, bus: str, prev: bool) -> str:
        enum_id = _channel(chain, f"the bus of the field '{field_name}'", bus, kinds)
        return f"\t{{ offsetof({info.io}, {field_name}), {enum_id}, {'true' if prev else 'false'} }},"

    reads = [binding(f, bus, prev) for f, bus, prev in read_list]
    writes = [binding(f, bus, False) for f, bus in write_list]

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
    out: list[str] = [f"// GENERATED by the ComBus Builder from {where} (section {stage}, block {info.fn}): do not edit.",
                      "", "#pragma once", ""]
    if flags:
        out += ["#if " + " && ".join(f"defined({flag})" for flag in flags), ""]
    out += ["#include <cstddef>   // offsetof", "#include <cstdint>", "",
            "#include <combus.h>                  // AnalogComBusID, DigitalComBusID (generated)",
            "#include <struct/combus_proc_struct.h>  // CbBlock, CbBlockBinding",
            f"#include <{include}>"]
    if uses_norm:
        out.append("#include <core/system/combus/combus_res.h>   // the constants of the bus norm (CbusSide, CbusMaxVal...)")
    out += ["", ""]
    if cfg_block:
        out += [cfg_block]
    if info.state is not None:
        out.append(f"static {info.state} g{cname}State {{}};")
    out += [f"static {info.io} g{cname}Io {{}};", "", ""]
    out += [f"static const CbBlockBinding k{cname}Reads[] = {{"] + reads + ["};", ""]
    out += [f"static const CbBlockBinding k{cname}Writes[] = {{"] + writes + ["};", "", ""]
    out += [f"static void k{cname}Call(const void* cfg, void* state, void* io)", "{",
            "\t(void)cfg; (void)state;", f"\t{info.fn}({', '.join(args)});", "}", "", ""]
    out += [f"static CbBlock k{cname}Chain = {{",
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
    if section.block is not None:
        return _render_block(chain, stage, sheet, kinds, src_root)
    cname = symbol_base(chain, stage)
    in_id = "std::nullopt" if in_name is None else _channel(chain, "the input", in_name, kinds)
    out_id = _channel(chain, "the output", chain.out_ch, kinds)

    own = own_buses(chain)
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
            if step.in_ch not in own:
                lines.append("\t  .inPrev = true,")           # the bus of another chain, or an input: the snapshot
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
    from .generator import _safe_write   # local: generator imports this block
    written: list[Path] = []
    for chain, stage, in_name in units:
        path = Path(out_dir) / header_name(chain, stage)
        _safe_write(path, render_section(chain, stage, in_name, sheet, kinds, src_root))
        written.append(path)
    return written

# EOF chains.py
