# Run level module

This module decides, holds and applies the run level of a machine: IDLE, STARTING, RUNNING, TURNING_OFF, SLEEPING, SHUTDOWN. It is the same for every machine.

| File | Role |
|------|------|
| `runlevel.cb` | The channel `RUNLEVEL` (SYSTEM, owned by the board with `HAS_RUNLEVEL_MANAGER`). |
| `runlevel.cbchain` | The run-level chain, in the body of the chains (`protected: chain`). Its steps: the power switch, SHUTDOWN held, failsafe, start, stop, safe init, sleep timeout, soft failsafe. It reads `KEY_ACTIVE`, the failsafe and the other inputs in the snapshot. |

## Who Reads RUNLEVEL

- **`main()`** applies each level in the same standard way on every machine. It enables, disables or puts to sleep the drivers, and in RUNNING it sends each driver the value of its bus. It contains nothing specific to a machine: what a machine does at each level is set in its configuration (its chains and its devices).
- **The chain runner** resets the state of the simulation when the level is not RUNNING: a machine that starts again starts from rest.
- **The chains** read it in the snapshot, like any bus: the key (to know that the machine runs), the cruise control (to let go out of RUNNING).
- **The dashboards** show it.

## Who Writes RUNLEVEL

`RUNLEVEL` has few writers. This rule is what keeps SHUTDOWN final.

- **The run-level chain** of this module decides the level. Its first step, `shutdown_hold`, claims the chain once the level is SHUTDOWN. The rest of the chain does not run, so no step can write over SHUTDOWN.
- **The state machine of `main()`** writes only its own automatic moves: STARTING → RUNNING, TURNING_OFF → IDLE, and SHUTDOWN for a value outside `RunLevel`. None of them starts from SHUTDOWN.
- **The init** writes IDLE once, at boot.
- Nothing else writes it. The other boards of a node receive it by diffusion (`uplink`, one writer: the board with `HAS_RUNLEVEL_MANAGER`). They only read it.

There is no second guard: SHUTDOWN is final because of `shutdown_hold` and of this rule. A new writer of `RUNLEVEL`, outside the chain, must never write over SHUTDOWN. Only a hardware reset leaves SHUTDOWN.

## SHUTDOWN: the Node Shuts Down

SHUTDOWN is the end of the node, not a pause. The processor stops (when the board supports it), or the power is cut. It is not a half-running state: a node that still does things is IDLE.

- **Nothing is driven any more.** The outputs reach their safe state through the hardware (pull resistors, the power cut). Only the hardware that exists has an effect.
- **Nothing is put back to rest first.** The other boards of the node and the coupled nodes see the link go silent, and react with their own failsafe. The loss of a board link is a hard fault: the whole node shuts down.
- **Only the faulty node shuts down.** A coupled node may suffer the same fault (an electrical fault, for example): it then shuts down by its own logic. Otherwise, the loss of the link puts it in IDLE, which points to the faulty node.
- **Only a hardware reset leaves SHUTDOWN.** The faulty node is found and restarted by hand.
- **The power cut.** With `-D HAS_POWER_SWITCH`, the first step of the run-level chain raises the channel `POWER_SW` (`core/system/hw/power_sw.cb`) while the level is SHUTDOWN. It is a device of its own, like the drivers and the servos: a machine wires it to its relay or switch module, like any signal device. The code that drives the signal outputs does not exist yet. Until then, `POWER_SW` is on the bus, with no effect on the hardware.

The level was called HALT until 2026-12-18. The name HALT stays free: later, it may mean "prepare the shutdown" (for example, a dump for debugging).

## The Key and the Delays

The delays are in the default configuration of the module (15 min before sleep). A machine changes them in its own copy of the chain. `timeoutMs: 0` in the `sleep_timeout` step turns the sleep off: a fixed machine (a conveyor) never falls asleep.

The key is a module of its own (`core/system/modules/key/`): it writes `KEY_ACTIVE`, the request to run, and this chain reads it. Every machine driven by a command source has the key module. A source without a key button still starts the machine: the source manager turns the key for it (see the [key module](../key/README.md)). Without a command source, the steps of the key are left out, and nothing moves the run level from IDLE to STARTING.
