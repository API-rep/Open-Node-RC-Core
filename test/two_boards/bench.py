#!/usr/bin/env python3
"""Two-board bench: drives two boards over their USB serial and checks real links.

Each board runs src/bench/bench_main.cpp (one env per role, see platformio.ini,
"TWO-BOARD BENCH").  The two boards are wired crossed on UART2 (GPIO 17 -> 16
both ways).  This script flashes them, then runs the scenarios step by step and
prints one PASS / FAIL line per check, then a summary.

Usage:
    python test/two_boards/bench.py --a COM4 --b COM5 [--no-flash] [A] [B] [C]

    A  convoy: tractor (board a) and trailer (board b), through the TEST coupler
    B  remote link: machine (board a) and remote (board b)
    C  node: main board (board a) and extension board (board b)
    N1 negative: two machines on the remote link must refuse each other
    N2 negative: two tractors hitched together must not couple
    MA MB MC monkey test on A, B or C: random events, safety invariants, recovery (--steps, --seed)
    KA KB KC corruption of real frames on A, B or C (--kpm, --kbits, --ksecs)
    FA FB FC forged frames on A, B or C: a third node on the link (board b forges)
    LA LB LC load of the link on A, B or C; line rate and frame rate set at build time
             (BENCH_BAUD, BENCH_HZ through PLATFORMIO_BUILD_FLAGS)
    XA XB XC mismatch: the two ends built with different settings (--fa, --fb: BENCH_BAUD,
             BENCH_HZ, BENCH_TIMEOUT), outside the MD5 of the contract (--xsecs)

The serial reset lines are used to hold a board in reset (it falls silent).
"""

from __future__ import annotations

import argparse
import os
import pathlib
import re
import subprocess
import sys
import time

import serial

ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILD = pathlib.Path(os.environ.get("LOCALAPPDATA", "")) / "Temp" / "PlatformIO" / "build" / "Open_Node_RC_Core"
PIO = [str(pathlib.Path.home() / ".platformio" / "penv" / "Scripts" / "python.exe"), "-m", "platformio"]

SCENARIOS = {
    "A": ("bench_tractor", "bench_trailer"),
    "B": ("bench_machine", "bench_remote"),
    "C": ("bench_node_mainboard", "bench_node_extboard"),
    "N1": ("bench_machine", "bench_machine"),
    "N2": ("bench_tractor", "bench_tractor"),
}

ST_NEVER, ST_ALIVE, ST_LOST = 0, 1, 2
PR_DETACHED, PR_PAIRING, PR_COUPLED, PR_CONFLICT, PR_FAILED = range(5)

RESULTS: list[tuple[str, bool, str]] = []

ANSI = re.compile(r"\x1b\[[0-9;]*[A-Za-z]")


# =============================================================================
# 1. BOARDS
# =============================================================================

_IDS: dict[str, str] = {}   # combus_ids.h of each env, read at its flash


def keep_ids(env: str) -> None:
    """Keep the generated ids of an env: a build with other flags wipes the whole build root."""
    _IDS[env] = (BUILD / env / "combus_generated" / "combus_ids.h").read_text(encoding="utf-8")


def channel_ids(env: str) -> tuple[dict, dict]:
    """Analog and digital channel indexes of an env, read from its generated combus_ids.h."""
    text = _IDS.get(env) or (BUILD / env / "combus_generated" / "combus_ids.h").read_text(encoding="utf-8")
    out = []
    for kind in ("Analog", "Digital"):
        m = re.search(rf"enum class {kind}ComBusID\s*:\s*uint8_t\s*\{{(.*?)\}};", text, re.S)
        body = m.group(1) if m else ""
        out.append({n: int(v) for n, v in re.findall(r"(\w+)\s*=\s*(\d+)", body)})
    return out[0], out[1]


def neutral() -> int:
    """CbusNeutral = CbusMaxVal >> 1, with CbusMaxVal = 0xFFFF (combus_res.h)."""
    return 0xFFFF >> 1


class Board:
    """One board of the bench: its console, its channels, its reset line."""

    def __init__(self, port: str, env: str, name: str):
        self.port, self.env, self.name = port, env, name
        self.analog, self.digital = channel_ids(env)
        self.ser = serial.Serial()
        self.ser.port, self.ser.baudrate, self.ser.timeout = port, 115200, 0.05
        self.ser.dtr = False
        self.ser.rts = False
        self.ser.open()
        self.log: list[str] = []
        self.raw = ""                 # everything the board printed, to find crashes
        self.boots = 0                # boots caused by the bench (reset line)
        self.last_up = 0              # uptime of the last status line, to see a restart
        self.up_resets = 0            # restarts seen by the uptime, not caused by the bench
        self.max_lp = 0               # longest loop of the board, in ms
        self.max_cb = 0               # longest ComBus time of a loop (RX + TX), in us
        self.cb_avgs: list[int] = []  # mean ComBus time between two status lines, in us
        self.retries = 0              # console replies lost or corrupted on the USB link, asked again

    # --- reset line ---
    def hold(self, on: bool) -> None:
        """Hold the board in reset (on) or release it (off): EN is driven by RTS."""
        self.ser.dtr = False
        self.ser.rts = on
        if not on:
            self.boots += 1
            self.last_up = 0
            self.wait_line("READY", 5.0)

    def reboot(self) -> None:
        self.hold(True)
        time.sleep(0.1)
        self.hold(False)

    # --- console ---
    def lines(self) -> list[str]:
        out = []
        raw = self.ser.read(4096)
        while raw:
            for l in raw.decode("utf-8", errors="replace").splitlines():
                if l.strip():
                    out.append(l.strip())
            raw = self.ser.read(4096)
        self.log.extend(out)
        return out

    def wait_line(self, prefix: str, timeout: float) -> str:
        end = time.time() + timeout
        buf = ""
        while time.time() < end:
            chunk = self.ser.read(4096).decode("utf-8", errors="replace")
            self.raw += chunk
            buf += chunk
                # The colour codes are removed from the whole buffer: one may be split
                # between two reads, and the logs carry them without a newline
            for l in ANSI.sub("", buf).splitlines():
                # A packet of 0xFF from the USB bridge may come just before the line
                l = l.lstrip("�")
                if l.startswith(prefix):
                    self.log.append(l)
                    return l
        raise TimeoutError(f"{self.name}: no '{prefix}' line in {timeout} s")

    def drain(self) -> None:
        """Read what is waiting, keep it in raw (never thrown away: a crash must be seen)."""
        data = self.ser.read(self.ser.in_waiting or 1)
        while data:
            self.raw += data.decode("utf-8", errors="replace")
            data = self.ser.read(self.ser.in_waiting) if self.ser.in_waiting else b""

    def crashes(self) -> int:
        """Boots not caused by the bench, plus panics."""
        resets = max(0, self.raw.count("rst:0x") - self.boots)
        return max(resets, self.up_resets) + self.raw.count("Guru Meditation")

    def probe(self) -> str:
        """After a missing answer: does the board answer again, did it restart?"""
        for k in range(6):
            try:
                s = self.status()
                return f"answers again after {k * 0.5:.1f} s, up={s['up']} ms"
            except TimeoutError:
                time.sleep(0.5)
        return "silent for 6 s (frozen, or its console is)"

    # The USB bridge (CP210x) sometimes delivers a packet of 64 bytes 0xFF in place of
    # the console output, on both boards: a reply lost that way is asked once more.
    # The commands are idempotent (a, d, t, r, g, s), except w, never sent twice.
    def cmd(self, line: str, timeout: float = 1.0) -> None:
        for attempt in range(2):
            self.drain()
            self.ser.write((line + "\n").encode())
            try:
                self.wait_line("OK " + line, timeout)
                return
            except TimeoutError:
                if attempt or line.startswith("w "):
                    raise
                self.retries += 1

    def status(self) -> dict:
        for attempt in range(3):
            self.drain()
            self.ser.write(b"s\n")
            try:
                line = self.wait_line("S ", 1.0)
                if "\ufffd" in line:
                    raise ValueError("corrupted status line")
                f = dict(kv.split("=", 1) for kv in line[2:].split())
                st = {k: int(f[k]) for k in ("st", "ct", "nx", "pr", "age", "den")}
                st["up"], st["lp"] = int(f.get("up", -1)), int(f.get("lp", -1))
                st["cbmax"] = int(f.get("cbmax", -1))
                st["ws"] = int(f.get("ws", -1))
                for k in ("cx", "tw", "kw", "kl", "ka", "kf", "kr", "lc", "fs", "rf", "bd", "hz", "to", "fl",
                          "txmax", "rxmax"):
                    st[k] = int(f.get(k, -1))
                st["A"] = [int(v) for v in f["A"].split(",")] if f["A"] else []
                st["D"] = [c == "1" for c in f["D"]]
                break
            except (TimeoutError, ValueError, KeyError):
                if attempt == 2:
                    raise
                self.retries += 1
        if 0 <= st["up"] < self.last_up:
            self.up_resets += 1
        self.last_up = max(st["up"], 0)
        self.max_lp = max(self.max_lp, st["lp"])
        if "cbmax" in f:
            self.max_cb = max(self.max_cb, int(f["cbmax"]))
            self.cb_avgs.append(int(f["cbavg"]))
        return st

    # --- channels ---
    def a(self, name: str, raw: int) -> None:
        self.cmd(f"a {self.analog[name]} {raw}")

    def d(self, name: str, on: bool) -> None:
        self.cmd(f"d {self.digital[name]} {1 if on else 0}")

    def ga(self, name: str) -> int:
        return self.status()["A"][self.analog[name]]

    def gd(self, name: str) -> bool:
        return self.status()["D"][self.digital[name]]


