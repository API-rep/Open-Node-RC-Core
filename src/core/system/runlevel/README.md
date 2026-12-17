# Run level module

What decides, holds and applies the run level of a machine (IDLE, STARTING, RUNNING, TURNING_OFF, SLEEPING, HALT). Generic to every machine: the machine only reacts to the level in its `main()`.

| File | Role |
|------|------|
| `runlevel.cb` | Channel `RUNLEVEL` (SYSTEM, owned by the board with `HAS_RUNLEVEL_MANAGER`). |
| `key_active.cb` | Channel `KEY_ACTIVE`, the request to run (only with `HAS_IGNIT_KEY`). |
| `runlevel_config.h` | The run-level chain: HALT held, failsafe, start, stop, safe init, sleep timeout, soft failsafe. |
| `key_runlevel_config.h` | The key chain (only with `HAS_IGNIT_KEY`): key on, key off, idle timeout, key release. |
| `proc_config.h/.cpp` | The array of the two chains (`kInputChains`), run on the board with `HAS_INPUT_PROC`. |
| `runlevel_manager.h` | `runlevel_after_halt()`: HALT is final, only a hardware reset leaves it. |

The delays are the default config of the module (3 s key hold, 2 min idle, 15 min sleep). A machine without a key has no key chain, no idle timeout and no sleep. The button `KEY_BTN` stays an input of the machine type for now. Work in progress: `doc/WIP - RunLevel manager.md`.
