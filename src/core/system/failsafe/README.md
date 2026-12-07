# Failsafe Module

A machine must stop safely when something goes wrong: a battery too low, a link that goes silent, a driver who is no longer there. The failsafe module gathers these faults, decides how serious they are, and tells the machine. It knows neither the machine nor its motors: it only publishes two alarms, and the machine decides how to react.

---

## 1. Two Severities, Two Chains

The module distinguishes two severities of fault. Each one has its aggregate and its reaction:

| Chain | Aggregate | Reaction (run level) | Example of cause |
|---|---|---|---|
| **hard** | `FAILSAFE_HARD` | `HALT`: motors stopped, put to sleep, disabled; only a reboot leaves it | low battery, loss of a link between boards |
| **soft** | `FAILSAFE_SOFT` | `IDLE`: on hold; resuming takes the key | no command source drives, loss of a link to another node |

**Why two chains**: losing the remote for a moment (switching to another machine, going out of range) must not trigger the full safety sequence. The machine stops and waits.

The aggregate states the **severity**, not the reaction: the reaction may change without any renaming. The hard chain always wins over the soft one (§6).

The whole module is enabled by `HAS_FAILSAFE` (set by `[env:machines]`). Without it, there is no chain, no aggregate and no contributor.

---

## 2. Naming Conventions

| Element | Form | Examples |
|---|---|---|
| aggregate | `FAILSAFE_<SEVERITY>` | `FAILSAFE_HARD`, `FAILSAFE_SOFT` |
| contributor | `<SOURCE>_FAIL` | `VBAT_FAIL`, `BOARD_LINK_FAIL`, `NODE_LINK_FAIL` |
| flag of a contributor | `HAS_<SOURCE>_FAILSAFE` | `HAS_VBAT_FAILSAFE`, `HAS_BOARD_LINK_FAILSAFE` |
| flag of the module | `HAS_FAILSAFE` | — |

All these channels belong to the **`failsafe`** theme: the **failsafe group**. They are alarms, "true = fault". Their safe value is therefore `true`, declared `value: fault` in the `.cb` (§4).

---

## 3. Contributors

A contributor states a **fact** ("the battery is failing", "a link between boards is down"), without any severity. The chain that reads it decides the severity.

| Contributor | Fact | Written by | Flag | Chain today |
|---|---|---|---|---|
| `VBAT_FAIL` | the battery is below its threshold | the battery module | `HAS_VBAT_FAILSAFE` | hard |
| `BOARD_LINK_FAIL` | a receiving link between boards of the node is lost | the link supervisor | `HAS_BOARD_LINK_FAILSAFE` | hard |
| `NODE_LINK_FAIL` | no command source drives (none alive, or several), or a receiving link to another node is lost | the [source manager](../input/README.md) on a board with a source module, the link supervisor elsewhere | `HAS_NODE_LINK_FAILSAFE` | soft |

`BOARD_LINK_FAIL` and `NODE_LINK_FAIL` are fed by the **scope** of the link: a link between boards counts as lost if it is silent, or never seen once its startup grace (`startupGraceMs`) is over; a link to another node counts as soon as it is not alive, never seen included. There is no per-link loss policy: the severity is decided by placing the contributor in a chain. The link of a command source (the remote) does not count in `combus_links_lost()`: its loss is the loss of a source, counted by the source manager ([command sources](../input/README.md)).

| Contributor | Fact | Written by | Flag | Chain |
|---|---|---|---|---|
| the contributor of a coupler, named by it (`TRAILER_LINK_FAIL`) | hitched without a healthy link: pairing failed or in conflict, link lost, or refused at boot | the link supervisor | none of its own: declared by the machine | chosen by the machine |

