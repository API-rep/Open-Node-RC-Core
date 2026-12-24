#!/usr/bin/env python3
"""
combus_builder/parser.py — Discovery + minimal YAML parsing.

Scope:
  - Determine the buildroot of the node currently built by PlatformIO.
  - Recursively walk the buildroot and collect every file whose extension
    matches the centralized CONFIG_EXTENSIONS set.
  - Exclude .pio/ explicitly.
  - Do NOT sort or canonize the results at this stage (raw order is kept).
  - For each discovered file: identify its type by extension, load YAML,
    verify minimal structural coherence, store the raw/parsed data with
    its source path.

Out of scope (the next modules):
  - Canonical sort (scope, type, theme, id).
  - CPPDEFINES resolution as business logic.
  - C++ header generation.
  - MD5 computation.
  - Full field validation.
  - Processor lookup.
  - .cbchain wiring.

Buildroot strategy:
  Prefer the value already resolved by PlatformIO / SCons when available
  (env["PROJECT_SRC_DIR"] or env["PROJECT_DIR"] + "/src"). Fall back to
  "<project_root>/src" if the env is not provided (CLI / standalone mode).
  The buildroot is NEVER hardcoded to a specific node (machines/,
  remotes/, ...): the actual src_dir is taken from the
  PlatformIO configuration for the environment currently being built.

Machine type: the discovery takes an optional `machine_type`.  Files
under `core/config/machines/<other_type>/` are excluded from the result
(without machine type, every machine type profile is).  The filter is
applied AFTER the file walk (single implementation) and BEFORE parsing —
so the canonization, the diffusion and the generation all operate on the
already-filtered pool.  It runs ONCE for the whole node (not per board):
the orchestrator (combus_scons_hook._generate_combus_action) calls
discover_and_parse() exactly once, before the diffusion.

Couplers: a coupler (core/config/couplers/<name>/) is never discovered;
links.py reads the couplers the node declares.

Usage as PlatformIO extra_script:
    extra_scripts = pre:scripts/combus_builder.py
where scripts/combus_builder.py is a thin wrapper that calls
discover_and_parse(env).

Standalone usage:
    python -m combus_builder.parser /path/to/project
"""

from __future__ import annotations

import os
import sys
from pathlib import Path
from typing import Any

from .proc_sheet import project_enums

try:
    import yaml
except ImportError:  # pragma: no cover
    sys.stderr.write(
        "[combus_builder] FATAL: PyYAML is required. "
        "Install it via `pip install pyyaml`.\n"
    )
    raise


# =============================================================================
# CONFIG EXTENSIONS (centralized, easy to extend)
# =============================================================================

CONFIG_EXTENSIONS: set[str] = {
    ".cb",
    ".cbchain",
}

# Recognized extension -> type label (used only for diagnostic/routing).
# The parser does NOT impose a structural mapping between extension and
# YAML schema beyond routing to the right parser entry point.
EXTENSION_TYPE: dict[str, str] = {
    ".cb": "channel_def",
    ".cbchain": "chain_def",
}

# The old name of a chain package.  The extension will mean a named step (a
# processor and its configuration) later: an old file is refused, never read
# under the new meaning (WIP ComBus processors, section 5.2).
RENAMED_EXTENSIONS: dict[str, str] = {
    ".cbproc": ".cbchain",
}

# Explicitly excluded top-level directories (in addition to .pio/).
EXCLUDED_DIRS: set[str] = {
    ".pio",
    ".git",
    "__pycache__",
    "node_modules",
}


# =============================================================================
# BUILDROOT RESOLUTION
# =============================================================================

def resolve_buildroot(env: Any | None, project_root: Path | None = None) -> Path:
    """
    Resolve the buildroot (src dir) of the current PlatformIO environment.

    Priority:
      1. env["PROJECT_SRC_DIR"]  (canonical PlatformIO 6.x variable)
      2. env["PROJECT_DIR"] + "/src"  (fallback)
      3. project_root + "/src"  (explicit override, e.g. CLI mode)
      4. cwd + "/src"  (last fallback)

    The buildroot is ALWAYS the project src_dir, never a per-node
    subdirectory. The parser does not need to know which node is being
    built — it only needs to know where source code lives.
    """
    if env is not None:
        try:
            src_dir = env.get("PROJECT_SRC_DIR") if hasattr(env, "get") else env["PROJECT_SRC_DIR"]
            if src_dir:
                return Path(src_dir).resolve()
        except (KeyError, AttributeError):
            pass
        try:
            proj_dir = env["PROJECT_DIR"]
            return (Path(proj_dir) / "src").resolve()
        except (KeyError, AttributeError):
            pass

    if project_root is not None:
        return (project_root / "src").resolve()

    return (Path.cwd() / "src").resolve()


