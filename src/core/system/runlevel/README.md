# Run level module

What decides, holds and applies the run level of a machine (IDLE, STARTING, RUNNING, TURNING_OFF, SLEEPING, HALT). Generic to every machine: the machine only reacts to the level in its `main()`.

| File | Role |
|------|------|
| `runlevel.cb` | Channel `RUNLEVEL` (SYSTEM, owned by the board with `HAS_RUNLEVEL_MANAGER`). |
| `key_active.cb` | Channel `KEY_ACTIVE`, the request to run (only with `HAS_IGNIT_KEY`). |
| `runlevel_config.h` | The run-level chain: HALT held, failsafe, start, stop, safe init, sleep timeout, soft failsafe. |
| `key_runlevel_config.h` | The key chain (only with `HAS_IGNIT_KEY`): key on, key off, idle timeout, key release. |
| `proc_config.h/.cpp` | The array of the two chains (`kInputChains`), run on the board with `HAS_INPUT_PROC`. |

## Who writes RUNLEVEL

`RUNLEVEL` has few writers, and the rule is what keeps HALT final:

- **The run-level chain** of this module decides the level.  Its first step, `halt_hold`, claims the chain once the level is HALT: nothing behind it runs, so no step writes over HALT.
- **The state machine of `main()`** writes only the automatic moves it owns: STARTING → RUNNING, TURNING_OFF → IDLE, and HALT for a value outside `RunLevel`.  None of them starts from HALT.
- **The init** writes IDLE once, at boot.
- Nothing else writes it.  On the other boards of a node it arrives by diffusion (`uplink`, one writer: the board with `HAS_RUNLEVEL_MANAGER`); everybody else only reads it.

There is no second guard: HALT is final because of `halt_hold` and of this rule.  A new writer of `RUNLEVEL` outside the chain must never write over HALT.  Only a hardware reset leaves HALT.

The delays are the default config of the module (3 s key hold, 2 min idle, 15 min sleep). A machine without a key has no key chain, no idle timeout and no sleep. The button `KEY_BTN` stays an input of the machine type for now. Work in progress: `doc/WIP - RunLevel manager.md`.
