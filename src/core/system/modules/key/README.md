# Key module

The ignition key of a machine. It turns the pulses of its button into a request to run.

The module exists only with `-D HAS_IGNIT_KEY`. It runs on the board that acquires the commands and owns the run level (`HAS_INPUT_PROC`, `HAS_RUNLEVEL_MANAGER`, `HAS_REMOTE`). It is a block in the body of a chain, so it runs at every level.

| File | Role |
|------|------|
| `key_active.cb` | The channel `KEY_ACTIVE`, the request to run. It is the only output of the module. |
| `cb_key.h/.cpp` | The block `cb_key_update`: it reads the pulses and keeps the state. |
| `key.cbchain` | The chain `key`, `protected: chain`. A machine can change its configuration only, in its own `key.cbchain`. |

## Pulses, not Positions

`KEY_BTN` carries pulses. Only a change gives an order; nothing is held.

- **A short pulse** (released before the threshold) asks to run, when it is released.
- **A long pulse** (it reaches the threshold) asks to stop, as soon as it reaches it.
- **The threshold** is `longPressMs` in the configuration, in milliseconds. The default is 200 ms, for a source that makes its pulses by logic. A button pressed by a person sets its own value: `cfg: { longPressMs: 3000 }` in the `key.cbchain` of the Volvo.
- **A switch** is emulated by its source, typically a remote. Switching it up sends a pulse of 60 ms; switching it down sends a pulse of 300 ms. The remote stores no state: it only sees its own switch change.

## States

| State | It leaves when | To |
|---|---|---|
| OFF | a short pulse | REQUESTED (`KEY_ACTIVE` = 1) |
| REQUESTED | the run level starts or runs | ON |
| REQUESTED | the run level stays IDLE for 100 ms (an input is held, or a soft fault) | OFF |
| ON | a long pulse; or 2 min in RUNNING with every input at rest; or the machine stops (IDLE, SLEEPING, SHUTDOWN) | OFF (`KEY_ACTIVE` = 0) |

The block reads the run level as it was at the end of the previous loop. REQUESTED is the state that waits for it.

The run-level chain reads `KEY_ACTIVE` with its own steps:

- when `KEY_ACTIVE` rises, the machine starts, from any level (so it also wakes from SLEEPING);
- when `KEY_ACTIVE` falls, the machine stops, from RUNNING only.

If a loop lasts longer than a short pulse, the pulse can be lost. The module then logs it once.

## Without a Key

Without `HAS_IGNIT_KEY`, the machine has no `KEY_ACTIVE` channel and no `key` chain. The run-level chain loses the steps that read the key: start, stop, and the sleep timeout. So a machine without a key never sleeps, and never stops by itself after a time without input.

**Today, a machine without a key does not start either:** nothing else moves the run level from IDLE to STARTING. It has been decided that it will start at boot, when the inputs are at rest (see [WIP - Master](<../../../../../doc/WIP - Master.md>), §4).