# =============================================================================
# 2. CHECKS
# =============================================================================

def check(label: str, ok: bool, detail: str = "") -> bool:
    RESULTS.append((label, ok, detail))
    print(f"{'PASS' if ok else 'FAIL'}  {label}" + (f"   [{detail}]" if detail else ""), flush=True)
    return ok


def until(fn, timeout: float, period: float = 0.05):
    """Poll fn() until it is true or the timeout expires; return (ok, elapsed s, last value)."""
    t0 = time.time()
    last = None
    while time.time() - t0 < timeout:
        last = fn()
        if last:
            return True, time.time() - t0, last
        time.sleep(period)
    return False, time.time() - t0, last


def check_until(label: str, fn, timeout: float, show=None) -> bool:
    ok, dt, _ = until(fn, timeout)
    detail = f"{dt:.2f} s" + (f", {show()}" if show else "")
    return check(label, ok, detail)


def stable(b: Board) -> bool:
    s = b.status()
    return s["ct"] == 1 and s["st"] == ST_ALIVE


# =============================================================================
# 3. SCENARIOS
# =============================================================================

def scenario_a(t: Board, r: Board) -> None:
    """Convoy: tractor t (socket) and trailer r (plug), through the TEST coupler."""
    n = neutral()
    print("\n=== A. Convoy: tractor (socket) <-> trailer (plug), TEST coupler ===")

    st, sr = t.status(), r.status()
    check("A0 unhitched: both DETACHED, no contract", st["pr"] == PR_DETACHED and sr["pr"] == PR_DETACHED
          and st["ct"] == 0 and sr["ct"] == 0, f"tractor pr={st['pr']} ct={st['ct']}, trailer pr={sr['pr']} ct={sr['ct']}")
    check("A0 unhitched: hitch contributor healthy on both",
          not t.gd("TEST_HITCH_LINK_FAIL") and not r.gd("TEST_HITCH_LINK_FAIL"))

    # Hitch: both triggers together
    t.d("TEST_HITCHED", True)
    r.d("TEST_HITCHED", True)
    check_until("A1 hitched: both COUPLED", lambda: t.status()["pr"] == PR_COUPLED and r.status()["pr"] == PR_COUPLED,
                4.0, lambda: f"tractor pr={t.status()['pr']}, trailer pr={r.status()['pr']}")
    check_until("A1 hitched: contract STABLE and link alive on both", lambda: stable(t) and stable(r), 3.0)
    check("A1 hitched: hitch contributor healthy on both",
          not t.gd("TEST_HITCH_LINK_FAIL") and not r.gd("TEST_HITCH_LINK_FAIL"))

    # Data both ways, through the tables
    t.a("TEST_BRAKE_BUS", 1234)
    t.d("TEST_LIGHTS", True)
    check_until("A2 brake tractor -> trailer", lambda: r.ga("TEST_BRAKE_BUS") == 1234, 1.0)
    check_until("A2 lights tractor -> trailer", lambda: r.gd("TEST_LIGHTS"), 1.0)
    r.a("TEST_TILT_ANGLE", 4321)
    r.a("TEST_AXLE_LOAD", 777)
    check_until("A2 tilt trailer -> tractor", lambda: t.ga("TEST_TILT_ANGLE") == 4321, 1.0)
    check_until("A2 axle load trailer -> tractor (channel injected on the tractor)",
                lambda: t.ga("TEST_AXLE_LOAD") == 777, 1.0)
    r.a("TEST_BRAKE_BUS", 9)
    time.sleep(0.3)
    check("A2 the trailer does not overwrite the brake of the tractor", t.ga("TEST_BRAKE_BUS") == 1234,
          f"tractor brake={t.ga('TEST_BRAKE_BUS')}")

    # Shared fault, both_or, without echo
    t.d("TEST_COUPLED_FAIL", False)
    r.d("TEST_COUPLED_FAIL", True)
    check_until("A3 fault raised by the trailer seen by the tractor", lambda: t.gd("TEST_COUPLED_FAIL"), 1.0)
    r.d("TEST_COUPLED_FAIL", False)
    check_until("A3 fault cleared by the trailer: falls back on both (no echo)",
                lambda: not t.gd("TEST_COUPLED_FAIL") and not r.gd("TEST_COUPLED_FAIL"), 1.5)
    t.d("TEST_COUPLED_FAIL", True)
    check_until("A3 fault raised by the tractor seen by the trailer", lambda: r.gd("TEST_COUPLED_FAIL"), 1.0)
    t.d("TEST_COUPLED_FAIL", False)
    check_until("A3 fault cleared by the tractor: falls back on both",
                lambda: not t.gd("TEST_COUPLED_FAIL") and not r.gd("TEST_COUPLED_FAIL"), 1.5)

    # Short drop of the trigger: no unhitching
    t.d("TEST_HITCHED", False)
    time.sleep(0.1)
    t.d("TEST_HITCHED", True)
    time.sleep(0.5)
    check("A4 short drop of the trigger (100 ms < releaseMs): still COUPLED", t.status()["pr"] == PR_COUPLED,
          f"tractor pr={t.status()['pr']}")

    # Loss: the trailer falls silent (held in reset)
    r.hold(True)
    check_until("A5 trailer silent: link LOST on the tractor", lambda: t.status()["st"] == ST_LOST, 1.5)
    check_until("A5 trailer silent: tilt back to neutral on the tractor", lambda: t.ga("TEST_TILT_ANGLE") == n, 1.0,
                lambda: f"tilt={t.ga('TEST_TILT_ANGLE')}")
    check_until("A5 trailer silent: hitch contributor at fault on the tractor",
                lambda: t.gd("TEST_HITCH_LINK_FAIL"), 1.5)
    check("A5 trailer silent: own brake of the tractor untouched", t.ga("TEST_BRAKE_BUS") == 1234)

    # The trailer comes back: both re-hitch
    r.hold(False)
    t.d("TEST_HITCHED", False)
    check_until("A6 unhitched: tractor DETACHED", lambda: t.status()["pr"] == PR_DETACHED, 1.5)
    check("A6 unhitched: hitch contributor healthy on the tractor", not t.gd("TEST_HITCH_LINK_FAIL"))
    t.d("TEST_HITCHED", True)
    r.d("TEST_HITCHED", True)
    check_until("A6 re-hitched: both COUPLED and STABLE again",
                lambda: t.status()["pr"] == PR_COUPLED and r.status()["pr"] == PR_COUPLED and stable(t) and stable(r), 5.0)
    check_until("A6 re-hitched: the trailer receives the brake again", lambda: r.ga("TEST_BRAKE_BUS") == 1234, 1.0)

    # Unhitch: the link goes off, received values back to safe
    t.d("TEST_HITCHED", False)
    r.d("TEST_HITCHED", False)
    check_until("A7 unhitched: both DETACHED", lambda: t.status()["pr"] == PR_DETACHED and r.status()["pr"] == PR_DETACHED, 1.5)
    check_until("A7 unhitched: brake back to neutral on the trailer", lambda: r.ga("TEST_BRAKE_BUS") == n, 1.0,
                lambda: f"brake={r.ga('TEST_BRAKE_BUS')}")
    check("A7 unhitched: hitch contributor healthy on both",
          not t.gd("TEST_HITCH_LINK_FAIL") and not r.gd("TEST_HITCH_LINK_FAIL"))


