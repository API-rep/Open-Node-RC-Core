# The `.cbchain` File — Writing ComBus Processing Chains

A `.cbchain` file declares one processing chain: what a subsystem of the machine (the steering, the brake, the traction) does with its command before it reaches the bus the machine obeys. It is a small YAML file, read at build time by the [ComBus Builder](../../scripts/combus_builder/README.md), which generates the chain in C++.

This page tells you how to write one. How the chains run, read each other and replace each other is described in [Processing Chains in Depth](../../src/core/system/combus/processors/chains.md).

---

## An Example

```yaml
chain: brake                     # the name of the chain: one subsystem
in:  BRAKE_STICK                 # where it starts
out: BRAKE_BUS                   # what it writes
requires: [HAS_INPUT_PROC, HAS_REMOTE]

steps:                           # the body: runs at every level

  - abs:                         # a movement on either side brakes as much
      fn: cb_abs_fn

  - scale:                       # one side over the range of BRAKE_BUS
      fn: cb_scale_fn
      cfg:
        inMax: CbusSide
        outMax: CbusMaxVal

processing:                      # runs at the `sim` level only
  requires: [HAS_SIM_PROC]
  block: cb_rev_stick_brake_update
  reads:
    stick: THROTTLE_STICK
    direction: DIRECTION_BUS
    pedal: BRAKE_BUS
  writes:
    brake: BRAKE_BUS
  cfg: {}                        # the defaults of the block
```

One file holds one chain, named after it: `brake.cbchain`.

---

## Where to Put It

A chain is written where it belongs, from the most generic place to the closest to the machine:

* a module of the core: `core/system/modules/<module>/` (the run level, the key);
* the core (every node): `core/config/combus/chains/`;
* a machine type: `core/config/machines/<type>/chains/`;
* a specific machine: `machines/config/machines/<machine>/chains/`.

The same chain written again closer to the machine replaces the more generic one, stage by stage, within what its `protected:` allows (see below). Anywhere else, the build refuses the file.

The files of a type are read only by a build of that type (`-D MACHINE_TYPE_DUMPER_TRUCK`), those of a machine only by a build of that machine: `-D MACHINE_` and the name of its folder in capitals (`volvo_A60H_bruder`: `-D MACHINE_VOLVO_A60H_BRUDER`).

---

## The Keys of a Chain

| Key | Required | What to write |
|---|---|---|
| `chain` | yes | the name, in lower case: `brake`, `sim_switch` |
| `in` | yes | the channel the chain starts from, or `none` for a chain without a seed: the value starts from 0 and the first step sets it |
| `out` | yes | the channel the chain writes. Never `none` |
| `requires` | no | build flags without which the chain does not exist |
| `protected` | no | what a chain written closer to the machine may change (see below) |
| `steps`, `block` | no | the body of the chain, at the top of the file (see below) |
| `body: none` | no | a chain without a body: it only runs at the `sim` level |
| `processing`, `simulation` | no | the sections that run at the `sim` level only |
| `channels` | no | `BOARD` channels private to the chain, written as in a [`.cb`](cb_syntax.md) |

A chain has at least one stage: a body, a `processing` or a `simulation`.

### The Body and the Sections

The **body** is written at the top of the file, without a key: it runs at every level, so it is the whole chain at the `minimal` level. A body without `steps` nor `block` copies `in` to `out`.

The **sections** `processing` and `simulation` run at the `sim` level only, after the body, in that order. Each holds `steps` or a `block`, and may add its own `requires`. A section written with nothing (`processing:`) is a copy.

A subsystem that only makes sense in simulation (an automatic gearbox) writes `body: none`: at the `minimal` level, its bus stays at its safe value.

### A Step

A step is named by its key; its fields are indented under it:

```yaml
steps:
  - sign:                        # the name of the step, unique in the chain
      fn: cb_sign_fn             # the processor
      out: DIRECTION_BUS         # a side output (optional)
      requires: [HAS_IGNIT_KEY]  # flags of its own (optional)
      cfg:                       # its configuration, when the processor has one
        level: RunLevel::SHUTDOWN
```

| Field | Required | What to write |
|---|---|---|
| `fn` | yes | a processor of the core, by the name of its function |
| `cfg` | when the processor has a configuration | its fields, by their name in the C++ structure; `cfg: {}` keeps every default |
| `in` | no | a secondary input: a channel the processor reads besides the value of the chain |
| `out` | no | a side output: a channel the processor writes besides the value of the chain |
| `requires` | no | build flags of the step only; without them, the step is left out |

The form with a `name:` field (`- { name: sign, fn: cb_sign_fn }`) is still read.

### A Block

A section may be held by a **block** instead of steps: logic written in C++ for one use, with its own state. The block names its fields; the chain binds each field to a bus:

