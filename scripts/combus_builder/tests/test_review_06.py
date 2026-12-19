"""Review 06 of the builder: what it accepted, or lost, without a word.

  - a `channels:` section follows the same rules in every file the builder reads
    (a package of processors may hold its channels): checks, diffusion, couplers;
  - a flag counts with or without a value;
  - the boards of a node describe a SYSTEM channel the same way;
  - a coupler has at least one channel;
  - the id of a channel is a name in capitals, not the one of the counter;
  - a bus, or a view, without any channel of one type compiles.
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.tests._dirs import direction_fields
from scripts.combus_builder.canon import ChannelValidationError, canonize  # noqa: E402
from scripts.combus_builder.diffusion import DiffusionError, diffuse_system_channels  # noqa: E402
from scripts.combus_builder.flags import BuildContext  # noqa: E402
from scripts.combus_builder.generator import GeneratorError, check_main_boards, generate  # noqa: E402
from scripts.combus_builder.links import LinkError, load_coupler_channels, load_type_base_channels  # noqa: E402
from scripts.combus_builder.node_context import NodeContext  # noqa: E402
from scripts.combus_builder.parser import CONFIG_EXTENSIONS, ParseError, parse_yaml_file  # noqa: E402
from scripts.combus_builder.tests._cpp_compiler import find_cpp_compiler  # noqa: E402

SRC = REPO_ROOT / "src"
ALL_EXTENSIONS = sorted(CONFIG_EXTENSIONS)
PACKAGES = [e for e in ALL_EXTENSIONS if e != ".cb"]


def _ctx(*flags, **valued):
    return BuildContext(buildroot=SRC, defines=frozenset(flags), defines_with_value=valued,
                        cppdefines_source="override")


def _ch(id_="TEST_X", type_="analog", scope="SYSTEM", direction=None, **fields):
    if direction is None and scope == "SYSTEM":
        direction = "uplink"
    raw = {"id": id_, "infoName": id_.lower(), "type": type_, "scope": scope, "theme": "core",
           **direction_fields(scope, direction), "value": "low" if type_ == "digital" else "CbusNeutral"}
    raw.update(fields)
    return raw


def _canon(*raws):
    parsed = [(Path(f"ch{i}.cb"), "channel_def", {"channels": [r]}) for i, r in enumerate(raws)]
    return canonize(parsed).canonical_definitions


def _write(path, *lines):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("channels:\n" + "".join(f"  {line}\n" for line in lines), encoding="utf-8")
    return path


def _yaml(id_, type_="digital", scope="BASE", theme="core", direction=None, value="low"):
    out = [f"- id: {id_}", "  infoName: x", f"  type: {type_}", f"  scope: {scope}", f"  theme: {theme}"]
    if scope == "SYSTEM":
        out.append(f"  boardDirection: {direction or 'uplink'}")
    return out + ([f"  value: {value}"] if value else [])


def _node(**boards):
    return NodeContext(mother_env="m", boards={b: _ctx(*flags) for b, flags in boards.items()}, is_node=True)


# --- BUG01, BUG02: the rules of `channels:`, whatever the file ---

def test_there_is_a_package_extension():
    assert PACKAGES, "no extension but .cb: the tests below cannot bite"


@pytest.mark.parametrize("ext", ALL_EXTENSIONS)
def test_bug01_a_safe_value_is_required_in_every_file(tmp_path, ext):
    path = _write(tmp_path / f"a{ext}", *_yaml("TEST_ALARM", theme="failsafe", value=None))
    with pytest.raises(ParseError, match="no `value:`"):
        parse_yaml_file(path)


@pytest.mark.parametrize("ext", ALL_EXTENSIONS)
def test_bug01_an_alarm_is_declared_fault_in_every_file(tmp_path, ext):
    path = _write(tmp_path / f"a{ext}", *_yaml("TEST_ALARM", theme="failsafe", value="low"))
    with pytest.raises(ParseError, match="fault"):
        parse_yaml_file(path)


@pytest.mark.parametrize("ext", ALL_EXTENSIONS)
def test_bug02_the_channels_of_every_file_reach_the_boards_of_a_node(tmp_path, ext):
    parsed = [parse_yaml_file(_write(tmp_path / f"a{ext}", *_yaml("TEST_X", scope="SYSTEM", direction="uplink",
                                                                value="low")))]
    parsed[0][2]["channels"][0]["requires"] = ["FA"]
    out = diffuse_system_channels(parsed, _node(A=["FA"], B=["FB"]))
    for board in ("A", "B"):
        assert [c.id for c in canonize(out[board]).canonical_definitions] == ["TEST_X"], board


@pytest.mark.parametrize("ext", ALL_EXTENSIONS)
def test_bug02_a_coupler_and_a_machine_type_read_every_file(tmp_path, ext):
    # a local channel of the coupler, an input of the type: the BASE is picked, never written in a .cb
    def declare(where, id_, flag):
        if ext == ".cbchain":      # a chain declares its channel under the `requires` of the chain, none of its own
            _write(where, *_yaml(id_, scope="BOARD"))
            where.write_text(f"requires: [{flag}]\n" + where.read_text(encoding="utf-8"), encoding="utf-8")
        else:
            _write(where, *_yaml(id_, scope="BOARD"), f"  requires: [{flag}]")

    declare(tmp_path / "core/config/couplers/cpl" / f"a{ext}", "CPL_X", "HAS_COUPLER_SOCKET_CPL")
    declare(tmp_path / "core/config/machines/kind" / f"a{ext}", "TEST_Y", "HAS_REMOTE")
    assert [c.id for c in load_type_base_channels(tmp_path, "kind")] == ["TEST_Y"]
    assert [c.id for c in load_coupler_channels(tmp_path, "cpl")] == ["CPL_X"]


# --- BUG03: a flag with a value ---

def test_bug03_a_valued_flag_is_seen_by_the_main_board_check():
    boards = {"A": _ctx(HAS_REMOTE="1", IS_MAINBOARD="1"), "B": _ctx(HAS_REMOTE="1")}
    with pytest.raises(GeneratorError, match="board 'B' defines HAS_REMOTE"):
        check_main_boards(boards)


def test_bug03_a_valued_flag_makes_the_main_board(tmp_path):
    chs = _canon(_ch("TEST_X", scope="BASE"), _ch("TEST_D", "digital", "BASE"))
    texts = []
    for i, ctx in enumerate((_ctx("IS_MAINBOARD"), _ctx(IS_MAINBOARD="1"))):
        out = tmp_path / str(i)
        generate(chs, ctx, out, node_mode=True)
        texts.append([line for line in (out / "combus.cpp").read_text(encoding="utf-8").splitlines()
                      if "betweenBoards" in line])
    assert any("Uplink" in line for line in texts[0])
    assert texts[0] == texts[1]


# --- BUG04: one description of a SYSTEM channel in the node ---

def _two(a, b):
    parsed = [(Path("a.cb"), "channel_def", {"channels": [_ch(direction="uplink", requires=["FA"], **a)]}),
              (Path("b.cb"), "channel_def", {"channels": [_ch(direction="downlink", requires=["FB"], **b)]})]
    return diffuse_system_channels(parsed, _node(A=["FA"], B=["FB"]))


@pytest.mark.parametrize("field,a,b", [
    ("value", {"value": "CbusNeutral"}, {"value": "CbusMinVal"}),
    ("zeroAt", {"zeroAt": "neutral"}, {"zeroAt": "start"}),
    ("zeroAt", {"zeroAt": "neutral"}, {}),
    ("theme", {"theme": "core"}, {"theme": "light"}),
    ("type", {}, {"type_": "digital"}),
])
def test_bug04_two_descriptions_of_a_system_channel_are_refused(field, a, b):
    with pytest.raises(DiffusionError) as e:
        _two(a, b)
    for word in ("TEST_X", field, "a.cb", "b.cb"):
        assert word in str(e.value)


@pytest.mark.parametrize("a,b", [({}, {}), ({"zeroAt": "start"}, {}), ({"infoName": "one"}, {"infoName": "two"})])
def test_bug04_the_same_description_is_accepted(a, b):
    assert set(_two(a, b)) == {"A", "B"}


# --- BUG05: an empty coupler ---

@pytest.mark.parametrize("content", [None, "channels: []\n", "chains: []\n"])
def test_bug05_a_coupler_without_channel_is_refused(tmp_path, content):
    folder = tmp_path / "core/config/couplers/cpl"
    folder.mkdir(parents=True)
    if content is not None:
        (folder / "a.cb").write_text(content, encoding="utf-8")
    with pytest.raises(LinkError, match="no channel"):
        load_coupler_channels(tmp_path, "cpl")


# --- BUG06: the id of a channel ---

@pytest.mark.parametrize("cid", ["THROTTLE-BUS", "1STEERING", "throttle", "Throttle", "A B", "É", "_X", "X\n",
                                 "CH_COUNT"])
def test_bug06_an_id_out_of_the_convention_is_refused(cid):
    with pytest.raises(ChannelValidationError, match="`id`"):
        _canon(_ch(cid))


@pytest.mark.parametrize("cid", ["X", "PS4_L2_PRESSED", "STEERING_BUS"])
def test_bug06_an_id_of_the_convention_is_accepted(cid):
    assert [c.id for c in _canon(_ch(cid))] == [cid]


# --- BUG07: no channel of one type ---

ONE_TYPE = {
    "digital_only": [_ch("D1", "digital", "BASE"), _ch("D2", "digital", "SYSTEM")],
    "analog_only": [_ch("A1", "analog", "BASE"), _ch("A2", "analog", "SYSTEM")],
    "base_digital_only": [_ch("D1", "digital", "BASE"), _ch("A2", "analog", "SYSTEM")],
    "empty": [],
}


@pytest.mark.parametrize("name", ONE_TYPE)
def test_bug07_both_enums_exist_in_every_view(tmp_path, name):
    generate(_canon(*ONE_TYPE[name]), _ctx(), tmp_path)
    for header, cap in (("combus_ids.h", "ComBus"), ("combus_system_ids.h", "ComBusSystem"),
                        ("combus_base_ids.h", "ComBusBase")):
        text = (tmp_path / header).read_text(encoding="utf-8")
        for kind in ("Analog", "Digital"):
            assert f"enum class {kind}{cap}ID : uint8_t {{" in text, (header, kind)


@pytest.mark.parametrize("name", ONE_TYPE)
def test_bug07_the_generated_code_compiles(tmp_path, name):
    found = find_cpp_compiler()
    if found is None:
        pytest.skip("no C++ compiler available")
    chs = _canon(*ONE_TYPE[name])
    generate(chs, _ctx(), tmp_path)
    analog, digital = (sum(1 for c in chs if c.type == t) for t in ("analog", "digital"))
    main = tmp_path / "main.cpp"
    main.write_text(
        '#include "combus.cpp"\n#include "combus_system_ids.h"\n#include "combus_base_ids.h"\n'
        f'static_assert(static_cast<int>(AnalogComBusID::CH_COUNT) == {analog}, "analog");\n'
        f'static_assert(static_cast<int>(DigitalComBusID::CH_COUNT) == {digital}, "digital");\n'
        'static_assert(sizeof(AnalogComBusArray) > 0 && sizeof(DigitalComBusArray) > 0, "a slot");\n',
        encoding="utf-8")
    cmd = [*found[0], "-std=gnu++17", "-DESP32", "-fsyntax-only", f"-I{tmp_path}", f"-I{SRC}", f"-I{REPO_ROOT / 'include'}"]
    cmd += [f"-I{p}" for p in (REPO_ROOT / ".pio" / "libdeps").glob("*/common_defs*/include")
            if (p / "pin_defs.h").exists()]
    res = subprocess.run([*cmd, str(main)], capture_output=True, text=True)
    assert res.returncode == 0, res.stderr[:1500]
