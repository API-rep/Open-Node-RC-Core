"""
The package of a processing chain is a `.cbchain` file (renamed from `.cbproc`,
WIP ComBus processors, section 5.2).

  E1  A `.cbchain` is discovered, and its `channels:` are read like those of a `.cb`.
  E2  A `.cbproc` is refused, with the new name in the message: the extension
      will mean a named step (a processor and its configuration) later, so an
      old file must never be read under the new meaning.
  E3  The refusal holds under every machine type and in a subfolder.
"""

import pytest

from scripts.combus_builder import parser
from scripts.combus_builder.parser import ParseError, discover_config_files

CHANNELS = "channels:\n- id: SOME_BUS\n  type: analog\n  scope: SYSTEM\n  theme: core\n  value: 0\n"


def _tree(tmp_path, name):
    src = tmp_path / "src"
    (src / "core" / "sub").mkdir(parents=True)
    (src / "core" / "sub" / name).write_text(CHANNELS, encoding="utf-8")
    return src


def test_e1_a_cbchain_is_discovered(tmp_path):
    src = _tree(tmp_path, "pack.cbchain")
    assert [p.name for p in discover_config_files(src)] == ["pack.cbchain"]


def test_e1_a_cbchain_has_the_chain_type_label():
    assert parser.EXTENSION_TYPE[".cbchain"] == "chain_def"
    assert ".cbchain" in parser.CONFIG_EXTENSIONS


def test_e2_a_cbproc_is_refused_and_names_the_new_extension(tmp_path):
    src = _tree(tmp_path, "pack.cbproc")
    with pytest.raises(ParseError) as exc:
        discover_config_files(src)
    assert ".cbchain" in str(exc.value.message)
    assert exc.value.path.name == "pack.cbproc"


def test_e3_the_refusal_holds_whatever_the_machine_type(tmp_path):
    src = _tree(tmp_path, "pack.cbproc")
    with pytest.raises(ParseError):
        discover_config_files(src, machine_type="dumper_truck")


def test_e2_the_old_extension_is_no_longer_a_config_extension():
    assert ".cbproc" not in parser.CONFIG_EXTENSIONS