```yaml
simulation:
  block: traction_update
  reads:
    demand: TRACTION_BUS
    brake: BRAKE_BUS
  writes:
    wheels: TRACTION_BUS
    direction: DIRECTION_BUS
  cfg:
    massPct: 100
```

Every field of the block is bound once, and one of the buses written is the `out` of the chain. The fields are listed in the header of the block (`@reads`, `@writes`).

### The Values of a Configuration

| A field of type | Write |
|---|---|
| integer | a number, or a constant of the bus: `CbusMinVal`, `CbusNeutral`, `CbusSide`, `CbusMaxVal` |
| boolean | `true` or `false` |
| enumeration | its value, with the name of the enumeration: `RunLevel::IDLE` |
| `std::optional` | a value, or `null` for none |

An integer field may also take the value of an enumeration (`to: RunLevel::SLEEPING`): the name is checked and kept in the generated code, never its number. A field with a default may be left out; a field without one must be written.

### `requires`

A list of build flags, **all required**, at three levels, each one adding its flags to those above it:

* on the **chain**: without them, the chain does not exist at all;
* on a **section**: without them, that section is left out, the rest of the chain runs;
* on a **step**: without them, that step is left out, the rest of its section runs.

A step can only narrow: a step whose own flags are all defined still does not run if its chain or its section is left out.

```yaml
chain: runlevel
requires: [HAS_INPUT_PROC, HAS_RUNLEVEL_MANAGER]   # the whole chain

steps:
  - power_sw:                    # only on a machine that can cut its power
      fn: cb_runlevel_flag_fn
      out: POWER_SW
      requires: [HAS_POWER_SWITCH]
```

**A channel follows the same rule.** `POWER_SW` itself only exists with `HAS_POWER_SWITCH`. So the step that writes it must carry that flag too (or its section, or its chain): otherwise, on a board without the flag, the step would name a channel that does not exist. The build refuses it, and names the flag to add.

### `protected`

What the chain locks, when a type or a machine writes it again:

| Value | Locked | Still editable |
|---|---|---|
| `none` (the default) | nothing | everything |
| `chain` | the chain: its steps, its block, its stages | the configurations |
| `config` | the configurations of the steps it keeps | the chain |
| `full` | everything: the chain cannot be replaced | nothing |

The run-level and key chains of the core are `protected: chain`: a machine tunes them in a file of its own, for instance the long press of its key:

```yaml
# machines/config/machines/volvo_A60H_bruder/chains/key.cbchain
chain: key
in:  KEY_ACTIVE
out: KEY_ACTIVE
requires: [HAS_INPUT_PROC, HAS_RUNLEVEL_MANAGER, HAS_IGNIT_KEY, HAS_REMOTE]

block: cb_key_update
reads:
  button: KEY_BTN
  level: RUNLEVEL
  atRest: INPUTS_SAFE_INIT
writes:
  active: KEY_ACTIVE
cfg:
  longPressMs: 3000
```

---

## When the Build Fails

| The build says | What to do |
|---|---|
| `a chain lives in core/system/modules/, …` | move the file to one of the places above |
| `` `out: none` is refused `` | a chain writes its `out`: only `in` may be `none` |
| `the step name 'x' is used twice` | a step name is unique in the whole chain, sections included |
| `step 'x': the name is the key of the step, not a field` | write the name as the key, or use the form with `name:`, not both |
| `a section has steps or a block, not both` | keep one of them |
| `'x' has a configuration (…): write its cfg` | add `cfg:`, or `cfg: {}` for the defaults |
| `'x' is not a value of …` | write the enumeration with its name: `RunLevel::IDLE` |
| `bind … in reads:` | every field of the block is bound to a bus |
| `X is written by the chains 'a' and 'b'` | a bus has one author: combine the two in one chain |
| `` `in: X` is a bus the chain 'a' writes `` | a chain starts from an input or its own bus; read the other bus in a step or a block |
| `replaces … but does not write X` | a replacement writes at least the side buses of the section it replaces |
| `replaces … with another in/out` | a replacement keeps the `in` and the `out` |
| `` which is `protected: …` `` | change only what the protection allows, see above |
| `names X, which exists only with …` | give the chain, the section or the step the same `requires` |

---

## Going Further

* [Processing Chains](../processing_chains.md): what a chain is, the levels, the stack.
* [Processing Chains in Depth](../../src/core/system/combus/processors/chains.md): how the chains run, read each other and replace each other.
* [ComBus Processors](../../src/core/system/combus/processors/README.md): the processors, the blocks, the values in a chain.
* [The `.cb` file](cb_syntax.md): writing the channels a chain reads and writes.
* [ComBus Builder in depth](../../scripts/combus_builder/README.md): how the files are found, checked and generated.
