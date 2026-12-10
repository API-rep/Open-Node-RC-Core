#!/usr/bin/env python3
"""
combus_builder/proc_sheet.py — the sheet of a processor, read from its header.

A processor declares itself in its C++ header, with one annotation per function:

    /// @cbproc cb_btn_push_fn  cfg=CbBtnCfg  state=CbBtnState  [stateless]

The structure of its configuration is read from the same header (and the enumerations
it uses from the headers that define them), so that a configuration written in YAML is
named by the FIELDS of the C++ structure: no second lexicon to keep in step.

A field is an integer, a bool, an enumeration or `std::optional` of those.  Anything else
(a pointer, a nested structure) cannot be written in a configuration: it stays in C++.
A bound is written once, in the comment of the field: `@range lo..hi`.

The reader never evaluates C++: a default value is opaque, a field that is not written keeps
the default of the structure.  See doc/WIP - ComBus processors.md, sections 5.3 and 5.5.
"""

from __future__ import annotations

import difflib
import re
from dataclasses import dataclass, replace
from pathlib import Path

INT_TYPES: dict[str, tuple[int, int]] = {
    "uint8_t":  (0, 255),
    "uint16_t": (0, 65535),
    "uint32_t": (0, 2**32 - 1),
    "int8_t":   (-128, 127),
    "int16_t":  (-32768, 32767),
    "int32_t":  (-2**31, 2**31 - 1),
}


# The constants of the bus norm (core/system/combus/combus_res.h), for an integer field of a
# configuration.  The name is emitted as it is, so that the C++ keeps its derivation from
# `combus_t`; the value is the one of a 16-bit bus, used to check the range of the field.
_BUS_MAX = 65535
BUS_CONSTANTS: dict[str, int] = {
    "CbusMinVal":  0,
    "CbusNeutral": _BUS_MAX >> 1,
    "CbusSide":    _BUS_MAX - (_BUS_MAX >> 1),   # one side of the neutral: half of the resolution
    "CbusMaxVal":  _BUS_MAX,
}


def constants_used(text: str) -> list[str]:
    """The constants of the bus norm that a rendered configuration uses, in order, once each."""
    found: list[str] = []
    for name in re.findall(r"=\s*(Cbus\w+)\s*,", text):
        if name in BUS_CONSTANTS and name not in found:
            found.append(name)
    return found


class ProcSheetError(Exception):
    """A header is unreadable as a processor sheet, or a configuration does not fit its structure."""


@dataclass(frozen=True)
class Field:
    """One field of a configuration structure."""
    type: str                       # as written in the header
    name: str
    has_default: bool
    range: tuple[int, int] | None   # `@range lo..hi`
    kind: str = "unsupported"       # int | bool | enum | optional | unsupported
    inner: str | None = None        # type inside std::optional


@dataclass(frozen=True)
class ProcInfo:
    """One processor function: its configuration and state structures."""
    fn: str
    cfg: str | None
    state: str | None
    stateless: bool
    path: Path | None = None


@dataclass
class Sheet:
    """What the headers say: the processors, their structures, the enumerations."""
    procs: dict[str, ProcInfo]
    structs: dict[str, list[Field]]
    enums: dict[str, list[str]]


# =============================================================================
# 1. READING A HEADER
# =============================================================================

_PROC = re.compile(r"^\s*(?:///|\*)\s*@cbproc\s+(\w+)((?:\s+\w+=\w+)*)(\s+stateless)?\s*$", re.M)
_ENUM = re.compile(r"enum\s+class\s+(\w+)\s*(?::\s*\w+)?\s*\{(.*?)\}\s*;", re.S)
_STRUCT = re.compile(r"^struct\s+(\w+)\s*\{\n(.*?)^\};", re.S | re.M)
_FIELD = re.compile(r"^\s*(?P<type>(?:const\s+)?[\w:]+(?:<[^>]+>)?\s*\*?)\s*(?P<name>\w+)\s*(?P<default>=[^;]+)?;\s*(?P<doc>///<.*)?$")
_RANGE = re.compile(r"@range\s+(-?\d+)\.\.(-?\d+)")


def _strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def parse_header(text: str, path: Path | None = None) -> Sheet:
    """Read the processors, structures and enumerations of one header (kinds not yet decided)."""
    procs: dict[str, ProcInfo] = {}
    for m in _PROC.finditer(text):
        attrs = dict(kv.split("=") for kv in m.group(2).split())
        procs[m.group(1)] = ProcInfo(m.group(1), attrs.get("cfg"), attrs.get("state"), m.group(3) is not None, path)

    enums: dict[str, list[str]] = {}
    for m in _ENUM.finditer(_strip_comments(text)):
        entries = [e.strip() for e in m.group(2).split(",") if e.strip()]
        enums[m.group(1)] = [re.match(r"\w+", e).group(0) for e in entries]

    structs: dict[str, list[Field]] = {}
    for m in _STRUCT.finditer(text):
        fields: list[Field] = []
        for line in m.group(2).split("\n"):
            if re.match(r"^\s*///<", line) and fields:
                last = fields[-1]
                extra = line
                fields[-1] = replace(last, range=last.range or _range_of(extra))
                continue
            f = _FIELD.match(line)
            if f is None:
                continue
            doc = f.group("doc") or ""
            fields.append(Field(type=re.sub(r"\s+", " ", f.group("type")).strip(), name=f.group("name"),
                                has_default=f.group("default") is not None,
                                range=_range_of(doc)))
        structs[m.group(1)] = fields
    return Sheet(procs, structs, enums)


