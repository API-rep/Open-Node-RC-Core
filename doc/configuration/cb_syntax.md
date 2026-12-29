# The `.cb` File — Writing ComBus Channels

A `.cb` file declares ComBus channels. It is a small YAML file read at build time by the [ComBus Builder](../../scripts/combus_builder/README.md) to generate the node firmware.

This page tells you how to write one. How the builder works inside is described in its own README.

---

## An Example

```yaml
channels:
  - id: VBAT_FAIL                          # the name of the channel, unique in the project
    infoName: "VBAT failsafe contributor"  # a readable label, for the logs and the dashboard
    type: digital                          # analog (a value) or digital (true / false)
    scope: SYSTEM                          # how far it goes: BASE, SYSTEM or BOARD
    theme: failsafe                        # its functional group
    boardDirection: uplink_or              # this board produces it (see below)
    value: fault                           # its safe value
    requires: [HAS_FAILSAFE, HAS_FAILSAFE_VBAT]   # it only exists with these build flags
```

A file can declare several channels, one after the other under `channels:`.

---

## Where to Put It

Anywhere under `src/`, next to what it describes: a core module, the profile of a machine type (`core/config/machines/<type>/`), a coupler (`core/config/couplers/<name>/`). The builder finds it on its own.

* The files of a machine type are only read when the firmware is built for that type (`-D MACHINE_TYPE_<TYPE>`).
* The files of a coupler are only read when the node declares that coupler.

---

## The Fields

| Field | Required | What to write |
|---|---|---|
| `id` | yes | the name of the channel, in capitals: `STEERING_BUS`, `KEY_BTN`. Unique in the whole project |
| `infoName` | yes | a short readable label |
| `type` | yes | `analog` (0 to 65535) or `digital` (true / false) |
| `scope` | yes | `BASE`, `SYSTEM` or `BOARD` (see below) |
| `theme` | yes | one of `core`, `failsafe`, `vbat`, `light`, `input`, `sim`, `coupler`, `remote`, `source` |
| `boardDirection` | yes, on a `SYSTEM` channel | which board produces it and which receive it (see below) |
| `nodeDirection` | in the `.coupler`, for each model it picks | what the coupler carries, seen from the socket (see below) |
| `value` | yes | the safe value (see below) |
| `requires` | no | build flags without which the channel does not exist |
| `zeroAt` | no | analog only: where the logical zero sits (see below) |
| `candidate` | no | `true` for a `BASE` channel on trial (see below) |
| `safeAtInit` | no | an input of the machine type only: `false` if it may stay held when a driver takes the machine (see below) |

### `scope`

* `BASE`: the profile of the machine type, common to all its machines. It is **a model of the catalogue**, never written in a machine's own `.cb` (see below);
* `SYSTEM`: shared by the boards of the node;
* `BOARD`: private to one board.

### The Catalogue of `BASE` Models

A `BASE` channel is written **once**, in the catalogue `src/core/config/combus/channels/`, as a **model**: name, type, safe value, `zeroAt`, theme and label, and nothing else (no `requires`, no `candidate`, no direction: they belong to the use). The channels a machine type uses are **picked**, not redefined:

```yaml
# machines/dumper_truck/dumper_truck.mtype
base:
  - BRAKE_BUS
  - TRACTION_BUS
```

A coupler picks its models in `<name>/<name>.coupler`, with the direction it carries, seen from the socket:

```yaml
# couplers/test_coupler/test_coupler.coupler
base:
  - { id: TEST_BRAKE_BUS, nodeDirection: uplink }
```

A choice redefines nothing of the model: the same name has the same type and safe value everywhere, on the machine and on the coupler. A `.cb` written outside the catalogue cannot declare a `BASE` channel, except a channel on trial (`candidate: true`), which becomes a model once validated. The `BASE` of a node is the models its `.mtype` picks, plus those of the couplers the node declares.

### Packs

A **pack** is a group of models, taken or left whole. One pack per file, in `src/core/config/combus/sets/`, and the name of the file is the name of the pack:

```yaml
# core/config/combus/sets/light_13pin.cbset
infoName: "Lights, 13-pin base"
nodeDirection: uplink          # its direction on a coupler, when the coupler gives none

channels:
  - LIGHTS_BUS
  - INDICATOR_LEFT_BUS
  - BRAKE_BUS
```

A machine type or a coupler takes a pack with `set:`, in its `base:` section:

```yaml
# machines/dumper_truck/dumper_truck.mtype
base:
  - BRAKE_BUS
  - set: light_core
  - set: light_13pin
  - set: light_truck
```

**A type with lights always takes `light_core`**: it holds `LIGHT_OFF`, which every light module reads. A coupler that carries lights takes it too.

* The pack is unfolded at its place, in the order of its file.
* A model named directly and by a pack is **one channel**: it keeps its first place. Here `BRAKE_BUS` stays where the type wrote it.
* A pack redefines nothing of its models. It only names them.
* On a coupler, the pack gives its `nodeDirection`; the coupler may write its own (`- set: light_13pin` and `nodeDirection: downlink` on the next line).

### The Directions

A channel writes the direction that fits its `scope`, and no other:

