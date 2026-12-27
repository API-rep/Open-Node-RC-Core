# Command Sources

A machine can be driven by the remote of the project, by a controller plugged into the machine, tomorrow by an RC receiver. Seen from the machine, they all do the same thing: they bring commands. This folder holds what they share, so that each of them is only a small module, and the machine never needs to know which one drives.

---

## The Concept

* **The inputs of the machine type** (`*_STICK`, `*_BTN`) are where the commands enter: the commands as the machine receives them, before its processing chains. They are `BOARD` channels, declared by the machine type under `requires: [HAS_REMOTE]`: they only exist on the board that acquires the commands, and never travel between boards.
* **One source is one module**: the controller, the remote, a receiver. Each module says whether its source is alive, and its **mapper** writes the inputs from what the source gives.
* **One source alive drives.** When none is alive, or when several are, no source drives: the inputs go back to their safe value (stick at neutral, button released) and the loss is raised (`NODE_LINK_FAIL`). Two sources alive at once never drive the machine: nobody can know which one the driver holds.
* **The commands are processed where they are acquired.** The chains of the same board turn the inputs into the commands of the machine type (`STEERING_BUS`, `TRACTION_BUS`...), which the other boards of the node receive.

```text
  PS4 controller ─► backend ─► reframer ─► mapper ─┐
                                                   ├─► source manager: one source alive ─► *_STICK, *_BTN ─► input chains ─► *_BUS
  remote ═link═► snapshot of the link ─► mapper ───┘
```

---

## The Source Manager

The source manager (`remote_source.*`) asks each source, on every cycle, whether it is alive, then lets the only one alive write the inputs. It has no state of its own: the caller owns the sources (at most `kRemoteSourceMaxCount`) and their watch.

A source, for the source manager, is two calls (`RemoteSourceDev`):

* `poll()`: read the source, say whether it is alive. Called for every source, on every cycle.
* `apply()`: write the inputs. Called only for the source that drives, right after.

A source that is not alive keeps its hands off the inputs: the source manager writes their safe value.

**The return to rest.** A source that becomes the driver (at boot, after a loss, after two sources alive) does not drive at once. It waits until every input it must find at rest is at its safe value, all at the same time, for a short while (`kRemoteRestHoldMs`). Until then, the inputs keep their safe value and the loss stays raised. A stick held when the controller comes back never reaches the machine: the driver lets go first, then drives.

* Every input must be found at rest by default. An input that may stay held without danger (a light switch) declares `safeAtInit: false` in its `.cb`; a forgotten flag only blocks the resume, it never lets a held command through.
* The key is exempt: it is pressed precisely to start. Held when the controller comes back, it starts the machine, with every other input at rest.
* The ComBus Builder generates the list of the inputs to check. The machine gives it to the source manager; an empty list drives at once.

**The start.** The same check guards the start by the key. The source manager publishes it on every cycle, `INPUTS_SAFE_INIT`: true when every input of the list is at its safe value. The runlevel chain of the machine sends a start back to `IDLE` while it is false; the start never comes back by itself, the driver releases and presses again. It is the position of the commands, not their health: during a loss the inputs are at their safe value, and it is true.

**A source without a key button.** A basic RC receiver has no key button, but it must still start the machine. Such a source declares `autoKey` in its `RemoteSourceDev`, and the board gives the key input to the source manager (`keyInput`, `KEY_BTN` on the dumper truck). Each time this source takes over, once its inputs are at rest, the source manager presses the key for it: a short pulse of 60 ms, written after the mapper. The machine starts as with a real key. When the source comes back after a loss, it takes over again and the machine starts again by itself. The same source that keeps driving never presses the key again. The key module explains the rest ([key module](../modules/key/README.md)).

**The loss.** On a board that compiles a source module, the source manager writes `NODE_LINK_FAIL`: no source, or several. It also folds in the loss of the other links to another node (`combus_links_lost()`). On any other board, the link supervisor writes it, as before.

**In the loop**, the source manager runs right after the reception of the links, before the failsafe and the processing chains: they always read the inputs of this cycle.

---

## A Module: Backend, Reframer, Mapper

The generic module (`remote_module.*`) is made of three layers:

| Layer | Role |
|---|---|
| **Backend** | reads the device and writes the channels of the source, already scaled to the bus; says how old its last sample is |
| **Reframer** | optional: a chain of the `source` stage (deadband, centre, expo), stateless processors only, run after each read that succeeded |
| **Mapper** | a table, from the channels of the source to the inputs of the type |