def scenario_b(m: Board, rc: Board) -> None:
    """Remote link: machine m (socket) and remote rc (plug)."""
    n = neutral()
    print("\n=== B. Remote link: machine (socket) <-> remote (plug) ===")

    check_until("B1 contract STABLE and link alive on both", lambda: stable(m) and stable(rc), 4.0,
                lambda: f"machine ct={m.status()['ct']} st={m.status()['st']}, remote ct={rc.status()['ct']} st={rc.status()['st']}")
    check_until("B1 machine: NODE_LINK_FAIL healthy", lambda: not m.gd("NODE_LINK_FAIL"), 1.0)

    rc.a("STEERING_STICK", 1111)
    rc.a("THROTTLE_STICK", 2222)
    rc.d("KEY_BTN", True)
    check_until("B2 steering remote -> machine", lambda: m.ga("STEERING_STICK") == 1111, 1.0)
    check_until("B2 throttle remote -> machine", lambda: m.ga("THROTTLE_STICK") == 2222, 1.0)
    check_until("B2 key button remote -> machine", lambda: m.gd("KEY_BTN"), 1.0)
    den = m.status()["den"]
    check("B2 machine: no write refused (the remote link is a source, it writes no bus)", den == 0, f"den={den}")

    # The remote falls silent (held in reset)
    rc.hold(True)
    check_until("B3 remote silent: NODE_LINK_FAIL raised on the machine", lambda: m.gd("NODE_LINK_FAIL"), 1.0)
    check_until("B3 remote silent: steering back to neutral", lambda: m.ga("STEERING_STICK") == n, 1.0,
                lambda: f"steering={m.ga('STEERING_STICK')}")
    check("B3 remote silent: key button back to its safe value", not m.gd("KEY_BTN"))
    rc.hold(False)
    check_until("B3 remote back: STABLE again, NODE_LINK_FAIL healthy",
                lambda: stable(m) and not m.gd("NODE_LINK_FAIL"), 4.0)

    # The remote stops sending
    rc.a("STEERING_STICK", 1111)
    rc.cmd("t 0")
    check_until("B4 remote stops sending: NODE_LINK_FAIL raised", lambda: m.gd("NODE_LINK_FAIL"), 1.0)
    rc.cmd("t 1")
    check_until("B4 remote sends again: STABLE, NODE_LINK_FAIL healthy, steering received",
                lambda: stable(m) and not m.gd("NODE_LINK_FAIL") and m.ga("STEERING_STICK") == 1111, 4.0)

    # The remote no longer receives: no ACK, it drops its contract within 1 s and stops sending data
    rc.cmd("r 0")
    check_until("B5 remote deaf: its contract falls back to UNKNOWN within about 1 s",
                lambda: rc.status()["ct"] == 0, 2.0)
    check_until("B5 remote deaf: the machine loses the link", lambda: m.gd("NODE_LINK_FAIL"), 1.5)
    rc.cmd("r 1")
    check_until("B5 remote hears again: STABLE on both", lambda: stable(m) and stable(rc), 4.0)