* a `SYSTEM` channel writes `boardDirection`: which way it travels between the boards of the node, seen from the board that declares it: `uplink`, `downlink`, `both`, `none`, `both_or` for an alarm every board may raise;
* a channel of a **coupler** gets its `nodeDirection` where the coupler picks it, in its `.coupler`: the same words, seen from the **socket**, the machine that carries;
* the `BASE` of a **machine type** writes no direction: the whole `BASE` is broadcast from the main board to the extension boards of the node, and what leaves the node goes through a coupler;
* a `BOARD` channel writes none: it stays on its board.

See [Channel Directions](../../src/core/system/combus/channel_directions.md) to choose one.

### `value`: the Safe Value

The value of the channel when nobody writes it, and the one it takes back when its source is lost:

* analog: its **logical zero**, set by `zeroAt`:
  * a centred channel (`zeroAt: neutral`: a stick, a speed, a direction) declares `CbusNeutral`;
  * any other channel (`zeroAt: start`, the default: a brake, an engine speed, a gear, a run level) declares 0. Write it as a number, as `CbusMinVal`, or as an enumeration value equal to 0 (`RunLevel::IDLE`);
  * any other value breaks the build;
* digital: `low`: every function and processor is written so that low (off) is its safe state;
* an alarm of the `failsafe` theme: `fault` (true, so that a missing value means a fault).

### `requires`

A list of build flags, **all required**: `requires: [HAS_FAILSAFE, HAS_FAILSAFE_VBAT]`. Without them, the channel is not generated, and the build log says so. Not allowed on a `BASE` channel: the channels of a machine type are fixed.

### `zeroAt`

Analog only: fixes the logical zero of the value. `start` (the default) puts it at 0; `neutral` puts it at `CbusNeutral`, so that the value read by the application can be negative (a stick, a speed, a steering position). The safe value is this zero (see `value`). `zeroAt` does not change how the value is stored (raw, 16 bits) or sent: the accessors and the chains convert it, and the transport stays raw.

### `candidate`

`candidate: true` marks a `BASE` channel on trial: it travels only between nodes that both have it, and the others keep working without it. Write its final name; the builder adds `_NEXT` until it is promoted.

### `safeAtInit`

Only on an input of the machine type (a `BOARD` channel under `requires: [HAS_REMOTE]`): `true` (the default) or `false`. A command source drives, and the key starts the machine, only once every input at `true` is at its safe value: a stick held never reaches the machine. Write `false` on an input that may stay held without danger, such as a light switch, or the key itself. See the [command sources](../../src/core/system/input/README.md).

---

## When the Build Fails

| The build says | What to do |
|---|---|
| ``no `value:` `` | add `value:`, the safe value of the channel |
| `its safe value is its logical zero` | an analog channel declares its logical zero: `CbusNeutral` with `zeroAt: neutral`, 0 otherwise. A centred channel at `CbusNeutral` must write `zeroAt: neutral` |
| `` `value: high` is refused `` | a true safe value is for an alarm: use `fault` in the `failsafe` theme, or `low` |
| `` `theme` must be one of ... `` | use a theme of the list, or ask for a new one in the builder |
| `channel id 'X' is defined in two files` | an `id` is unique: rename one, or remove the duplicate |
| `channel BASE 'X' declares requires=...` | remove `requires`, or move the channel to `SYSTEM` or `BOARD` |
| `` channel 'X' is BASE: a BASE channel is a model of the catalogue `` | move the definition to `core/config/combus/channels/` and pick it in the `.mtype`, or mark a channel on trial `candidate: true` |
| `` model 'X' is not in the catalogue `` | write the model in `core/config/combus/channels/`, or fix the name in the `base:` section |
| `` a choice redefines nothing of it `` | in `base:`, name the model only: its fields are the model's |
| `` pack 'X' does not exist `` | write `core/config/combus/sets/X.cbset`, or fix the name after `set:` |
| `` one pack per file `` | split the file: one pack per `.cbset`, named by its file (no `sets:`, no `id:`) |
| `` comes twice with other parameters `` | a model named directly and by a pack, with two directions: write the same one, or keep only one choice |
| a conflict between two `uplink` | only one board produces a channel: the others declare `downlink`, or nothing |
| `` `direction` is removed `` | write `boardDirection` (a `SYSTEM` channel) or `nodeDirection` (a channel of a coupler); a `BOARD` channel and the `BASE` of a machine type write none |
| `` `downlink_pt` is removed `` | in a coupler, a value the machine computes and sends to the plug is `nodeDirection: uplink`; the `BASE` is broadcast in the node without any word |
| `` `nodeDirection` is for the channels of a coupler `` | remove it from the `BASE` of the machine type: the coupler says what travels |
| `` `safeAtInit` is for an input of the machine type only `` | remove the field, or declare the channel `BOARD` with `requires: [HAS_REMOTE]` |
| `unknown field(s)` | a typo in a field name |

---

## Going Further

* [ComBus](../combus.md): what the ComBus is.
* [Channel Directions](../../src/core/system/combus/channel_directions.md): choosing a direction.
* [The catalogue](../../src/core/config/combus/channels/README.md): the `BASE` models, how they are picked, real `.cb` files to start from.
* [Machine families](../../src/core/config/machines/README.md): the files of a machine type, its `.mtype`.
* [ComBus Builder in depth](../../scripts/combus_builder/README.md): how the files are found and read, the diffusion between boards, the fingerprints, the generated files.
