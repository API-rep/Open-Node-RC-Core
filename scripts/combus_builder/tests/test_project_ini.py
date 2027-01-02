"""The envs of the project, spread over several .ini files: no section is defined twice.

PlatformIO merges the files of ``extra_configs`` without a word: a section written twice (a
suite copied without renaming its env) would silently take the last one.  This test reads
``platformio.ini`` and every file its ``extra_configs`` names, and refuses a duplicate.
"""

import re
from pathlib import Path

import pytest

from scripts.combus_builder.coherence import _extra_config_patterns   # the same reading as list_known_envs()

ROOT = Path(__file__).resolve().parents[3]
SECTION = re.compile(r"^\[([^\]]+)\]\s*$", re.M)


def _config_files(root):
    base = root / "platformio.ini"
    files = [base]
    for pattern in _extra_config_patterns(base.read_text(encoding="utf-8")):
        files.extend(sorted(root.glob(pattern)))
    return files


def _duplicates(files):
    seen = {}
    dups = []
    for f in files:
        for name in SECTION.findall(f.read_text(encoding="utf-8")):
            if name in seen:
                dups.append((name, seen[name], f))
            else:
                seen[name] = f
    return dups


def test_every_extra_config_pattern_finds_a_file():
    base = ROOT / "platformio.ini"
    for pattern in _extra_config_patterns(base.read_text(encoding="utf-8")):
        assert list(ROOT.glob(pattern)), f"extra_configs: no file for {pattern!r}"


def test_no_section_is_defined_twice():
    dups = _duplicates(_config_files(ROOT))
    assert not dups, "sections defined twice: " + ", ".join(f"[{n}] in {a.name} and {b.name}" for n, a, b in dups)


def test_a_duplicate_section_is_found(tmp_path):
    (tmp_path / "platformio.ini").write_text("[platformio]\nextra_configs =\n    more/*.ini\n\n[env:a]\n", encoding="utf-8")
    (tmp_path / "more").mkdir()
    (tmp_path / "more" / "x.ini").write_text("[env:b]\n\n[env:a]\n", encoding="utf-8")
    dups = _duplicates(_config_files(tmp_path))
    assert [d[0] for d in dups] == ["env:a"]