def scenario_c(mb: Board, xb: Board) -> None:
    """Node: main board mb and extension board xb, link inside the node (SYSTEM)."""
    print("\n=== C. Node: main board <-> extension board (SYSTEM) ===")

    check_until("C1 contract STABLE and link alive on both", lambda: stable(mb) and stable(xb), 5.0)

    # Diffusion of SYSTEM channels
    mb.a("ENGINE_RPM_BUS", 3333)
    check_until("C2 ENGINE_RPM_BUS main -> extension (produced by the main board only)",
                lambda: xb.ga("ENGINE_RPM_BUS") == 3333, 1.0)
    xb.d("KEY_ACTIVE", True)
    check_until("C2 KEY_ACTIVE extension -> main (produced by the extension only)", lambda: mb.gd("KEY_ACTIVE"), 1.0)
    mb.a("RUNLEVEL", 2)
    check_until("C2 RUNLEVEL main -> extension (owned by the main board)", lambda: xb.ga("RUNLEVEL") == 2, 1.0)

    # Direction filter: what the main board produces is not overwritten
    xb.a("ENGINE_RPM_BUS", 5)
    time.sleep(0.3)
    check("C3 the extension does not overwrite ENGINE_RPM_BUS of the main board", mb.ga("ENGINE_RPM_BUS") == 3333,
          f"main ENGINE_RPM_BUS={mb.ga('ENGINE_RPM_BUS')}")

    # Shared fault
    mb.d("FAILSAFE_HARD", False)
    xb.d("FAILSAFE_HARD", True)
    check_until("C4 FAILSAFE_HARD raised by the extension seen by the main board", lambda: mb.gd("FAILSAFE_HARD"), 1.0)
    xb.d("FAILSAFE_HARD", False)
    check_until("C4 FAILSAFE_HARD cleared: falls back on both",
                lambda: not mb.gd("FAILSAFE_HARD") and not xb.gd("FAILSAFE_HARD"), 1.5)

    # Loss of a board of the node
    check("C5 BOARD_LINK_FAIL healthy while linked", not mb.gd("BOARD_LINK_FAIL"))
    xb.hold(True)
    check_until("C5 extension silent: BOARD_LINK_FAIL raised on the main board", lambda: mb.gd("BOARD_LINK_FAIL"), 1.0)

    # Startup grace: the main board restarts while the extension is still off
    mb.reboot()
    t0 = time.time()
    time.sleep(1.0)
    check("C6 main board restarted, extension off: no BOARD_LINK_FAIL during the startup grace (3 s)",
          not mb.gd("BOARD_LINK_FAIL"), f"{time.time() - t0:.1f} s after boot")
    check_until("C6 grace over, extension never seen: BOARD_LINK_FAIL raised", lambda: mb.gd("BOARD_LINK_FAIL"), 4.0,
                lambda: f"{time.time() - t0:.1f} s after boot")
    xb.hold(False)
    check_until("C6 extension back: STABLE on both, BOARD_LINK_FAIL healthy",
                lambda: stable(mb) and stable(xb) and not mb.gd("BOARD_LINK_FAIL"), 6.0)


def scenario_n_sockets(a: Board, b: Board) -> None:
    """Negative: two machines (two sockets of the remote link) must refuse each other."""
    print("\n=== N1. Negative: two machines on the remote link (socket <-> socket) ===")
    ok, dt, _ = until(lambda: a.status()["ct"] == 1 or b.status()["ct"] == 1, 3.0)
    check("N1 two sockets: no contract after 3 s", not ok, f"{dt:.2f} s")
    check("N1 two sockets: NODE_LINK_FAIL raised on both", a.gd("NODE_LINK_FAIL") and b.gd("NODE_LINK_FAIL"))


def scenario_n_tractors(a: Board, b: Board) -> None:
    """Negative: two tractors (two sockets of the TEST coupler) hitched together must not couple."""
    print("\n=== N2. Negative: two tractors hitched together (socket <-> socket) ===")
    a.d("TEST_HITCHED", True)
    b.d("TEST_HITCHED", True)
    # Each socket hears the requests of the other: CONFLICT at once, never retried
    check_until("N2 two sockets hitched: CONFLICT on both", lambda: a.status()["pr"] == PR_CONFLICT
                and b.status()["pr"] == PR_CONFLICT, 1.5,
                lambda: f"a pr={a.status()['pr']}, b pr={b.status()['pr']}")
    samples = []
    t0 = time.time()
    while time.time() - t0 < 3.0:
        sa, sb = a.status(), b.status()
        samples.append((sa["pr"], sb["pr"], sa["ct"], sb["ct"],
                        sa["D"][a.digital["TEST_HITCH_LINK_FAIL"]], sb["D"][b.digital["TEST_HITCH_LINK_FAIL"]]))
        time.sleep(0.1)
    check("N2 for 3 s: still CONFLICT, no contract, on both",
          all(s[0] == PR_CONFLICT and s[1] == PR_CONFLICT and s[2] == 0 and s[3] == 0 for s in samples),
          f"{len(samples)} samples")
    check("N2 for 3 s: hitch contributor at fault on both, without a gap",
          all(s[4] and s[5] for s in samples), f"{sum(1 for s in samples if not (s[4] and s[5]))} gaps")


# =============================================================================
# 4. MONKEY TEST
# =============================================================================

# Per scenario: what each board receives through the link (must be safe while the
# link is not alive), what it may write, and its link contributor.
MONKEY = {
    "A": {
        "rx": [{"TEST_TILT_ANGLE": "N", "TEST_AXLE_LOAD": "N"}, {"TEST_BRAKE_BUS": "N", "TEST_LIGHTS": False}],
        "wa": [["TEST_BRAKE_BUS"], ["TEST_TILT_ANGLE", "TEST_AXLE_LOAD"]],
        "wd": [["TEST_LIGHTS", "TEST_COUPLED_FAIL"], ["TEST_COUPLED_FAIL"]],
        "fail": [None, None], "hitch": True,
    },
    "B": {
        "rx": [{"STEERING_STICK": "N", "THROTTLE_STICK": "N", "KEY_BTN": False}, {}],
        "wa": [[], ["STEERING_STICK", "THROTTLE_STICK"]],
        "wd": [[], ["KEY_BTN"]],
        "fail": ["NODE_LINK_FAIL", None], "hitch": False,
    },
    "C": {
        "rx": [{}, {}],
        "wa": [["ENGINE_RPM_BUS"], []],
        "wd": [["FAILSAFE_HARD"], ["KEY_ACTIVE", "FAILSAFE_HARD"]],
        "fail": ["BOARD_LINK_FAIL", "BOARD_LINK_FAIL"], "hitch": False,
    },
}


def corruption(sc: str, a: Board, b: Board, permille: int, bits: int, secs: float) -> None:
    """Real frames corrupted on the wire: how many wrong frames get through the checks?

    Both ends send fixed values, then corrupt `permille` of their writes (1 to `bits`
    bits flipped at random), while each end watches its bus with the link alive: any
    value that differs from the reference got through the SOF, length and CRC checks.
    A difference seen after a recovery, before its first frame, counts apart (kr).
    """
    cfg = MONKEY[sc]
    boards = [a, b]
    print(f"\n=== K{sc}. Corruption: {permille} per thousand of the writes, 1 to {bits} bits, {secs:.0f} s ===",
          flush=True)
    if cfg["hitch"]:
        for x in boards:
            x.d("TEST_HITCHED", True)
    if not check_until(f"K{sc} link STABLE and alive on both", lambda: stable(a) and stable(b), 6.0):
        return
    # Fixed values, far from the neutral and from each other
    for i, bd in enumerate(boards):
        for k, name in enumerate(cfg["wa"][i]):
            bd.a(name, 1111 + 7777 * (k + 1) + 3 * i)
        for k, name in enumerate(cfg["wd"][i]):
            if name != "FAILSAFE_HARD":       # a fault would change the run of the node
                bd.d(name, k % 2 == 0)
    time.sleep(0.5)
    for bd in boards:
        bd.cmd("k 1")
        bd.cmd(f"c {permille} {bits}")
    alive = [0, 0]
    samples = 0
    t_end = time.time() + secs
    while time.time() < t_end:
        time.sleep(2.0)
        samples += 1
        for i, bd in enumerate(boards):
            alive[i] += bd.status()["st"] == ST_ALIVE
    for bd in boards:
        bd.cmd("c 0 1")
    end = [a.status(), b.status()]

    def chan(bd: Board, kf: int) -> str:
        """Name of the channel kf of the status line: analog n, digital 100 + n."""
        if kf < 0:
            return "-"
        names = {v: k for k, v in (bd.digital if kf >= 100 else bd.analog).items()}
        return names.get(kf - 100 if kf >= 100 else kf, str(kf))
    for i, bd in enumerate(boards):
        peer = end[1 - i]
        mine = end[i]
        print(f"{bd.name}: peer corrupted {peer['cx']} of {peer['tw']} writes; "
              f"wrong values on the bus {mine['kw']} (loops {mine['kl']}, first {chan(bd, mine['kf'])}), "
              f"loops alive {mine['ka']}, alive in {alive[i]}/{samples} samples, "
              f"safe values left after a recovery {mine['kr']}")
    print(f"console replies asked again (USB): a {a.retries}, b {b.retries}")
    for i, bd in enumerate(boards):
        peer, mine = end[1 - i], end[i]
        check(f"K{sc} {bd.name}: no wrong value written on the bus", mine["kw"] == 0,
              f"{mine['kw']} wrong for {peer['cx']} corrupted writes, first {chan(bd, mine['kf'])}")
        # Above about 10 %, the handshakes get lost too: the contract may drop (measured, not judged)
        if permille <= 100:
            check(f"K{sc} {bd.name}: link alive under the corruption", alive[i] >= samples - 1,
                  f"alive in {alive[i]}/{samples} samples")


