"""The `zeroAt` field of an analog channel.

Rules validated by the owner (2026-10-28):
  - `zeroAt: neutral | start` places the LOGICAL zero of an analog channel in
    its raw range: at `CbusNeutral` (neutral) or at 0 (start, the default,
    today's encoding).  It changes neither the storage type (raw uint16_t)
    nor the frame;
  - analog only: `zeroAt` on a digital channel, or another value, breaks the
    build;
  - the canonical form is the boolean `zero_at_neutral` (C++: `zeroAtNeutral`).

The field.  The MD5, the generated flag and the accessors
are the next points.
"""

from __future__ import annotations

import re
import subprocess
import sys
import tempfile
from pathlib import Path

import pytest

THIS_DIR = Path(__file__).resolve().parent
REPO_ROOT = THIS_DIR.parent.parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from scripts.combus_builder.tests._dirs import direction_fields
from scripts.combus_builder.canon import canonize  # noqa: E402
from scripts.combus_builder.canon.channels import ChannelValidationError  # noqa: E402
from scripts.combus_builder.flags import BuildContext  # noqa: E402
from scripts.combus_builder.generator import generate, select_views  # noqa: E402
from scripts.combus_builder.links import LinkError, compute_coupler_link, link_md5  # noqa: E402
from scripts.combus_builder.md5 import canonical_bytes, compute_view_hash  # noqa: E402
from scripts.combus_builder.parser import discover_and_parse  # noqa: E402
from scripts.combus_builder.tests._cpp_compiler import find_cpp_compiler  # noqa: E402


def _canon(tmp_path, zero_at=None, type_="analog", value=None):
    folder = tmp_path / "src" / "core"
    folder.mkdir(parents=True)
    if value is None:                                                 # at its logical zero (test_safe_value.py)
        value = "CbusNeutral" if zero_at == "neutral" else "0"
    extra = f"  zeroAt: {zero_at}\n" if zero_at is not None else ""
    (folder / "x.cb").write_text(
        f"channels:\n- id: X_BUS\n  infoName: x\n  type: {type_}\n  scope: SYSTEM\n"
        f"  theme: core\n  boardDirection: uplink\n  value: {value}\n{extra}", encoding="utf-8")
    _, _, parsed = discover_and_parse(project_root=tmp_path)
    return canonize(parsed).canonical_definitions[0]


def test_row1_neutral_marks_the_channel(tmp_path):
    assert _canon(tmp_path, "neutral").zero_at_neutral is True


@pytest.mark.parametrize("zero_at", [None, "start"])
def test_row4_absent_or_start_is_today_encoding(tmp_path, zero_at):
    assert _canon(tmp_path, zero_at).zero_at_neutral is False


def test_row2_zero_at_on_a_digital_breaks_the_build(tmp_path):
    with pytest.raises(ChannelValidationError, match="`zeroAt` is"):
        _canon(tmp_path, "neutral", type_="digital", value="low")


@pytest.mark.parametrize("zero_at", ["middle", "Neutral", "true", "0"])
def test_row3_unknown_value_breaks_the_build(tmp_path, zero_at):
    with pytest.raises(ChannelValidationError, match="`zeroAt` is"):
        _canon(tmp_path, zero_at)


# =============================================================================
# Point 2: the MD5 (view MD5 and link MD5)
# =============================================================================

def _raw(zero_at=None, scope="BASE", direction=None):
    raw = {"id": "X_BUS", "infoName": "x", "type": "analog", "scope": scope, "theme": "core",
           **direction_fields(scope, direction), "value": "CbusNeutral"}
    if zero_at is not None:
        raw["zeroAt"] = zero_at
    return raw


def _defs(*raws):
    parsed = [(Path(f"ch{i}.cb"), "channel_def", {"channels": [r]}) for i, r in enumerate(raws)]
    return canonize(parsed).canonical_definitions


def _view_bytes(zero_at, scope="BASE"):
    sel = select_views(_defs(_raw(zero_at, scope=scope, direction="uplink")))
    return canonical_bytes(sel.base if scope == "BASE" else sel.system)


@pytest.mark.parametrize("scope", ["BASE", "SYSTEM"])
def test_row5_neutral_and_start_give_two_view_md5(scope):
    assert compute_view_hash(_view_bytes_view("neutral", scope)) != compute_view_hash(_view_bytes_view("start", scope))


