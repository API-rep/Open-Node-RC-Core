# ComBus Processors: The Rules

A processor is one small step of a chain. It takes a ComBus value, does one thing to it, and passes it on. It is reusable: put together with other processors, it builds a complex processing chain. Each step is configured in the YAML file of its chain, so you can set up a chain without opening the code of the machine.

How the chains run, read each other and replace each other: see [Processing Chains in Depth](chains.md). How to write a chain: see the [`.cbchain` syntax](../../../../../doc/configuration/cbchain_syntax.md). This page gives the contract of a processor and of a block.

---

## How a Processor Works

A processor is a function and a few simple structures:

```text
void cb_<name>_fn(CbProc* proc, int32_t& value, bool& claimed);
```

| It reads | Where |
|---|---|
| the pipeline value | `value` |
| a secondary input | `proc->inValue`, filled by the runner from `inCh` |
| its configuration | `proc->cfg`, or `proc->dynCfg` when set |
| its own memory | `proc->state` |
| the time | `cb_now_ms()` |

| It writes | Where |
|---|---|
| the pipeline value | `value` |
| the claim: the rest of the chain is skipped | `claimed` |
| a secondary output | `proc->outValue`, written by the runner to `outCh` |
| its own memory | `proc->state` |

It writes **nothing else**. It never reads the bus or the clock itself: the runner gives it its input, and `cb_time.h` gives it the time.

---

## Values in a Chain

The bus holds **16 bits, unsigned**. A chain computes in **32 bits, signed**, so a processor can work with negative values. The runner (`proc_chain.cpp`) converts the value at both ends. A processor never had to wory where the 16 bit logical neutral of the bus is. It work natively on a 32 bit signed value.

```text
 bus (16 bits, unsigned)          chain (32 bits, signed)              bus (16 bits, unsigned)

   input channel ──► read ──► value ──► processor ──► processor ──► write ──► output channel
                     │                                                │
                     centred channel: subtract CbusNeutral            centred channel: add CbusNeutral
                     other channel: as it is                          then hold the value in 0..CbusMaxVal
```

**Reading.** The `zeroAt` of a channel says where its zero is.

* A centred channel (`zeroAt: neutral`) is a stick, or a speed with a direction. It is read with 0 at the stick neutral, and the sign gives the direction.
* Any other channel (a brake level, an engine speed, a gear) is read as it is. Its zero is at the start of its range, and it is never negative.

| Centred channel on the bus | What the processor gets |
|---|---|
| 0 | -32767 (`-CbusNeutral`): full travel backwards |
| 32767 (`CbusNeutral`) | 0: at rest |
| 65535 (`CbusMaxVal`) | +32768 (`+CbusSide`): full travel forward |

**Computing.** In the chain, a value is a plain signed integer, with much more room than on the bus. A step can take an absolute value, double it or add two values without any overflow. Nothing is limited before the value is written. On a centred channel, 0 is rest and the sign is the direction: `value < 0` means backwards.

**Writing.** For a centred channel, the runner adds the neutral back. Then it **holds** the value inside the range of the bus: the value is never cut.

The secondary input (`inCh`, `inValue`) and the secondary output (`outCh`, `outValue`) are converted in the same way, each one by its own channel.

---

## Writing a Processor

All processors follow the same rules. This way, you can read, test and replace a chain without opening its steps.

### Its Declaration

The header holds the configuration structure, then the function with its declaration: a Doxygen comment that starts with `@cbproc`. The declaration names the function, its configuration and its state (`stateless` when it has none):

```cpp
struct CbScaleCfg {
	uint16_t inMax;          ///< Input range ceiling
	uint16_t outMax;         ///< Output range ceiling
	uint16_t outMin = 0u;    ///< Output at an input of 0
};

/**
 * @cbproc cb_scale_fn  cfg=CbScaleCfg  stateless
 */
void cb_scale_fn(CbProc* proc, int32_t& value, bool& claimed);
```

The **chain** lists the step and sets its configuration. A field with a default can be left out:

```yaml
steps:
  - rpm:                         # from the idle to the governor of the engine
      fn: cb_scale_fn
      cfg:
        inMax: CbusMaxVal
        outMin: 700
        outMax: 2100
```

The ComBus Builder reads the declaration and checks the chain: the function exists, each field set in `cfg` belongs to its configuration, and each field without a default is set.

### Its Values

- Take `value` as signed. On a centred channel, compare it with 0, never with `CbusNeutral`.
- If a processor expects a magnitude (a brake force, an engine speed), its contract says so, and it treats a negative value as 0.
- Never use an unsigned type (`uint16_t`, `uint32_t`) for `value`: -1 would become 65535, and "backwards" would turn into "full forward".

### The Rules