The contributor of a coupler is healthy while nothing is hitched and during pairing, and a coupled link never counts in `NODE_LINK_FAIL`. See [coupling](../combus/protocol/coupling/README.md#loss).

A contributor requires `HAS_FAILSAFE` and **its own flag**, never the flag of a chain: it stays neutral, and **pluggable** into the hard chain (a serious fault) or the soft one (a lighter one). It is read by **a single chain**, which re-arms it after reading (§4): to change its severity, move its line to the other chain.

---

## 4. Proof of Life: `fault` by Default and Re-arming

Each alarm is `true` (fault) by default: `value: fault` in its `.cb`. The builder checks it: a digital channel of the `failsafe` theme must declare `fault`, and `fault` is refused anywhere else.

On every cycle:

```text
source module  → writes its contributor to false (healthy) if all is well
chain          → reads the contributor, ORs it into the aggregate,
                 then puts it back to true (cb_or_fn: "consume + guard")
```

If the source module stops writing, its contributor stays `true`: the fault is raised. The contributor is both a health state and a **proof of life**, without timeout or timestamp. Consequence: the instant value of a contributor on the bus is not the health state; read the aggregate.

---

## 5. The Chains

Both chains have the same shape: a reset first (aggregate to 0, healthy), then one OR per contributor (`cb_or_fn`). The aggregate becomes `true` as soon as a contributor is at fault, for the cycle. A contributor only exists with its flag; a chain without any contributor writes `false` on every cycle.

**The order of a cycle** matters: every writer of a contributor runs before the chains (the reception of the links and its supervisor, then the command sources, then the battery), then the hard chain, then the soft chain. Both aggregates are therefore fresh when the run level chain and the state machine of the machine read them, and their startup value never reaches the state machine.

### Shared Across the Node

Both aggregates belong to the whole node. When one board overheats, every board must stop; once that board is fine again, all of them may go on. So `FAILSAFE_HARD` and `FAILSAFE_SOFT` are [`both_or`](../combus/channel_directions.md) channels: any board may raise them, and they stay raised as long as at least one board raises them.

A value written by several boards cannot simply be sent like the others:

- **Overwriting**: if a received frame overwrote the value of the board, its chain would erase it again on the next cycle, or the other way round.
- **Ping-pong**: if a board sent back to a link what it has just received from it, both ends would keep each other's alarm alive, and it would never fall back.

So each board keeps the two sides of the alarm apart:

- **its own value**, the one its chain recomputes on every cycle;
- **the last value received on each link**, kept in the snapshot of that link.

What the board reads is their OR: its own value, or any live link. A received frame never overwrites the own value of the board; it only updates the value of its link.

Three rules complete it:

1. **No echo.** On each link, a board sends its own value OR what the other links brought, never what this link brought itself.
2. **A board that never writes the alarm only relays it.** Otherwise, a board that only receives `FAILSAFE_HARD` would send its safe value, a fault, and the node would never leave the failsafe.
3. **A lost link no longer counts**: its last value is stale. The loss itself is reported by the link contributors.

Example, three boards of a node: E, a motor extension, computes its own `FAILSAFE_HARD`; S, another extension, only receives it.

```text
      E ──── L1 ──── M ──── L2 ──── S
```

- **E overheats.** M receives `1` from E, and its value becomes `1`. It sends `1` to S, but only its own value, `0`, back to E.
- **E cools down.** Nothing keeps the `1` alive any more: E, M and S all fall back to `0`.

Without the no-echo rule, M would have sent `1` back to E, and the two would keep the alarm alive forever. And if S sent its safe value instead of relaying, M would never leave the failsafe.

---

## 6. Reaction: the Run Level Chain

The module knows neither run levels nor machines. The reaction lives in the run level chain of the machine (for the Volvo, `runlevel_config.h`), which must keep three priorities:

1. **The hard failsafe wins over everything**: while `FAILSAFE_HARD` is true, the run level is `HALT`, and nothing behind it in the chain may change it.
2. **`HALT` is only left by a reboot**: once the hard fault has fallen, neither the key nor the soft fault leaves it. At reboot, the run level starts at `IDLE`.
3. **The soft failsafe wins over the key**: while `FAILSAFE_SOFT` is true, the run level is `IDLE`, whatever the key does.

**Resuming from the soft failsafe is manual.** Once the fault is gone, nothing is written: the machine stays in `IDLE`, and the operator restarts it with the key. The same happens when the controller is first connected after startup. So that a key turned during the fault never restarts the machine by itself when it clears, the soft failsafe is the last step of the chain: the steps of the key run before it on every cycle, and keep their edges current.

`main.cpp` reacts to the run level: on `HALT`, it stops the motors, puts them to sleep and disables them. Any value outside `RunLevel` (a bug, a corrupted value) is treated as a hard fault: it becomes `HALT`, which is then held.

---

## 7. Rules to Keep

- **The module** holds no business logic (battery, links, inputs): it aggregates contributors and publishes two aggregates.
- **A source module** owns its contributor and writes it on every cycle.
- **A contributor** is read by a single chain.
- **A failsafe** never touches the [contract of a link](../combus/protocol/handshake/README.md): blocking the frames would block the failsafe of the other boards.
- **A machine** chooses its contributors (flags) and their chain (a line in the chain), and provides its reaction (run level chain).
