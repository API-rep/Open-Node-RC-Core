# Key module

The ignition key of a machine. It turns the pulses of its button into a request to run.

Every machine driven by a command source has the module: it has no flag of its own. It runs on the board that acquires the commands and owns the run level (`HAS_INPUT_PROC`, `HAS_RUNLEVEL_MANAGER`, `HAS_REMOTE`). It is a block in the body of a chain, so it runs at every level.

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
| ON | a long pulse; or 2 min in RUNNING with every input at rest (`idleTimeoutMs`, 0 = never); or the machine stops (IDLE, SLEEPING, SHUTDOWN) | OFF (`KEY_ACTIVE` = 0) |

The block reads the run level as it was at the end of the previous loop. REQUESTED is the state that waits for it.

The run-level chain reads `KEY_ACTIVE` with its own steps:

- when `KEY_ACTIVE` rises, the machine starts, from any level (so it also wakes from SLEEPING);
- when `KEY_ACTIVE` falls, the machine stops, from RUNNING only.

If a loop lasts longer than a short pulse, the pulse can be lost. The module then logs it once.

## A Source Without a Key Button

The key button belongs to the source, not to the machine. A PS4 controller has one (TRIANGLE on the dumper truck). A basic RC receiver has none. The same machine must start with both.

A source without a key button says so: `autoKey` in its `RemoteSourceDev`. The source manager then turns the key for the driver ([command sources](../../input/README.md)):

- Each time this source takes over (at boot, after a loss), it waits until all its inputs are at rest. Then it sends a short pulse of 60 ms on `KEY_BTN`. The machine starts as with a real key.
- An input held keeps the machine in IDLE. The machine starts by itself when the input is released.
- When the source is lost, the machine goes back to IDLE. When the source comes back, the machine starts again by itself. This is the habit of basic RC: switch the transmitter on, and the model is live.
- A soft fault that goes away does not start the machine again: there is no take-over, so no pulse.

Such a machine sets `idleTimeoutMs: 0` in its `key.cbchain`. Otherwise the key stops it after 2 min at rest, and nothing turns the key again: the source keeps driving, so there is no new take-over.

## The Delays at 0

- `idleTimeoutMs: 0` in the `key` chain: the machine never stops by itself, however long its inputs stay at rest.
- `timeoutMs: 0` in the `sleep_timeout` step of the [run-level chain](../runlevel/README.md): the machine never falls asleep.

A fixed machine (a conveyor) uses both: it works for hours without a touch.

## Without a Command Source

A board that owns the run level but acquires no commands (no `HAS_REMOTE`: a bench, a test of the links) has no `KEY_ACTIVE` and no `key` chain. The run-level chain loses the steps that read the key: start, stop, and the sleep timeout. Nothing moves the run level from IDLE to STARTING, so the machine never starts, and it never falls asleep: nothing could wake it.