# =============================================================================
# DISCOVERY
# =============================================================================

def discover_config_files(
    buildroot: Path,
    machine_type: str | None = None,
    machine_flags=None,
) -> list[Path]:
    """
    Recursively walk `buildroot` and return every file whose extension
    is in CONFIG_EXTENSIONS.

    - .pio/ is excluded explicitly.
    - Other noisy directories (git, pycache, node_modules) are excluded.
    - Results are returned in raw os.walk order (no sort, no canonicalization).

    Args:
      buildroot:    the source dir to walk.
      machine_type: optional active machine type (e.g. "dumper_truck").
                    When provided, files under
                    core/config/machines/<other_type>/ are excluded from
                    the result. When None (default), every machine type
                    profile is excluded (see filter_files_by_machine_type).
      machine_flags: the flags of the build. A file under
                    machines/config/machines/<x>/ is kept only if they hold
                    MACHINE_<X> (see filter_files_by_machine). None: no
                    machine, every file of a machine is excluded.

    The machine-type filter is applied HERE — after the file walk, before
    the returned list is consumed by the rest of the pipeline.  The filter
    thus runs ONCE per node (not per board) and the diffusion operates on
    the already-filtered pool.
    """
    if not buildroot.is_dir():
        raise FileNotFoundError(
            f"buildroot does not exist or is not a directory: {buildroot}"
        )

    found: list[Path] = []
    for dirpath, dirnames, filenames in os.walk(buildroot):
        # In-place prune of excluded directories (avoids descending into them).
        dirnames[:] = [d for d in dirnames if d not in EXCLUDED_DIRS]

        for name in filenames:
            ext = os.path.splitext(name)[1].lower()
            if ext in RENAMED_EXTENSIONS:
                raise ParseError(
                    Path(dirpath) / name,
                    f"the extension `{ext}` is renamed `{RENAMED_EXTENSIONS[ext]}` "
                    f"(the package of a processing chain): rename the file",
                )
            if ext in CONFIG_EXTENSIONS:
                found.append(Path(dirpath) / name)

    # Machine-type filter. Done AFTER the walk so we keep a single
    # implementation (this is the only place where the full set of files
    # is materialised). The helper is pure and unit-tested separately.
    # Always filtered: without machine type, no machine type profile is
    # kept either (see filter_files_by_machine_type).
    # Local import to keep parser.py importable even if the machine_type
    # module is in flux.
    from .machine_type import MachineDirError, filter_files_by_machine, filter_files_by_machine_type
    found = filter_files_by_machine_type(found, machine_type)
    try:
        found = filter_files_by_machine(found, machine_flags)
    except MachineDirError as e:
        raise ParseError(buildroot, str(e)) from e

    # A coupler (core/config/couplers/<name>/) is read apart,
    # only for the couplers declared by the node (links.load_coupler_channels),
    # never by discovery.
    found = [p for p in found if not _is_coupler_path(p)]

    # The catalogue of BASE channel models (core/config/combus/channels/) is read apart too:
    # only the models picked by the machine type enter the node (catalogue.py).
    found = [p for p in found if not is_catalogue_path(p)]

    return found


def is_catalogue_path(path: Path) -> bool:
    """True iff `path` is under core/config/combus/channels/ (the catalogue of BASE channel models)."""
    parts = path.parts
    return any(parts[i:i + 4] == ("core", "config", "combus", "channels") for i in range(len(parts) - 3))


def _is_coupler_path(path: Path) -> bool:
    """True iff `path` is under core/config/couplers/."""
    parts = path.parts
    return any(parts[i:i + 3] == ("core", "config", "couplers") for i in range(len(parts) - 2))


# =============================================================================
# PARSING
# =============================================================================

class ParseError(Exception):
    """Raised when a YAML file is invalid or structurally inexploitable."""

    def __init__(self, path: Path, message: str, line: int | None = None,
                 column: int | None = None):
        self.path = path
        self.message = message
        self.line = line
        self.column = column
        loc = f" (line {line}, col {column})" if line is not None else ""
        super().__init__(f"{path}: {message}{loc}")