@pytest.mark.parametrize("scope", ["BASE", "SYSTEM"])
def test_row4_start_hashes_like_absent_md5_unchanged(scope):
    assert _view_bytes(None, scope) == _view_bytes("start", scope)   # existing MD5 do not move
    assert b"zeroAt" not in _view_bytes("start", scope)


def _view_bytes_view(zero_at, scope):
    sel = select_views(_defs(_raw(zero_at, scope=scope, direction="uplink")))
    return sel.base if scope == "BASE" else sel.system


def test_row5_link_md5_follows_zero_at():
    def md5(zero_at):
        coupler, t = _defs(_raw(zero_at, direction="downlink")), _defs(_raw(zero_at))
        return link_md5(compute_coupler_link("c", coupler, t, "socket"))
    assert md5("neutral") != md5("start")
    assert md5(None) == md5("start")                                  # zeroAt hashed only when neutral


def test_link_refuses_a_node_disagreeing_with_its_coupler_on_zero_at():
    coupler, t = _defs(_raw("neutral", direction="downlink")), _defs(_raw("start"))
    with pytest.raises(LinkError, match="zeroAt"):
        compute_coupler_link("c", coupler, t, "socket")


# =============================================================================
# Point 3: the generated flag `zeroAtNeutral` (AnalogComBus)
# =============================================================================

def _generated_source(zero_at):
    with tempfile.TemporaryDirectory() as tmp:
        generate(_defs(_raw(zero_at, scope="SYSTEM", direction="uplink")), _empty_ctx(), Path(tmp))
        return (Path(tmp) / "combus.cpp").read_text(encoding="utf-8")


def _empty_ctx():
    return BuildContext(buildroot=Path("."), defines=frozenset(), defines_with_value={},
                        cppdefines_source="override")


def test_row1_neutral_channel_is_generated_with_the_flag():
    assert ".zeroAtNeutral = true, .safe = CbusNeutral }, // X_BUS" in _generated_source("neutral")


@pytest.mark.parametrize("zero_at", [None, "start"])
def test_row4_other_channels_are_generated_unchanged(zero_at):
    assert "zeroAtNeutral" not in _generated_source(zero_at)        # generated files identical to before


def test_the_flag_is_in_the_runtime_struct_without_growing_it():
    h = (REPO_ROOT / "src" / "core" / "system" / "combus" / "combus_defs.h").read_text(encoding="utf-8")
    assert re.search(r"bool\s+zeroAtNeutral\s*=\s*false;", h)
    assert re.search(r"static_assert\(sizeof\(AnalogComBus\)\s*==\s*12u", h)   # ESP32: 12 bytes, as before


def test_generated_flag_compiles():
    found = find_cpp_compiler()
    if found is None:
        pytest.skip("no C++ compiler available")
    argv0, label = found
    with tempfile.TemporaryDirectory() as tmp_dir:
        tmp = Path(tmp_dir)
        generate(_defs(_raw("neutral", scope="SYSTEM", direction="uplink")), _empty_ctx(), tmp)
        src = tmp / "test_main.cpp"
        src.write_text('#include "combus.h"\n'
                       'int main() { bool z = comBus.analogBus[0].zeroAtNeutral; (void)z; return 0; }\n')
        cmd = list(argv0) + ["-std=gnu++17", "-I", str(tmp), "-I", str(REPO_ROOT / "include"),
                             "-I", str(REPO_ROOT / "src")]
        for p in (REPO_ROOT / ".pio" / "libdeps").glob("*/common_defs*/include"):
            if (p / "pin_defs.h").exists():
                cmd += ["-I", str(p)]
        r = subprocess.run(cmd + ["-fsyntax-only", str(src)], capture_output=True, text=True)
        assert r.returncode == 0, f"compilation failed with {label}: {r.stderr}"


def test_the_centred_real_channels_use_it():
    """Since the safe value is the logical zero (2026-12-22), a centred channel says so: the sticks of the PS4."""
    _, _, parsed = discover_and_parse(project_root=REPO_ROOT)
    neutral = {ch.id for ch in canonize(parsed).canonical_definitions if ch.zero_at_neutral}
    assert {"PS4_LX", "PS4_LY", "PS4_RX", "PS4_RY", "PS4_L2", "PS4_R2"} <= neutral
