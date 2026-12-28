# Modules

A module is a function of the machine, made of chains that work together: an ignition key, a failsafe, a simulated traction. It is written once, in the core. It serves every vehicle or machine that has this function.

---

## What Makes a Module

Processors and blocks are the bricks of a chain (see [Processor, Block or Module](../combus/processors/README.md#processor-block-or-module)). A module is one level up: a group of chains that cannot work apart. Together, they form a whole that is often complex, and modular. Its blocks are used by this module only. For example, in the traction, the engine needs the speed of the wheels, and the wheels need the gear and the engine speed: one chain cannot work without the other. A compile flag can turn the module on or off, as with a `#define`.

**What its blocks share.** The blocks of a module often need the same calculations. For example, in the traction module, the engine block computes the engine speed in a gear, and the wheels block computes the torque at that engine speed. Both read the same gear ratios. These calculations live in the module, in its own `.h` and `.cpp` (for the traction: `drivetrain.h`), like a private library that only its blocks use. The data they read (the engine, the gearbox) is a configuration: the profile of the machine (see below).

---

## One Module, Many Machines

**Its configuration changes, never its code.** The blocks of a module serve only this module. But the module itself is written for any vehicle or machine. A machine type picks a profile or a preset of the module, or sets its own configuration on top of a template. For the traction: `drivetrain: Drivetrain::VOLVO_A60H`, with the presets in `core/config/drivetrain/`.

**Its parts are optional.** Each optional part has its own flag, and a machine turns on only the parts it has (the traction: `HAS_SIM_CRUISE`, `HAS_SIM_SUBGEAR`). A part that is left out writes nothing. Its bus stays at its safe value, and the rest of the module reads it as "off".

**Its chains are protected.** When a machine must not rewire a chain of a module, the chain is `protected: chain`. A machine type then gives its own copy of the chain, to change the configuration only, never the steps (see [Processing Chains in Depth](../combus/processors/chains.md)).

---

## What a Module Holds

A module is a folder of `core/system/modules/`. It holds only the files it needs:

| File | What it gives |
|---|---|
| `.cb` | the ComBus channels of the module |
| `.cbchain` | its processing chains |
| `.h`, `.cpp` | its blocks, and the calculations they share |
| `README.md` | its behaviour: inputs, outputs, modes |

| Core Modules | What it does |
|---|---|
| [runlevel](runlevel/README.md) | decides, holds and applies the run level: idle, starting, running, turning off, asleep, shut down |
| [key](key/README.md) | the ignition key: turns the pulses of its button into a request to run |
| [failsafe](failsafe/README.md) | collects the faults, decides how serious they are, and tells the machine |
| [traction](traction/README.md) | the wheels, the engine and its gearbox, the cruise control, the sub-gears |
| [light](light/README.md) | the commands of the lights: the switch and the beams, the beacon, the work lights |

The sound will be a module too, with its own task.

---

## Going Further

- [ComBus Processors](../combus/processors/README.md): the bricks, processors and blocks
- [Processing Chains](../../../../doc/processing_chains.md): the concept
- [Board Architecture](../../../../doc/board_architecture.md): the flags of a board