**Alive or not.** The module decides, from the age of the last sample, on every cycle: no sample, or one older than the maximum age of its configuration, and the source is not alive. What a device says of its own connection is not trusted. A module that cannot give the age of its samples, or has no maximum age, is refused, at boot as at the door of the mapper.

**The channels of a source** are `BOARD` channels of the `source` theme, under the flag of the module (`PS4_LX`, `PS4_CROSS`...). Their names never end with `_STICK` or `_BTN`, which are kept for the inputs of the type.

**The read rhythm.** A module reads its source once per period, with a ceiling (`kRemoteSourceMaxHz`) checked at build time. The reframer runs once per sample, never between two: its cost follows the rhythm of the source, not the speed of the loop.

**The mapper** is a configuration, a simple switchboard: one row per input, `{ channel of the source, input, inversion, modifiers }`. The scaling belongs to the backend, the framing to the reframer, the behaviour of the machine to its chains.

* The machine type gives a table for each source (`core/config/machines/<type>/inputs/`, `ps4_map.cpp` for the PS4). An instance may replace it whole with its own.
* The module only reads its table in RAM. The single door is `remote_map_apply()`, at boot: it checks the whole table, then copies it at once. A table is refused when it is too long, when a row reads a channel that is not on the bus or writes a channel that is not an input of this board, or when two rows share an input, or the same channel with the same modifiers. A refused table leaves the source refused, with its cause in the log: it is never alive.
* An input without a row keeps its safe value.

**The command matrix** gives one button several inputs, like the Alt key of a keyboard. It is the only gesture the mapper knows.

* A table may declare up to four **modifiers**. A modifier is a button of the source with no row of its own.
* Each row names the modifiers that must be held. At the press of its button, the row whose modifiers are exactly the ones held is picked. It stays picked until the button is released, even if a modifier is released first.
* A modifier tapped alone, with no other button pressed meanwhile, gives a short pulse on its own input.
* Without modifiers, every row is picked at every press: the plain switchboard.
* The checks of the door cover the modifiers too: a row may only name a declared modifier; a modifier reads a channel of the bus, gives an input of this board, and shares neither its button nor its input with a row or another modifier.

---

## The PS4 Controller

The PS4 module (`ps4/`, `-D HAS_REMOTE_PS4`) is a backend on top of the PS4 library, over Bluetooth. It is thin on purpose: Bluetooth is bound to leave, one radio per configuration.

On every read, the backend writes all the channels of the source (`ps4.cb`):

* a stick: to `[0..max]`, neutral at the centre, with a deadband around it;
* an analog trigger (L2, R2): to `[neutral..max]`, neutral when released, with a deadband above the rest, so that the safe value of every analog channel stays the neutral;
* a button: as read; the triggers also give `PS4_L2_PRESSED` and `PS4_R2_PRESSED`.

Without a report recent enough (`kPs4MaxAgeMs`), every channel takes its safe value, and the source is not alive. A report of before a loss never drives: a Bluetooth reconnection takes longer than this maximum age.

---

## The Remote of the Project

The remote is another node: its commands arrive through a real link (UART today, ESP-NOW to come), with everything a link between nodes has: handshake, contract, age, loss. Its module (`remote_node/`, `-D HAS_REMOTE_NODE`) does not use the generic module: the link already plays the role of the backend.

**The link of a command source writes no bus.** Its `ComDev` is marked `source`: no target bus is given to it at setup. Its frames stay in the snapshot of the link, and the module reads them:

* **alive**: the link is `ALIVE`, with a valid snapshot;
* **mapper**: the table the ComBus Builder generates for the link (`kRemoteLink`), applied to the snapshot by `combus_rx_apply_snapshot()`, with the identity of the board (`BOARD`), so that it reaches the inputs. It is the same code as the one a link uses on its target bus: only the bus and the identity differ;
* **when it does not drive** (its loss, two sources alive, the wait for rest, another source): the module writes nothing. The source manager sends the inputs back to their safe value, as for any source that does not drive: it is the only owner of that rule.

The link supervisor leaves a source link out of `combus_links_lost()` and out of its safe values: the source manager and the module take care of both.

---

## Configuring a Board

| Flag | Meaning |
|---|---|
| `HAS_REMOTE` | the board acquires the commands: it carries the inputs of the machine type, one board per machine |
| `HAS_REMOTE_PS4` | the PS4 module; needs `HAS_REMOTE` |
| `HAS_REMOTE_NODE` | the module of the remote of the project, with its link marked `source`; needs `HAS_REMOTE` |