| # | Rule | In practice |
|---|---|---|
| 1 | The configuration is constant | `cfg` is a simple structure in flash: integers, booleans, enumerations, `std::optional`. Each field has a default, or the chain sets it. |
| 2 | `dynCfg` is the same configuration, in RAM | An optional copy of `cfg`, changed while the machine runs, and read when it is set. Only an editor (console, dashboard, remote) or the module that owns the processor writes it. |
| 3 | The state is private and starts at zero | `state` belongs to one line of one chain, and `{}` is a valid first state. Edges, memories and latches live here, never on the bus. |
| 4 | The time comes from `cb_now_ms()` | A time window is a flag and a start time, tested with `now - start < duration`. No absolute deadline, and no `0` as a marker. |
| 5 | A step is pure | It writes only what [How a Processor Works](#how-a-processor-works) lists. Processors that write into each other's state belong in a **block**. |
| 6 | A shared combus has only one producer | As for a `SYSTEM` channel: a second writer is refused. |
| 7 | The structures are at the top of the header | `Cfg` and `State` sit next to their function. The folder `include/struct/combus/processors/` is deprecated. |
| 8 | Each processor has its test | In `test_processors`: its output for a fixed input, and its behaviour when `millis()` goes back to zero. |

Rule 4 keeps a time window right when `millis()` goes back to zero, after 49.7 days. A test sets its own clock with `cb_time_set_source()`.

### The Steps

1. Write the header: the `Cfg` and `State` structures, then the function, with its contract in the Doxygen block.
2. Write the function in the `.cpp` file, following the rules above.
3. Add its test cases to `test/test_processors/test_processors.cpp`, and add the source file to the env `test_processors` in `platformio.ini`.
4. Check that a zero `State` is a valid first state, and that a time window still works when `millis()` goes back to zero.

---

## Processor, Block or Module

A processor is limited on purpose. It sees one value, at most one more input and one more output, and it knows nothing about the machine. This is why it is reusable, and most of a chain is made of such steps.

Some work needs more: reading several buses at once, or keeping a state machine across them. This work goes one level up, to a **block**: a brick written for one dedicated task. And when several chains must work together as a complex whole, their blocks and what they share form a **module**.

| | What it is | Written as | Examples |
|---|---|---|---|
| **processor** | a simple brick: a generic step that works in any chain, without knowing the machine | `cb_<name>_fn(proc, value, claimed)`, `@cbproc`, listed in `steps:` | `cb_abs_fn`, `cb_scale_fn`, `cb_max_of_two_fn` |
| **block** | a complex brick: the logic of one stage of a chain, made for one use. It has its own state, and its header declares the fields it reads and writes | `<name>_update(cfg, state, io)`, `@cbblock`, `block:` in the stage | `cb_rev_stick_brake_update`, `traction_update` |
| **module** | a function of the machine: its chains, with their channels, their blocks and the code they share | a folder of `core/system/modules/`, which a flag can turn on | `key`, `failsafe`, `traction` |

**The rule: a processor that would serve one precise task MUST be a block.** The chain is easier to read, the whole contract of the task sits in one header, and the processors stay generic, ready for any chain. If a block later proves useful elsewhere, it moves from the machine type to the core.

**What makes a module.** A module is a group of chains that cannot work apart. Together, they form a whole that is often complex, and modular. Its blocks are used by this module only (the traction: the engine needs the speed of the wheels, and the wheels need the gear and the engine speed). A flag can turn the module on or off, as with a `#define`.

What a module shares, how it serves many machines and what it holds: see [Modules](../../modules/README.md).

---

## Writing a Block

A block is a pure function on its `io` structure. The runner works in three steps:

1. it fills the read fields from the buses: the buses of the other chains as they were at the end of the previous loop, and the bus of its own chain as it is now;
2. it calls the block;
3. it writes the write fields to the buses.

A block never touches the bus or the clock itself (`cb_now_ms()` gives the time). Its state starts at zero, and each field is an `int32_t`. Its header holds its declaration: a Doxygen comment that starts with `@cbblock`. The declaration lists the **fields**, and no bus:

```text
/// @cbblock cb_rev_stick_brake_update  cfg=CbRevStickBrakeCfg  state=CbRevStickBrakeState  io=CbRevStickBrakeIo
/// @reads   stick  direction  pedal  speed
/// @writes  brake
```

The **chain** links each field to a bus. This way, the chain file shows what the block works on, and the same block works on any machine:

```yaml
processing:
  block: cb_rev_stick_brake_update
  reads:  { stick: THROTTLE_STICK, direction: DIRECTION_BUS, pedal: BRAKE_BUS, speed: TRACTION_BUS }
  writes: { brake: BRAKE_BUS }
  cfg: {}                               # the defaults: emergency at 90 % of the stick, the neutral required above 50 % of the top speed
```

**Where a block lives.**

* A block of a module: in its module (`core/system/modules/<module>/`).
* A block of the core that serves no module: in `processors/blocks/` (a template chain uses it).
* A block of a machine type: in `core/config/machines/<type>/blocks/`.

The ComBus Builder reads the declaration and checks the contract. Each field is linked once, and only once. One of the buses written is the `out` of the chain. Each bus has one author. Every block has its tests; for a block of `processors/blocks/`, they are in `test_processors`.

---

## Going Further

- [Processing Chains in Depth](chains.md): the stack, the snapshot, the replacement of a chain
- [Tests](../../../../test/README.md): the suite `test_processors` and how to run it
- [ComBus](../README.md): the channels the processors read and write
- [Modules](../../modules/README.md): the functions of a machine, made of chains and blocks