def forged(sc: str, a: Board, b: Board) -> None:
    """Forged frames, valid on the wire, from a third node: board b forges, board a receives.

    Strict checks: a foreign handshake (F1, F2) drops the link to its safe values and the
    link comes back once the intruder is silent; a foreign coupling frame (F7, F8) never
    breaks a COUPLED link, and a second plug while pairing is a CONFLICT.  Measured only,
    for the design: the link under a periodic intruder, a foreign NEXT handshake (F3),
    data from another sender (F4), a replay (F6).
    """
    cfg = MONKEY[sc]
    boards = [a, b]
    print(f"\n=== F{sc}. Forged frames: board b ({b.name}) forges, board a ({a.name}) receives ===", flush=True)
    if cfg["hitch"]:
        for x in boards:
            x.d("TEST_HITCHED", True)
    if not check_until(f"F{sc} link STABLE and alive on both", lambda: stable(a) and stable(b), 6.0):
        return
    # Fixed values, far from the neutral and from each other
    for i, bd in enumerate(boards):
        for k, name in enumerate(cfg["wa"][i]):
            bd.a(name, 1111 + 7777 * (k + 1) + 3 * i)
        for k, name in enumerate(cfg["wd"][i]):
            if name != "FAILSAFE_HARD":       # a fault would change the run of the node
                bd.d(name, k % 2 == 0)
    time.sleep(0.5)

    def back(label: str) -> None:
        check_until(f"F{sc} {label}: the link is back on both", lambda: stable(a) and stable(b), 2.0)

    # F1, F2: one foreign handshake, legacy request
    for kind, what in ((1, "foreign MD5"), (2, "other MAJOR")):
        a.cmd("k 1")
        lc_a, lc_b = a.status()["lc"], b.status()["lc"]
        b.cmd(f"f {kind} 0")
        ok, dt, _ = until(lambda: a.status()["lc"] > lc_a and stable(a) and stable(b), 2.0)
        sa, sb = a.status(), b.status()
        check(f"F{sc} F{kind} one handshake with a {what}: the receiver loses the link", sa["lc"] > lc_a,
              f"lc {lc_a} -> {sa['lc']}, peer lc {lc_b} -> {sb['lc']}")
        check(f"F{sc} F{kind} then the link is back within 1 s", ok and dt < 1.0, f"{dt:.2f} s")
        check(f"F{sc} F{kind} no wrong value on the bus", sa["kw"] == 0, f"kw {sa['kw']}, kr {sa['kr']}")

    # F1 again, an intruder that speaks at the rate of a node: measured
    a.cmd("k 1")
    lc_a = a.status()["lc"]
    b.cmd("f 1 250")
    alive, n = 0, 0
    t_end = time.time() + 3.0
    while time.time() < t_end:
        alive += a.status()["st"] == ST_ALIVE
        n += 1
        time.sleep(0.1)
    b.cmd("f 0 0")
    sa = a.status()
    print(f"MEAS  F{sc} F1 foreign handshake every 250 ms for 3 s: receiver alive in {alive}/{n} samples, "
          f"losses {sa['lc'] - lc_a}, kw {sa['kw']}", flush=True)
    check(f"F{sc} F1 periodic: no wrong value on the bus", sa["kw"] == 0, f"kw {sa['kw']}")
    back("F1 periodic stopped")

    # F3: a foreign NEXT handshake, every 250 ms: measured
    a.cmd("k 1")
    lc_a = a.status()["lc"]
    b.cmd("f 3 250")
    time.sleep(3.0)
    b.cmd("f 0 0")
    sa = a.status()
    print(f"MEAS  F{sc} F3 foreign NEXT handshake every 250 ms for 3 s: losses {sa['lc'] - lc_a}, "
          f"wrong values {sa['kw']} (first {sa['kf']}), next mode {sa['nx']}", flush=True)
    back("F3 stopped")

    # F4: data from another sender, same layout, other values: measured
    a.cmd("k 1")
    b.cmd("f 4 100")
    time.sleep(3.0)
    b.cmd("f 0 0")
    sa = a.status()
    print(f"MEAS  F{sc} F4 data from another sender every 100 ms for 3 s ({b.status()['fs']} forged in all): "
          f"wrong values on the bus {sa['kw']} (loops {sa['kl']}, first {sa['kf']})", flush=True)
    time.sleep(0.5)

    # F6: a replay, a real frame sent again 1 s later, after the values changed: measured
    if cfg["wa"][1]:
        b.cmd("f 5 0")
        name = cfg["wa"][1][0]
        b.a(name, 1111 + 7777 + 3 + 500)
        time.sleep(1.0)
        a.cmd("k 1")
        b.cmd("f 6 0")
        time.sleep(0.5)
        sa = a.status()
        print(f"MEAS  F{sc} F6 replay of a frame 1 s old: wrong values on the bus {sa['kw']} "
              f"(loops {sa['kl']}, first {sa['kf']})", flush=True)

    # F7, F8: foreign coupling frames (coupled link only)
    if cfg["hitch"]:
        b.cmd("f 7 100")
        time.sleep(2.0)
        b.cmd("f 0 0")
        sa = a.status()
        check(f"F{sc} F7 foreign coupling ANSWER while COUPLED: still COUPLED and alive",
              sa["pr"] == PR_COUPLED and sa["st"] == ST_ALIVE, f"pr {sa['pr']}, st {sa['st']}")
        a.cmd("f 8 100")
        time.sleep(2.0)
        a.cmd("f 0 0")
        sb = b.status()
        check(f"F{sc} F8 foreign coupling REQUEST while COUPLED (at the plug): still COUPLED and alive",
              sb["pr"] == PR_COUPLED and sb["st"] == ST_ALIVE, f"pr {sb['pr']}, st {sb['st']}")
        # A second plug answers while the socket pairs: CONFLICT
        for x in boards:
            x.d("TEST_HITCHED", False)
        until(lambda: a.status()["pr"] == PR_DETACHED and b.status()["pr"] == PR_DETACHED, 3.0)
        b.cmd("f 7 50")
        for x in boards:
            x.d("TEST_HITCHED", True)
        check_until(f"F{sc} F7 a second plug answers while pairing: the socket is in CONFLICT",
                    lambda: a.status()["pr"] == PR_CONFLICT, 4.0)
        b.cmd("f 0 0")
        for x in boards:
            x.d("TEST_HITCHED", False)
        until(lambda: a.status()["pr"] == PR_DETACHED, 3.0)
        for x in boards:
            x.d("TEST_HITCHED", True)
        check_until(f"F{sc} F7 intruder gone, hitched again: COUPLED and alive on both",
                    lambda: a.status()["pr"] == PR_COUPLED and stable(a) and stable(b), 6.0)