def _range_of(doc: str) -> tuple[int, int] | None:
    m = _RANGE.search(doc)
    return (int(m.group(1)), int(m.group(2))) if m else None


# =============================================================================
# 2. LOADING SEVERAL HEADERS
# =============================================================================

def _classify(field: Field, enums: dict[str, list[str]], where: str) -> Field:
    t = field.type
    inner = None
    m = re.fullmatch(r"std::optional<\s*(\w+)\s*>", t)
    if m:
        inner, kind = m.group(1), "optional"
    else:
        inner, kind = t, None

    if inner in INT_TYPES:
        base = "int"
    elif inner == "bool":
        base = "bool"
    elif inner in enums:
        base = "enum"
    else:
        return replace(field, kind="unsupported", inner=None)

    if field.range is not None:
        if base != "int":
            raise ProcSheetError(f"{where}: {field.name}: `@range` is for an integer")
        lo, hi = INT_TYPES[inner]
        if field.range[0] > field.range[1] or field.range[0] < lo or field.range[1] > hi:
            raise ProcSheetError(f"{where}: {field.name}: range {field.range[0]}..{field.range[1]} is outside "
                                 f"the range of {inner} ({lo}..{hi})")
    return replace(field, kind=kind or base, inner=inner)


def load_headers(paths: list[Path]) -> Sheet:
    """Read several headers and merge them: a processor, a structure or an enumeration once."""
    procs: dict[str, ProcInfo] = {}
    structs: dict[str, list[Field]] = {}
    enums: dict[str, list[str]] = {}
    where_of: dict[str, Path] = {}

    for path in paths:
        sheet = parse_header(Path(path).read_text(encoding="utf-8", errors="replace"), Path(path))
        for table, items, label in ((procs, sheet.procs, "processor"), (structs, sheet.structs, "structure"),
                                    (enums, sheet.enums, "enumeration")):
            for name, value in items.items():
                if name in table:
                    raise ProcSheetError(f"{path}: {label} '{name}' is already declared in {where_of.get(label + name)}")
                table[name] = value
                where_of[label + name] = path

    for name, fields in list(structs.items()):
        structs[name] = [_classify(f, enums, f"{name}") for f in fields]

    for info in procs.values():
        for ref in (info.cfg, info.state):
            if ref is not None and ref not in structs:
                raise ProcSheetError(f"{info.path}: processor '{info.fn}' names the structure '{ref}', "
                                     f"which is not declared in the headers read")
    return Sheet(procs, structs, enums)


# =============================================================================
# 3. WRITING A CONFIGURATION
# =============================================================================

def _render_value(sheet: Sheet, struct: str, f: Field, value, where: str) -> str:
    head = f"{where}: {struct}.{f.name}"
    inner = f.inner or ""
    base = "int" if inner in INT_TYPES else "bool" if inner == "bool" else "enum"

    if f.kind == "optional" and value is None:
        return "std::nullopt"

    if base == "bool":
        if not isinstance(value, bool):
            raise ProcSheetError(f"{head}: expected true or false, got {value!r}")
        return "true" if value else "false"

    if base == "int":
        lo, hi = f.range if f.range is not None else INT_TYPES[inner]
        if isinstance(value, str):
            if value not in BUS_CONSTANTS:
                near = difflib.get_close_matches(value, list(BUS_CONSTANTS), n=1)
                hint = f" (did you mean '{near[0]}'?)" if near else ""
                raise ProcSheetError(f"{head}: '{value}' is not a constant of the bus norm "
                                     f"({', '.join(BUS_CONSTANTS)}){hint}")
            if not lo <= BUS_CONSTANTS[value] <= hi:
                raise ProcSheetError(f"{head}: {value} = {BUS_CONSTANTS[value]} is outside {lo}..{hi}")
            return value
        if isinstance(value, bool) or not isinstance(value, int):
            raise ProcSheetError(f"{head}: expected an integer, got {value!r}")
        if not lo <= value <= hi:
            raise ProcSheetError(f"{head}: {value} is outside {lo}..{hi}")
        return f"{value}u" if inner.startswith("u") else str(value)

    allowed = sheet.enums[inner]
    if not isinstance(value, str) or value not in allowed:
        raise ProcSheetError(f"{head}: {value!r} is not a value of {inner}, allowed: {', '.join(allowed)}")
    return f"{inner}::{value}"


def render_cfg(sheet: Sheet, struct: str, values: dict, where: str) -> str:
    """The fields of a designated initialiser of `struct`, in declaration order, from `values`."""
    if struct not in sheet.structs:
        raise ProcSheetError(f"{where}: unknown configuration structure '{struct}'")
    fields = sheet.structs[struct]
    by_name = {f.name: f for f in fields}

    for key in values:
        if key not in by_name:
            near = difflib.get_close_matches(key, list(by_name), n=1)
            hint = f" (did you mean '{near[0]}'?)" if near else ""
            raise ProcSheetError(f"{where}: {struct} has no field '{key}'{hint}")
        f = by_name[key]
        if f.kind == "unsupported":
            raise ProcSheetError(f"{where}: {struct}.{key} ({f.type}) cannot be written in a configuration: "
                                 f"keep this configuration in C++")

    missing = [f.name for f in fields if f.kind != "unsupported" and not f.has_default
               and f.name not in values]
    if missing:
        raise ProcSheetError(f"{where}: {struct}: {', '.join(missing)} must be written (no default in the structure)")

    lines = [f"\t.{f.name} = {_render_value(sheet, struct, f, values[f.name], where)}," for f in fields if f.name in values]
    return "\n".join(lines)

# EOF proc_sheet.py
