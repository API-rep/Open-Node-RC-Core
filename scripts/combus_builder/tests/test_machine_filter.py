"""The files of a machine: read only by the builds of that machine.

Rule (owner, 2026-12-19): a file under `machines/config/machines/<x>/` belongs to the machine <x>,
and is read only by a build that defines `MACHINE_<X>`, the name of the folder in capitals.  The
same rule as for the type (`MACHINE_TYPE_<X>` and `core/config/machines/<x>/`), one level closer;
a folder of a machine cannot start with `type_`.
"""

import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.machine_type import (MachineDirError, filter_files_by_machine, machine_dir_of,
                                                 machine_flag)
from scripts.combus_builder.parser import ParseError, discover_config_files

SRC = REPO_ROOT / "src"
VOLVO_KEY = SRC / "machines" / "config" / "machines" / "volvo_A60H_bruder" / "chains" / "key.cbchain"


def _tree(root: Path, *files: str) -> Path:
    for f in files:
        p = root / f
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text("chain: x\nin: A\nout: B\n", encoding="utf-8")
    return root


def test_the_folder_of_a_machine_is_found_in_the_path():
    assert machine_dir_of(Path("src/machines/config/machines/volvo_A60H_bruder/chains/key.cbchain")) == "volvo_A60H_bruder"
    assert machine_dir_of(Path("src/core/config/machines/dumper_truck/chains/brake.cbchain")) is None
    assert machine_dir_of(Path("src/core/system/modules/key/key.cbchain")) is None


def test_a_file_directly_in_the_folder_of_the_machines_belongs_to_none():
    assert machine_dir_of(Path("src/machines/config/machines/machines.h")) is None


def test_the_flag_of_a_machine_is_the_name_of_its_folder_in_capitals():
    assert machine_flag("volvo_A60H_bruder") == "MACHINE_VOLVO_A60H_BRUDER"


def test_a_folder_of_a_machine_cannot_read_as_a_machine_type():
    with pytest.raises(MachineDirError, match="type_"):
        machine_flag("type_dumper")


def test_the_files_of_the_machine_of_the_build_are_kept_the_others_left():
    files = [Path("src/machines/config/machines/a/chains/key.cbchain"),
             Path("src/machines/config/machines/b/chains/key.cbchain"),
             Path("src/core/system/modules/key/key.cbchain")]
    assert filter_files_by_machine(files, {"MACHINE_A"}) == [files[0], files[2]]
    assert filter_files_by_machine(files, {"MACHINE_B"}) == [files[1], files[2]]


def test_without_a_machine_no_file_of_a_machine_is_kept():
    files = [Path("src/machines/config/machines/a/chains/key.cbchain"), Path("src/core/system/modules/key/key.cbchain")]
    assert filter_files_by_machine(files, None) == [files[1]]
    assert filter_files_by_machine(files, {"MACHINE_TYPE_A"}) == [files[1]]


def test_the_discovery_applies_the_filter(tmp_path):
    root = _tree(tmp_path / "src", "machines/config/machines/a/chains/k.cbchain",
                 "machines/config/machines/b/chains/k.cbchain", "core/system/modules/m/m.cbchain")
    found = {p.relative_to(root).as_posix() for p in discover_config_files(root, None, {"MACHINE_A"})}
    assert found == {"machines/config/machines/a/chains/k.cbchain", "core/system/modules/m/m.cbchain"}


def test_the_discovery_refuses_a_folder_named_like_a_type(tmp_path):
    root = _tree(tmp_path / "src", "machines/config/machines/type_x/chains/k.cbchain")
    with pytest.raises(ParseError, match="type_"):
        discover_config_files(root, None, {"MACHINE_TYPE_X"})


def test_the_key_of_the_volvo_is_read_by_the_volvo_only():
    assert VOLVO_KEY.is_file()
    assert VOLVO_KEY in discover_config_files(SRC, "dumper_truck", {"MACHINE_VOLVO_A60H_BRUDER"})
    assert VOLVO_KEY not in discover_config_files(SRC, "dumper_truck", {"MACHINE_OTHER_DUMPER"})
    assert VOLVO_KEY not in discover_config_files(SRC, "dumper_truck")
