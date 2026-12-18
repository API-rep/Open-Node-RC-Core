# Run level module

What decides, holds and applies the run level of a machine (IDLE, STARTING, RUNNING, TURNING_OFF, SLEEPING, SHUTDOWN). Generic to every machine: the machine only reacts to the level in its `main()`.

| File | Role |
|------|------|
| `runlevel.cb` | Channel `RUNLEVEL` (SYSTEM, owned by the board with `HAS_RUNLEVEL_MANAGER`). |
| `runlevel.cbchain` | The run-level chain, in the body of the chains (`protected: chainOnly`): the power switch, SHUTDOWN held, failsafe, start, stop, safe init, sleep timeout, soft failsafe. It reads KEY_ACTIVE, the failsafe and the rest of the inputs in the snapshot. |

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

The delays are the default config of the module (15 min sleep). The key is a module of its own (`core/system/modules/key/`): it writes `KEY_ACTIVE`, the request to run, that this chain reads. A machine without a key has no key module, no idle timeout and no sleep.