The ComBus Builder generates the list of the inputs of the board, so that the source manager and the checks of the mapper never rely on a hand-written list. The machine wires its sources in `src/machines/system/input/`, which also tells the dashboards which source drives.

---

## The Norm of the Analog Inputs

Every analog input lives in the **same domain of the bus**, whatever the device that gives it:

- it is centred on `CbusNeutral`, which is its safe value;
- one side of the neutral is `CbusSide`, half of the resolution of the bus (32768 for 16 bits);
- a **stick** fills both sides of the neutral, a **trigger** the positive side: at rest both are at the neutral, at full travel both are `CbusSide` away from it.

**The source brings its device to that domain**, never the chain: the backend scales the range of the device (`min` to `max`, and whether its rest is at the centre or at the minimum) to the domain of the bus. The resolution of the device does not count: a trigger of 4, 8 or 12 bits gives the same values on the bus (`test_m9b_...` in `test_remote_source`). A stick and a trigger are therefore interchangeable on an input: the processors of the machine type only decide what to do with it (for the brake, `abs` brakes on either side, `scale` stretches one side over the range of `BRAKE_BUS`).

The backend writes the raw value of the bus. Reading it as a **logical** value (zero at the neutral, negative below) is the job of the accessors, with the `zeroAt` of the channel: it moves the origin of the zero, never the span. The constants of the norm (`CbusMinVal`, `CbusNeutral`, `CbusSide`, `CbusMaxVal`, in `combus_res.h`) can be written by name in the configuration of a processor (`inMax: CbusSide`) and keep their derivation from the width of the bus.

---

## Decisions

* **The remote of the project is a source like the others.** Its link keeps everything a link between nodes has, but it no longer writes the bus by itself: its module does, like any other source. There is a single path for the commands, whatever brings them.
* **The inputs are `BOARD` channels.** Only `requires` lets them exist on the acquiring board alone, and a `BASE` channel cannot be conditional. Kept off the other boards, they stay out of the contract of the machine type, of the frames between boards, and of the memory of the other boards.
* **The checks run at boot, not at build time**: a refused table is logged and leaves its source refused, so that the cause can be read on the board.
* **A level that customizes a mapper rewrites the whole table**: no overlay, no merge. The table that applies is always one table, written in one place.
* **The reframer is stateless**: its output depends only on its input and its configuration. A ramp or an inertia belongs to the chains of the machine, which know its state.
* **At rest all at the same time, not one after the other.** An input that went through its rest and left it again is held again: only the inputs found together at rest prove that the driver has let go.
* **`safeAtInit` stays out of every contract**: it is a policy of the machine, not a shape of the frames. The remote never carries it.

Paths set aside, and why:

| Path | Set aside because |
|---|---|
| A virtual port: the controller produces real frames on the link of the remote | once the channels of the source are on the bus, the frame is only a detour, encoded then decoded on the same board |
| The inputs as `BASE` channels | a `BASE` channel cannot depend on a flag: the inputs would be on every node of the type, in its contract, in every frame between boards |
| The inputs as `SYSTEM` channels | a `SYSTEM` channel is shared with every board of the node, and a link between nodes cannot write it |
| `BOARD` inputs written by a link whose table grants the right | an exception in the rules of the layers; the mapper of the module gives the same result without it |
| Going through a coupler | a coupler links two machines: its channels are what they exchange, and the pairing and the trigger mean nothing for a controller |

---

## Open Points

* **The identity of the writes** (`layerOk()`): kept as it is, since it refuses nothing in a valid configuration (the code of the board writes as `BOARD`, the links only write their view or their table). Its removal waits in the [master of the work sites](<../../../../doc/WIP - Master.md>) (§4), after two steps: a check of the builder (the table of a link that is not a source never aims at a `BOARD` channel), and the scope of the link, instead of the identity, to tell a link to another node (`combus_frame.cpp`).
* **What the remote receives back**: today the link only carries what the remote sends. The feedback of a controller (rumble, light bar) would be output channels of its source, with their own mapper. To be seen with the firmware of the remote.
* **Changing a mapper while running**: when a change is allowed, who calls the door, and where the table is kept across reboots.

## Going Further

* [Linking nodes](../../../../doc/linking_nodes.md): the remote among the other nodes.
* [Remote](../../../remotes/README.md): the firmware of the remote.
