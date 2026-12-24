# Processing Chains in Depth

A chain is written in a few lines of YAML ([`.cbchain` syntax](../../../../../doc/configuration/cbchain_syntax.md)). This page is about what happens to those lines on the board: when each part of a chain runs, what it sees of the other chains, who may write a bus, and how a chain written closer to the machine replaces a more generic one. These rules are checked by the ComBus Builder at build time: a set of chains that breaks one does not build.

---

## One Subsystem, One Chain

A chain is a **subsystem** of the machine: the steering, the brake, the traction, the horn. It has one input (`in`) and one output (`out`), its **bus**: the value the rest of the machine obeys. Everything that subsystem computes is in its file, and nowhere else.

A chain has up to three **stages**:

- the **body** runs at every level: it is the whole chain at the `minimal` level;
- **`processing`** runs at the `sim` level: the advanced treatment of a command, such as the brake of a reversal;
- **`simulation`** runs at the `sim` level, last: the behaviour of a real machine, such as the inertia of the wheels.

The three stages work on **the same bus**, one after the other. The body writes the `out` of the chain; `processing` and `simulation`, when they run, take that value, transform it and write it back on the same bus. The traction of the dumper, at the `sim` level:

```text
THROTTLE_STICK ──► body ──► TRACTION_BUS ──► simulation ──► TRACTION_BUS
                            the stick, signed               the speed the wheels take
```

The value the body writes is only a step inside the chain: the simulation takes it from there. Seen from outside the chain, `TRACTION_BUS` holds one value only, the final one: the speed of the wheels. The motors read it after the whole stack; another chain reads it in the snapshot (see below), one loop later.

The two levels use the same file:

- at the `minimal` level, only the body runs: its value is the final one, and the stick drives the wheels directly;
- at the `sim` level, the body runs, then the simulation: the final value is the speed of the wheels.

A subsystem is therefore written once, whatever the level.

---

## The Stack of Each Loop

At every loop, the machine runs the same stack, always in this order:

| Step | What runs | Level |
|---|---|---|
| the system | the links, the command sources (`*_STICK`, `*_BTN`), the battery, the failsafe | every level |
| the snapshot | a copy of every value of the bus | every level |
| the body | the body of every chain, then the blocks of the body | every level |
| `processing` | the `processing` sections, then their blocks | `sim` only |
| `simulation` | the `simulation` sections, then their blocks | `sim` only |
| after the stack | the motors, the lights, the link, the dashboard: they read the result | |

The first two steps are not chains: they prepare what the chains read. The system is C++ code of the core, which writes the inputs of this loop on the bus; the snapshot then copies the whole bus, inputs included. Only the body, `processing` and `simulation` run chains.

The **level** is chosen by a switch, `SIM_ENABLE_CTRL`, written by a chain of the machine (a button of the remote). The machine starts at `minimal`. A machine that defines its own `sim` sections uses them; otherwise those of its type run.

Inside a stage, the order of the chains is the order of their names: it is arbitrary on purpose. The rules below make it irrelevant.

---

## Who Writes, Who Reads

**One writer, several readers. Two chains never write the same bus.** Every bus has a single writer; but any chain may read it, and so may the code that uses the result (the motors, the lights, the link, the dashboard).

Inside a chain, three kinds of parts read and write:

- **The chain** starts from its `in` and ends on its `out`. The `out` is required: it is the bus the chain exists for. The `in` is optional (`in: none`): when there is one, it is an input, or the chain's own bus as the previous loop left it.
- **The steps** (processors) take the value of the chain from the `in`, and pass it from one to the next along the thread. Each may also have its own levers, both optional: a secondary input (`in`) and a side output (`out`).
- **A block** is an advanced processor, made for one use: it reads several buses (`reads:`) and writes several (`writes:`), the `out` of the chain among them.

A block is worth writing when a task needs more than the value of the chain and one lever: several inputs at once, several outputs, a memory of its own. A processor stays a generic primitive, usable in any chain; logic made for one subsystem (the brake of a reversal, the inertia of the wheels) is a block.