def load(sc: str, a: Board, b: Board, secs: float = 20.0) -> None:
    """Load of the link: frames received per second, longest loop and TX time, losses."""
    if MONKEY[sc]["hitch"]:                   # a coupled link only starts once hitched
        for x in (a, b):
            x.d("TEST_HITCHED", True)
    ok, dt, _ = until(lambda: stable(a) and stable(b), 8.0)
    s0 = [a.status(), b.status()]
    bd, hz, fl = s0[0]["bd"], s0[0]["hz"], max(s0[0]["fl"], s0[1]["fl"])
    print(f"\n=== L{sc}. Load: {bd} baud, {hz} Hz, frame {fl} bytes "
          f"(planned {100.0 * fl * hz * 10 / bd:.0f} % of the line, handshakes aside) ===", flush=True)
    print(f"MEAS  L{sc} link STABLE on both: {ok} ({dt:.1f} s)", flush=True)
    t0 = time.time()
    lp, tx, age, alive, n = [0, 0], [0, 0], [0, 0], [0, 0], 0
    while time.time() - t0 < secs:
        time.sleep(1.0)
        n += 1
        for i, bd_ in enumerate((a, b)):
            s = bd_.status()
            lp[i] = max(lp[i], s["lp"])
            tx[i] = max(tx[i], s["txmax"])
            age[i] = max(age[i], s["age"])
            alive[i] += s["st"] == ST_ALIVE
    s1 = [a.status(), b.status()]
    el = time.time() - t0
    for i, bd_ in enumerate((a, b)):
        fps = (s1[i]["rf"] - s0[i]["rf"]) / el
        print(f"MEAS  L{sc} {bd_.name}: frames received {fps:.1f}/s of {hz}, alive {alive[i]}/{n} samples, "
              f"losses {s1[i]['lc'] - s0[i]['lc']}, longest loop {lp[i]} ms, longest TX {tx[i]} us, "
              f"oldest frame {age[i]} ms", flush=True)


def mismatch(sc: str, a: Board, b: Board, secs: float) -> None:
    """Two ends built with different settings (line rate, frame rate, loss timeout).

    These settings are outside the MD5: the contract cannot refuse them.  Strict: no
    wrong value ever reaches the bus (the watch of `k`), and with no frame understood
    no frame is accepted.  A board whose own timeout is not longer than its own period
    refuses its link at boot (combus_link_check()), and only then.  Measured: STABLE or
    not, alive samples, losses, frames per s.
    """
    cfg = MONKEY[sc]
    boards = [a, b]
    s0 = [a.status(), b.status()]
    desc = "  /  ".join(f"{x.name} {s['bd']} baud {s['hz']} Hz timeout {s['to']} ms" for x, s in zip(boards, s0))
    print(f"\n=== X{sc}. Mismatch: {desc} ===", flush=True)
    for i, bd in enumerate(boards):           # restart to read the READY line: started or refused at boot
        bd.reboot()
        ready = [l for l in bd.log if l.startswith("READY")][-1]
        refused = "NOT STARTED" in ready
        expected = s0[i]["to"] <= 1000 // s0[i]["hz"]
        print(f"MEAS  X{sc} {bd.name}: {ready}", flush=True)
        check(f"X{sc} {bd.name}: link refused at boot exactly when its timeout is not longer than its period",
              refused == expected,
              f"refused {refused}, timeout {s0[i]['to']} ms, period {1000 // s0[i]['hz']} ms")
    if cfg["hitch"]:
        for x in boards:
            x.d("TEST_HITCHED", True)
    ok, dt, _ = until(lambda: stable(a) and stable(b), 8.0)
    print(f"MEAS  X{sc} link STABLE on both: {ok} ({dt:.1f} s)", flush=True)
    for i, bd in enumerate(boards):
        for k, name in enumerate(cfg["wa"][i]):
            bd.a(name, 1111 + 7777 * (k + 1) + 3 * i)
        for k, name in enumerate(cfg["wd"][i]):
            if name != "FAILSAFE_HARD":       # a fault would change the run of the node
                bd.d(name, k % 2 == 0)
    time.sleep(0.5)
    watched = [False, False]                  # `k 1` needs a frame in place: refused without
    for i, bd in enumerate(boards):
        try:
            bd.cmd("k 1")
            watched[i] = True
        except TimeoutError:
            pass
    s1 = [a.status(), b.status()]
    t0 = time.time()
    alive, n = [0, 0], 0
    while time.time() - t0 < secs:
        time.sleep(1.0)
        n += 1
        for i, bd in enumerate(boards):
            alive[i] += bd.status()["st"] == ST_ALIVE
    s2 = [a.status(), b.status()]
    el = time.time() - t0
    for i, bd in enumerate(boards):
        fps = (s2[i]["rf"] - s1[i]["rf"]) / el
        print(f"MEAS  X{sc} {bd.name}: frames received {fps:.1f}/s (peer sends {s0[1 - i]['hz']}), "
              f"alive {alive[i]}/{n} samples, losses {s2[i]['lc'] - s1[i]['lc']}, "
              f"wrong values {s2[i]['kw'] if watched[i] else 'not watched (no frame at k 1)'} "
              f"(loops alive with a frame {s2[i]['ka']}), frames since boot {s2[i]['rf']}", flush=True)
    for i, bd in enumerate(boards):
        if watched[i]:
            check(f"X{sc} {bd.name}: no wrong value written on the bus", s2[i]["kw"] == 0,
                  f"{s2[i]['kw']} wrong, first channel {s2[i]['kf']}")
        if not ok:
            check(f"X{sc} {bd.name}: no contract, no frame accepted", s2[i]["rf"] == 0 and alive[i] == 0,
                  f"{s2[i]['rf']} frames since boot, alive {alive[i]}/{n}")


