# Key module

The ignition key of a machine: from the pulses of its button to the request to run. Only with `-D HAS_IGNIT_KEY`, on the board that acquires the commands and owns the run level (`HAS_INPUT_PROC`, `HAS_RUNLEVEL_MANAGER`, `HAS_REMOTE`). It is a block in a chain of the body: it runs at every level.

| File | Role |
|------|------|
| `key_active.cb` | Channel `KEY_ACTIVE`, the request to run: the only output of the module. |
| `cb_key.h/.cpp` | The block `cb_key_update`: the pulses, the state. |
| `key.cbchain` | The chain `key`, `protected: chain`: a machine changes its configuration only, in a `key.cbchain` of its own. |

## Pulses, not positions

`KEY_BTN` carries pulses; only a change gives an order, nothing is held.

- **A short pulse** (released before the threshold) asks to run, at its release.
- **A long pulse** (reaches the threshold) asks to stop, as soon as it reaches it.
- **The threshold** is in milliseconds, `longPressMs` of the configuration: 200 ms without a value (a source that makes its pulses by logic); a button pressed by a human declares its own (`cfg: { longPressMs: 3000 }` in the `key.cbchain` of the Volvo).
- **A switch** is emulated by its source: up, a pulse of 60 ms; down, a pulse of 300 ms. The remote stores no state: it only sees its own switch change.

## States

| State | Leaves it | To |
|---|---|---|
| OFF | a short pulse | REQUESTED (`KEY_ACTIVE` = 1) |
| REQUESTED | the run level starts or runs | ON |
| REQUESTED | the run level stayed IDLE for 100 ms (an input held, a soft fault) | OFF |
| ON | a long pulse; 2 min with every input at rest while RUNNING; the machine stops (IDLE, SLEEPING, SHUTDOWN) | OFF (`KEY_ACTIVE` = 0) |

The block reads the run level as it was at the end of the previous loop: REQUESTED is the state that waits for it. The run-level chain reads `KEY_ACTIVE` with its own steps: its rise starts the machine (from any level, so it wakes SLEEPING), its fall stops it (from RUNNING only). A loop longer than a short pulse may lose one: the module logs it once.