def parse_yaml_file(path: Path) -> tuple[Path, str, Any]:
    """
    Load a YAML file and return (path, type_label, parsed_data).

    `type_label` is derived from the extension via EXTENSION_TYPE and is
    provided for downstream routing only. This function does NOT validate
    business fields — it only checks that the YAML loaded to a usable
    Python object (dict at the top level for our schemas).

    Raises ParseError with file path and (when available) line/column.
    """
    ext = path.suffix.lower()
    type_label = EXTENSION_TYPE.get(ext, "unknown")
    if type_label == "unknown":
        # Should not happen since we filter by CONFIG_EXTENSIONS, but guard
        # against a future extension being added without a type label.
        raise ParseError(path, f"unknown extension: {ext}")

    try:
        text = path.read_text(encoding="utf-8")
    except (OSError, UnicodeDecodeError) as e:
        raise ParseError(path, f"cannot read file: {e}") from e

    try:
        data = yaml.safe_load(text)
    except yaml.YAMLError as e:
        mark = getattr(e, "problem_mark", None)
        line = mark.line + 1 if mark is not None else None
        column = mark.column + 1 if mark is not None else None
        raise ParseError(path, f"invalid YAML: {e}", line=line,
                         column=column) from e

    if data is None:
        raise ParseError(path, "empty YAML document")
    if not isinstance(data, dict):
        raise ParseError(
            path,
            f"top-level YAML must be a mapping, got {type(data).__name__}",
        )

    # The default value of a channel is its safe value (sent
    # until the writer has written, taken back when its source is lost). The
    # implicit default of the generator is not always safe: it must be written.
    # By key, whatever the extension: a package may hold its channels.
    for ch in data.get("channels") or []:
        if isinstance(ch, dict) and "value" not in ch:
            raise ParseError(
                path,
                f"channel {ch.get('id')!r}: no `value:`. The default value is the "
                f"safe value of the channel and must be written",
            )
        if isinstance(ch, dict):
            _check_fault_value(path, ch)
            _check_safe_value(path, ch)

    return path, type_label, data


def _check_fault_value(path: Path, ch: dict) -> None:
    """The true safe value of a failsafe alarm is declared `fault`.

    A digital channel of the theme `failsafe` (the failsafe group, "true =
    fault") must declare `value: fault`; `fault` outside that group is an error;
    `high` is refused (a true safe value only makes sense for an alarm).
    """
    if ch.get("type") != "digital":
        return
    cid, theme, value = ch.get("id"), ch.get("theme"), ch.get("value")
    if value == "high":
        raise ParseError(path, f"channel {cid!r}: `value: high` is refused. A true safe value only "
                               f"makes sense for a failsafe alarm, written `value: fault`")
    if theme == "failsafe" and value != "fault":
        raise ParseError(path, f"channel {cid!r}: a digital channel of the theme `failsafe` is an "
                               f"alarm, its safe value is declared `value: fault`")
    if value == "fault" and theme != "failsafe":
        raise ParseError(path, f"channel {cid!r}: `value: fault` belongs to the theme `failsafe` only")


def _is_zero(value: Any) -> bool | None:
    """The value is the number 0: True or False; None when it cannot be told here
    (an enumeration the project does not know: the validation of the channel says why)."""
    if isinstance(value, bool):
        return False
    if isinstance(value, int):
        return value == 0
    text = str(value).strip()
    if text.lstrip("-").isdigit():
        return int(text) == 0
    if text == "CbusMinVal":
        return True
    if "::" in text:
        enum, _, name = text.partition("::")
        number = project_enums().get(enum, {}).get(name)
        return None if number is None else number == 0
    return False