def monkey(sc: str, a: Board, b: Board, steps: int, seed: int) -> None:
    """Random events on the link, safety invariants after each one, then a recovery."""
    import random
    rnd = random.Random(seed)
    cfg = MONKEY[sc]
    boards = [a, b]
    n = neutral()
    held = [False, False]
    violations: list[str] = []
    counts: dict[str, int] = {}
    print(f"\n=== M{sc}. Monkey test, {steps} events, seed {seed} ===", flush=True)

    def invariants(step: int, ev: str) -> None:
        for i, bd in enumerate(boards):
            if held[i]:
                continue
            s = bd.status()
            # Peak ComBus time, by the event that came before it
            if s["cbmax"] > cb_peak.get(ev, (0, ""))[0]:
                cb_peak[ev] = (s["cbmax"], bd.name)
            # Safe values while the link is not alive
            if s["st"] != ST_ALIVE:
                for name, safe in cfg["rx"][i].items():
                    if safe == "N":
                        v = s["A"][bd.analog[name]]
                        if v != n:
                            violations.append(f"step {step} {ev}: {bd.name} {name}={v} while link st={s['st']}")
                    elif s["D"][bd.digital[name]] != safe:
                        violations.append(f"step {step} {ev}: {bd.name} {name} not safe while link st={s['st']}")
            # The contributor of the link: raised whenever the link counts as lost
            f = cfg["fail"][i]
            if f and s["st"] == ST_LOST and not s["D"][bd.digital[f]]:
                violations.append(f"step {step} {ev}: {bd.name} {f} healthy while the link is LOST")
            if sc == "B" and i == 0 and s["st"] != ST_ALIVE and not s["D"][bd.digital["NODE_LINK_FAIL"]]:
                violations.append(f"step {step} {ev}: machine NODE_LINK_FAIL healthy while the link is not alive")

    events = ["hold", "release", "flap_tx", "flap_rx", "tx", "rx", "noise", "write", "write", "write",
              "bad_cmd", "burst", "idle", "stall", "stall"] \
        + (["hitch_bounce", "hitch_drop"] if cfg["hitch"] else [])
    cb_peak: dict[str, tuple[int, str]] = {}
    stalls_lost = [0]

    def live() -> list:
        """The boards not held in reset: a held board cannot take a command."""
        return [x for k, x in enumerate(boards) if not held[k]]

    trace: list[str] = []
    t_start = time.time()
    try:
        for step in range(1, steps + 1):
            ev = rnd.choice(events)
            i = rnd.randrange(2)
            bd = boards[i]
            if held[i] and ev not in ("release", "idle"):
                ev = "release"
            counts[ev] = counts.get(ev, 0) + 1
            trace.append(f"{time.time() - t_start:7.2f} s  step {step:3d}  {ev:12s} {bd.name}")
            if ev == "hold":
                bd.ser.rts = True
                held[i] = True
            elif ev == "release":
                if held[i]:
                    bd.hold(False)
                    held[i] = False
                    if cfg["hitch"]:       # a restarted board is unhitched: hitch it again with its partner
                        for x in live():
                            x.d("TEST_HITCHED", False)
                        time.sleep(0.4)
                        for x in live():
                            x.d("TEST_HITCHED", True)
            elif ev in ("flap_tx", "flap_rx"):
                c = "t" if ev == "flap_tx" else "r"
                for _ in range(rnd.randint(2, 6)):
                    bd.cmd(f"{c} 0")
                    time.sleep(rnd.uniform(0.0, 0.15))
                    bd.cmd(f"{c} 1")
                    time.sleep(rnd.uniform(0.0, 0.15))
            elif ev in ("tx", "rx"):
                c = "t" if ev == "tx" else "r"
                bd.cmd(f"{c} 0")
                time.sleep(rnd.uniform(0.1, 2.0))
                bd.cmd(f"{c} 1")
            elif ev == "noise":
                for _ in range(rnd.randint(1, 4)):
                    bd.cmd(f"g {rnd.randint(1, 255)}")
            elif ev == "write":
                if cfg["wa"][i] and rnd.random() < 0.6:
                    bd.a(rnd.choice(cfg["wa"][i]), rnd.choice([0, 1, n, 65535, rnd.randint(0, 65535)]))
                elif cfg["wd"][i]:
                    bd.d(rnd.choice(cfg["wd"][i]), rnd.random() < 0.5)
            elif ev == "bad_cmd":
                junk = bytes(rnd.randrange(32, 127) for _ in range(60))
                if junk.lstrip()[:1] in (b"x", b"t", b"r"):      # a real bench command, not junk
                    junk = b"#" + junk
                bd.ser.write(rnd.choice([b"zz 1\n", b"a 250 1\n", b"d 999 1\n", b"g 0\n", b"\n\n\n", b"a\n",
                                         junk + b"\n"]))
                time.sleep(0.05)
            elif ev == "burst":
                for _ in range(rnd.randint(5, 20)):
                    if cfg["wa"][i]:
                        bd.a(rnd.choice(cfg["wa"][i]), rnd.randint(0, 65535))
            elif ev == "hitch_bounce":
                bd.d("TEST_HITCHED", False)
                time.sleep(rnd.uniform(0.02, 0.25))      # shorter than releaseMs: must not unhitch
                bd.d("TEST_HITCHED", True)
            elif ev == "hitch_drop":
                for x in live():
                    x.d("TEST_HITCHED", False)
                time.sleep(rnd.uniform(0.4, 1.5))
                for x in live():
                    x.d("TEST_HITCHED", True)
            elif ev == "idle":
                time.sleep(rnd.uniform(0.1, 1.5))
            elif ev == "stall":
                # A module blocks the board: short, the peer must not lose the link;
                # long, it must, and take back its safe values (the invariants)
                dur = rnd.choice([20, 80, 150, 400, 800, 2000])
                peer = boards[1 - i]
                sb = bd.status()
                watch = not held[1 - i] and peer.status()["st"] == ST_ALIVE and sb["st"] == ST_ALIVE
                bd.drain()
                bd.ser.write(f"w {dur}\n".encode())
                seen: list[str] = []
                if watch:
                    time.sleep((dur - 50) / 1000 if dur >= 400 else dur * 0.9 / 1000)
                    sp = peer.status()
                    if dur <= 150 and sp["st"] != ST_ALIVE:
                        seen.append(f"step {step} stall {dur} ms on {bd.name}: {peer.name} lost the link (st={sp['st']})")
                    if dur >= 400 and sp["st"] == ST_ALIVE:
                        seen.append(f"step {step} stall {dur} ms on {bd.name}: {peer.name} still alive")
                try:
                    bd.wait_line(f"OK w {dur}", dur / 1000 + 1.0)
                except TimeoutError:
                    bd.retries += 1
                # The stall counter tells whether the command reached the board (USB)
                if bd.status()["ws"] == sb["ws"] + 1:
                    violations.extend(seen)
                    trace[-1] += f" {dur} ms" + ("" if watch else " (not watched)")
                else:
                    stalls_lost[0] += 1
                    trace[-1] += f" {dur} ms (command lost on the USB, not run)"
            time.sleep(rnd.uniform(0.0, 0.4))
            invariants(step, ev)
    except TimeoutError:
        print("--- last events ---")
        print(*trace[-15:], sep="\n")
        for bd in boards:
            print(f"--- probe {bd.name}: {bd.probe()}")
            m = [l for l in ANSI.sub("", bd.raw).splitlines() if l.startswith("READY")]
            print(f"    last READY line: {m[-1] if m else '-'}")
        raise

    # Recovery: everything back to normal, the link must come back and carry data
    for i, bd in enumerate(boards):
        if held[i]:
            bd.hold(False)
            held[i] = False
        bd.cmd("t 1")
        bd.cmd("r 1")
    if cfg["hitch"]:
        for x in boards:
            x.d("TEST_HITCHED", False)
        time.sleep(0.5)
        for x in boards:
            x.d("TEST_HITCHED", True)

    print("events: " + ", ".join(f"{k} {v}" for k, v in sorted(counts.items())))
    print("ComBus peak after each event: " + ", ".join(
        f"{k} {v[0]} us ({v[1]})" for k, v in sorted(cb_peak.items(), key=lambda kv: -kv[1][0])))
    for x in boards:
        if x.cb_avgs:
            s = sorted(x.cb_avgs)
            print(f"ComBus time per loop on {x.name}: mean {sum(s) // len(s)} us "
                  f"(median {s[len(s) // 2]}, worst mean {s[-1]}), peak {x.max_cb} us")
    print(f"console replies asked again (USB): a {a.retries}, b {b.retries}; stall commands lost: {stalls_lost[0]}")
    check(f"M{sc} no crash nor unexpected reboot",
          a.crashes() == 0 and b.crashes() == 0, f"a {a.crashes()}, b {b.crashes()}")
    # A loop blocked near the loss timeout (250 ms) would make the link look lost
    # lp leaves out the stall asked by `w`, but not the loop after it: the backlog it finds
    check(f"M{sc} longest loop under 100 ms on both", a.max_lp < 100 and b.max_lp < 100,
          f"a {a.max_lp} ms, b {b.max_lp} ms")
    if "stall" in cb_peak:
        check(f"M{sc} ComBus pass after a stall under 50 ms", cb_peak["stall"][0] < 50000,
              f"{cb_peak['stall'][0]} us ({cb_peak['stall'][1]})")
    check(f"M{sc} safety invariants held after every event", not violations,
          "; ".join(violations[:5]) + (f" (+{len(violations) - 5})" if len(violations) > 5 else ""))
    check_until(f"M{sc} recovery: STABLE and alive on both", lambda: stable(a) and stable(b), 8.0,
                lambda: f"a ct={a.status()['ct']} st={a.status()['st']}, b ct={b.status()['ct']} st={b.status()['st']}")
    sender, receiver, name = {"A": (a, b, "TEST_BRAKE_BUS"), "B": (b, a, "STEERING_STICK"),
                              "C": (a, b, "ENGINE_RPM_BUS")}[sc]
    sender.a(name, 4242)
    check_until(f"M{sc} recovery: data flows again ({name})", lambda: receiver.ga(name) == 4242, 1.5)
    for fail, bd in zip(cfg["fail"], boards):
        if fail:
            check_until(f"M{sc} recovery: {fail} healthy on {bd.name}", lambda: not bd.gd(fail), 1.5)