```text
                                   its in bus
                       (an input, or the chain's own bus)
                                       │
                     ┌─ chain ─────────┼───────────────────────┐
                     │                 ▼ value                 │
                     │     ┌─ step ─────────────────────┐      │
another chain's  ════╪════►│ in                     out │──────┼──► a side bus
bus (snapshot)       │     └───────────┬────────────────┘      │
                     │                 ▼ value                 │
                     │     ┌─ block ────────────────────┐      │
another chain's  ════╪════►│ reads               writes │──────┼──► a side bus
bus (snapshot)       │     └───────────┬────────────────┘      │
                     │                 ▼ value                 │
                     └─────────────────┼───────────────────────┘
                                       ▼
                                  its out bus

──  read live: the thread of the chain (its in, its out, its side buses)
══  read in the snapshot, one loop late
```

**The snapshot.** The chains of a stage run one after the other, in an arbitrary order. A chain that read the bus of another one directly would get the value of this loop or of the previous one, depending on whether the other chain had already run. So at the start of every loop, once the system has written the inputs, the runner copies the whole bus: the **snapshot**.

- **Who reads it:** (une chaine aussi) a step through its `in`, a block through its `reads:`, whenever the bus is not part of the thread of their chain. The thread is always read live.
- **What a write does:** a chain writes its `out` and its side buses on the bus itself, never in the snapshot, which stays as it was taken for the whole loop. The other chains see the new value in the next snapshot, one loop later; the motors, which read the bus after the stack, see it in this loop.

So two chains talk to each other with **one loop of delay**, and the order in which they run never changes what they read. The price is assumed: a loop (about 20 ms) for each link of a series of chains, as for any feedback loop. The brake reads the direction the traction wrote, the traction reads the brake the brake chain wrote: neither has to run first.

Another solution was rejected: **fixing the order of the chains**, so that a chain always runs after those it reads. Every new chain would have to find its place, a hard rule to keep.

---

## Replacing a Chain

The same chain may be written at several places, from the most generic to the closest to the machine: a module of the core, the core, the machine type, the machine. The replacement goes **stage by stage**: for each stage of a chain, the file closest to the machine wins. A file of the machine may hold its `simulation` section only: it replaces the one of the type and keeps the body of the type. A section the type does not have is added.

A replacement keeps the contract of what it replaces:

- the same `in` and the same `out`;
- at least the same side buses, for each section it replaces;
- the same chain written twice at the same place is refused.

**A file ignored by a board replaces nothing.** A chain file with a `requires` is ignored on a board that lacks one of its flags, as if it were not written. Example: a machine writes its own steering, with `requires: [HAS_X]`.

- On a board with `HAS_X`: the steering of the machine runs.
- On a board without `HAS_X`: the file of the machine is ignored, and the steering of the type runs.

### Protection

With `protected:`, a chain can lock itself. The key says what a machine or a type may change when it writes the same chain again:

- `none` (the default): nothing protected;
- `chain`: chain protected, config editable; 
- `config`: config protected, chain editable;
- `full`: everything protected.

**A protection cannot be removed by a copy.** If a type copies a protected chain of the core without `protected:`, the machine is still bound by the protection of the core.

The chains of the core that carry the safety, the run level and the key, are `protected: chain`. A machine only tunes their configuration (a sleep delay, the long press of its key), never their steps.

---

## A Chain or a Block

A section holds **steps** (processors, generic primitives) or a **block** (logic written for one use, with its own state). The choice and the contract of a block are in [ComBus Processors](README.md#processor-block-or-module). Seen from the stack, a block is a section like the others: it reads its own thread live and the other buses in the snapshot, and writes the buses it declares.

---

## Going Further

- [`.cbchain` syntax](../../../../../doc/configuration/cbchain_syntax.md): writing a chain
- [Processing Chains](../../../../../doc/processing_chains.md): the concept
- [ComBus Processors](README.md): the processors, the blocks, the values in a chain
- [Run level module](../../modules/runlevel/README.md) and [Key module](../../modules/key/README.md): the protected chains of the core
- [Traction module](../../modules/traction/README.md): protected chains that a machine type copies to set their configuration
- [ComBus Builder](../../../../../scripts/combus_builder/README.md): where the rules are checked