def _check_safe_value(path: Path, ch: dict) -> None:
    """The safe value of an analog channel is its logical zero, on every scope
    (decided by the owner on 2026-10-29).

    `zeroAt: neutral` (a centred channel: a stick, a speed, a way) declares
    `CbusNeutral`; `zeroAt: start` (a size without sign: a brake, an engine speed,
    a gear, a run level) declares 0, as a number, `CbusMinVal` or an enumeration
    value worth 0.  Anything else is refused.
    """
    if ch.get("type") != "analog":
        return
    cid, value = ch.get("id"), ch.get("value")
    if ch.get("zeroAt", "start") == "neutral":
        if value == "CbusNeutral":
            return
        raise ParseError(path, f"channel {cid!r}: `zeroAt: neutral`, its safe value is its logical "
                               f"zero `CbusNeutral`, declared `value: {value}`")
    zero = _is_zero(value)
    if zero is None or zero:
        return
    hint = (" (a centred channel declares `zeroAt: neutral`)" if value == "CbusNeutral" else "")
    raise ParseError(path, f"channel {cid!r}: its safe value is its logical zero, 0 (`zeroAt: start`), "
                           f"declared `value: {value}`{hint}")


def parse_all(files: list[Path]) -> list[tuple[Path, str, Any]]:
    """
    Parse every file in `files`. Returns the list of (path, type, data)
    tuples in the same order as input. Collects errors but does not
    swallow them: the first error is re-raised so the build fails loudly.
    """
    results: list[tuple[Path, str, Any]] = []
    for path in files:
        results.append(parse_yaml_file(path))
    return results


# =============================================================================
# TOP-LEVEL ENTRY POINT
# =============================================================================

def discover_and_parse(
    env: Any | None = None,
    project_root: Path | None = None,
    machine_type: str | None = None,
    machine_flags=None,
) -> tuple[Path, list[Path], list[tuple[Path, str, Any]]]:
    """
    Discovery pipeline: resolve buildroot, discover config files, parse them.

    Returns (buildroot, discovered_files, parsed_data).
    `parsed_data` is a list of (path, type_label, raw_dict) tuples in
    discovery order. No sorting, no filtering, no canonization.

    The optional `machine_type` parameter is forwarded to
    discover_config_files(): files under core/config/machines/<other_type>/
    are excluded before parsing; `machine_flags` likewise keeps the files of
    the machine of the build only (machines/config/machines/<x>/).

    This filter is applied ONCE for the whole node (the orchestrator
    calls discover_and_parse() exactly once, before the diffusion). See
    combus_scons_hook._generate_combus_action for the call site.
    """
    buildroot = resolve_buildroot(env, project_root)
    files = discover_config_files(buildroot, machine_type=machine_type, machine_flags=machine_flags)
    parsed = parse_all(files)
    from .catalogue import check_no_local_base
    check_no_local_base(parsed)
    if machine_type is not None:
        # The BASE of the type: the models its .mtype picks, read from the catalogue.
        from .catalogue import picked_documents
        from .links import load_machine_type_config
        config = load_machine_type_config(buildroot, machine_type)
        parsed = parsed + picked_documents(buildroot, [(name, {}) for name in config.base])
    return buildroot, files, parsed


# =============================================================================
# ENTRY POINTS (PlatformIO + CLI)
# =============================================================================

def _print_report(buildroot: Path, files: list[Path],
                  parsed: list[tuple[Path, str, Any]]) -> None:
    print(f"[combus_builder] buildroot = {buildroot}")
    print(f"[combus_builder] discovered {len(files)} config file(s):")
    for f in files:
        print(f"  - {f}")
    print(f"[combus_builder] parsed {len(parsed)} file(s) successfully")


def main(env: Any) -> int:
    """Discovery entry point usable from a PlatformIO extra_script."""
    try:
        buildroot, files, parsed = discover_and_parse(env)
    except ParseError as e:
        sys.stderr.write(f"[combus_builder] FATAL: {e}\n")
        return 1
    except FileNotFoundError as e:
        sys.stderr.write(f"[combus_builder] FATAL: {e}\n")
        return 1

    _print_report(buildroot, files, parsed)
    return 0


def main_with_root(project_root: Path) -> int:
    """CLI entry point for standalone testing (no PlatformIO env)."""
    try:
        buildroot, files, parsed = discover_and_parse(project_root=project_root)
    except ParseError as e:
        sys.stderr.write(f"[combus_builder] FATAL: {e}\n")
        return 1
    except FileNotFoundError as e:
        sys.stderr.write(f"[combus_builder] FATAL: {e}\n")
        return 1

    _print_report(buildroot, files, parsed)
    return 0


if __name__ == "__main__":
    # CLI mode: optional positional arg = project root.
    if len(sys.argv) > 1:
        root = Path(sys.argv[1]).resolve()
    else:
        root = None
    if root is not None:
        sys.exit(main_with_root(root))
    else:
        sys.exit(main(env=None))
