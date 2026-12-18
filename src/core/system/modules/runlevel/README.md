# Run level module

What decides, holds and applies the run level of a machine (IDLE, STARTING, RUNNING, TURNING_OFF, SLEEPING, SHUTDOWN). Generic to every machine: the machine only reacts to the level in its `main()`.

| File | Role |
|------|------|
| `runlevel.cb` | Channel `RUNLEVEL` (SYSTEM, owned by the board with `HAS_RUNLEVEL_MANAGER`). |
| `key_active.cb` | Channel `KEY_ACTIVE`, the request to run (only with `HAS_IGNIT_KEY`). |
| `runlevel_config.h` | The run-level chain: the power switch, SHUTDOWN held, failsafe, start, stop, safe init, sleep timeout, soft failsafe. |
| `key_runlevel_config.h` | The key chain (only with `HAS_IGNIT_KEY`): key on, key off, idle timeout, key release. |
| `proc_config.h/.cpp` | The array of the two chains (`kInputChains`), run on the board with `HAS_INPUT_PROC`. |

## Who writes RUNLEVEL

`RUNLEVEL` has few writers, and the rule is what keeps SHUTDOWN final:

- **The run-level chain** of this module decides the level.  Its first step, `shutdown_hold`, claims the chain once the level is SHUTDOWN: nothing behind it runs, so no step writes over SHUTDOWN.
- **The state machine of `main()`** writes only the automatic moves it owns: STARTING → RUNNING, TURNING_OFF → IDLE, and SHUTDOWN for a value outside `RunLevel`.  None of them starts from SHUTDOWN.
- **The init** writes IDLE once, at boot.
- Nothing else writes it.  On the other boards of a node it arrives by diffusion (`uplink`, one writer: the board with `HAS_RUNLEVEL_MANAGER`); everybody else only reads it.

There is no second guard: SHUTDOWN is final because of `shutdown_hold` and of this rule.  A new writer of `RUNLEVEL` outside the chain must never write over SHUTDOWN.  Only a hardware reset leaves SHUTDOWN.

## SHUTDOWN: the node shuts down

SHUTDOWN is the end of the node, not a pause: the processor stops (when the board supports it) or the power is cut. It is not a half-running state: a node that still does things is IDLE.

- **Nothing is driven any more.** The safe state of the outputs is the business of the hardware (pull resistors, the power cut): only the existing hardware has an effect.
- **Nothing is put back to rest before.** The other boards of the node and the coupled nodes see the link go silent and react with their own failsafe (the loss of a board link is a hard fault: the whole node shuts down).
- **Only the faulty node shuts down.** A coupled node that suffers the fault too (an electrical fault…) shuts down by its own logic; otherwise the loss of the link puts it in IDLE, which points at the faulty one.
- **Only a hardware reset leaves it**, the faulty node is found and restarted by hand.
- **The power cut:** with `-D HAS_POWER_SWITCH`, the channel `POWER_SW` (`core/system/hw/power_sw.cb`) is raised by the first step of the run-level chain while the level is SHUTDOWN. It is a device of its own, like the drivers and the servos; a machine wires it to its relay or switch module like any signal device. The pilot of the signal outputs does not exist yet: until then `POWER_SW` is on the bus with no hardware effect.

The level was called HALT until 2026-12-18. The name HALT stays free: it may later mean "prepare the shutdown" (a dump for debugging…).

The delays are the default config of the module (3 s key hold, 2 min idle, 15 min sleep). A machine without a key has no key chain, no idle timeout and no sleep. The button `KEY_BTN` stays an input of the machine type for now. Work in progress: `doc/WIP - RunLevel manager.md`.