# =============================================================================
# 5. MAIN
# =============================================================================

def flash(env: str, port: str, flags: str = "") -> None:
    """Build and flash one board; `flags` (e.g. "-D BENCH_HZ=3u") replaces PLATFORMIO_BUILD_FLAGS for it."""
    print(f"flash {env} -> {port}" + (f"  [{flags}]" if flags else ""), flush=True)
    log = ROOT / ".pio" / f"bench_flash_{env}.log"
    environ = dict(os.environ)
    if flags:
        environ["PLATFORMIO_BUILD_FLAGS"] = flags
    # The auto-reset of esptool sometimes misses the download mode ("Wrong boot mode
    # detected"): one more attempt
    for _ in range(2):
        with open(log, "w", encoding="utf-8") as f:
            rc = subprocess.run(PIO + ["run", "-e", env, "-t", "upload", "--upload-port", port],
                                cwd=ROOT, env=environ, stdout=f, stderr=subprocess.STDOUT).returncode
        if rc == 0:
            break
    if rc != 0:
        raise RuntimeError(f"flash {env} failed, see {log}")
    log.unlink()
    keep_ids(env)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--a", required=True, help="serial port of board a")
    ap.add_argument("--b", required=True, help="serial port of board b")
    ap.add_argument("--no-flash", action="store_true")
    ap.add_argument("--steps", type=int, default=120, help="monkey test: events per scenario")
    ap.add_argument("--seed", type=int, default=None, help="monkey test: random seed (replay)")
    ap.add_argument("--kpm", type=int, default=500, help="corruption: writes corrupted, per thousand")
    ap.add_argument("--kbits", type=int, default=8, help="corruption: up to this many bits flipped")
    ap.add_argument("--ksecs", type=float, default=120.0, help="corruption: duration in s")
    ap.add_argument("--fa", default="", help="build flags of board a only (mismatch tests), e.g. \"-D BENCH_HZ=3u\"")
    ap.add_argument("--fb", default="", help="build flags of board b only")
    ap.add_argument("--xsecs", type=float, default=20.0, help="mismatch: duration in s")
    ap.add_argument("scenarios", nargs="*", default=["A", "B", "C"])
    args = ap.parse_args()

    for sc in args.scenarios:
        env_a, env_b = SCENARIOS[sc[1:]] if sc[0] in "MKFLX" and len(sc) == 2 else SCENARIOS[sc]
        if not args.no_flash:
            flash(env_a, args.a, args.fa)
            flash(env_b, args.b, args.fb)
        a = Board(args.a, env_a, env_a)
        b = Board(args.b, env_b, env_b)
        try:
            a.reboot()
            b.reboot()
            if sc.startswith("K") and len(sc) == 2:
                corruption(sc[1:], a, b, args.kpm, args.kbits, args.ksecs)
            elif sc.startswith("F") and len(sc) == 2:
                forged(sc[1:], a, b)
            elif sc.startswith("L") and len(sc) == 2:
                load(sc[1:], a, b)
            elif sc.startswith("X") and len(sc) == 2:
                mismatch(sc[1:], a, b, args.xsecs)
            elif sc.startswith("M"):
                seed = args.seed if args.seed is not None else int(time.time())
                monkey(sc[1:], a, b, args.steps, seed)
            else:
                {"A": scenario_a, "B": scenario_b, "C": scenario_c,
                 "N1": scenario_n_sockets, "N2": scenario_n_tractors}[sc](a, b)
        except (TimeoutError, KeyError) as e:
            check(f"{sc} aborted", False, repr(e))
            for x in (a, b):
                x.drain()
                print(f"--- last output of {x.name} ---\n{ANSI.sub('', x.raw)[-1500:]}\n---")
        finally:
            for x in (a, b):
                x.ser.rts = False          # never leave a board held in reset
                x.ser.close()

    passed = sum(1 for _, ok, _ in RESULTS if ok)
    print(f"\n{passed}/{len(RESULTS)} checks passed")
    for label, ok, detail in RESULTS:
        if not ok:
            print(f"  FAIL  {label}   [{detail}]")
    return 0 if passed == len(RESULTS) else 1


if __name__ == "__main__":
    sys.exit(main())
