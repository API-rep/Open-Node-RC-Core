# Machine Families

A machine family describes a category of vehicle, such as a dumper truck or an excavator. Every machine of the family shares it: its ComBus channels, the couplers it supports, the inputs a driver acts on and the default tables of the command sources, its presets of motion, light and sound. A family is what the code calls a machine type (`MACHINE_TYPE_*`).

A family is a definition, not code that runs. The core does the work (its processors and modules), and a machine instance (`src/machines/config/machines/`) picks a family and the hardware it runs on. So the same family serves every machine of its category, and the nodes that talk to it (its remote, a trailer) rely on the same channels.

---

## 1. What This Directory Contains

Each subdirectory represents a **machine family** — a reusable vehicle template.

```text
machines/
├── machine_type.h             ← Dispatcher: MACHINE_TYPE_* → <family>_config.h
├── combus_types.h             ← Entry point for core code needing the ComBus IDs
├── dumper_truck/              ← One machine family
│   ├── dumper_truck.mtype     ← The couplers the family supports, and the BASE models it picks
│   ├── combus/*.cb            ← Its other ComBus channels (inputs: BOARD)
│   ├── processors/*.cb        ← Channels its processing chains produce (SYSTEM); none for now (KEY_ACTIVE belongs to the run-level module)
│   ├── inputs/
│   │   ├── input.cb           ← Inputs of the type (*_STICK, *_BTN: BOARD, HAS_REMOTE)
│   │   └── ps4_map.*          ← Mapper of the PS4 source: its channels → the inputs
│   ├── light/                 ← Light channels (light.cb) and presets
│   ├── motion/                ← Drive-train and actuator config
│   ├── sound/                 ← Sound presets (see the roadmap, Machine / Sound convergence)
│   └── dumper_truck_config.h  ← Family umbrella
├── excavator/                 ← Stub (config skeleton + sound, not dispatched yet)
├── loader/                    ← Stub (config skeleton + sound, not dispatched yet)
└── test_*/                    ← Fictitious families of the tests (.cb and .mtype only)
```

A machine family is **not** a single vehicle instance. It is a reusable configuration pattern that can be instantiated on any compatible hardware platform. Vehicle instances (for example the Volvo A60H Bruder) live under `src/machines/config/machines/`.

---

## 2. How a Family Is Selected

Selection happens in two stages:

```text
-D MACHINE_VOLVO_A60H_BRUDER            (platformio.ini)
-D MACHINE_TYPE_DUMPER_TRUCK             (platformio.ini, same block)
  └─► machines.h                          (src/machines/config/machines/)
        └─► volvo_A60H_bruder.h           vehicle instance configuration
              └─► machine_type.h          (this directory)
                    └─► dumper_truck/dumper_truck_config.h
```

- `-D MACHINE_*` picks the vehicle instance.
- `-D MACHINE_TYPE_*` gives the class it belongs to. Both flags are set together in `platformio.ini` (`[volvo_A60H_id]`), because the ComBus builder reads `MACHINE_TYPE_*` from the build flags to filter the `.cb` files.
- `machine_type.h` dispatches on `MACHINE_TYPE_*` and pulls the matching `<family>_config.h`. Consumers include `machine_type.h` only, never a per-family path.

---

## 3. ComBus Definitions

The ComBus channels of a family are declared in `.cb` files, not in C++. The **ComBus Builder** (`scripts/combus_builder/`) reads them at build time and GENERATES the C++ headers and sources under `<build_dir>/combus_generated/`. The SCons hook adds that folder to the include path, so the code includes the generated files directly:

```cpp
#include <combus.h>              // channel arrays, `comBus`, all enums (generated)
#include <combus_ids.h>          // channel ID enums only (generated)
#include <combus_base_ids.h>     // BASE view enums only (generated)
```

For core code that only needs the ID enums, include `core/config/machines/combus_types.h` (it includes `<combus_ids.h>`).

The `BASE` of a family is the standard profile of the machine type, common to all its machines. It is **picked, not written**: each channel is a model of the [catalogue](../combus/channels/README.md) (`core/config/combus/channels/`), and the family lists the ones it uses in the `base:` section of its `.mtype`. Its own `.cb` files hold the rest: its inputs are `BOARD` channels under `requires: [HAS_REMOTE]`, on the board that acquires the commands only; the channels its processing chains produce (`processors/`), `SYSTEM`, shared by the boards of the node. See `doc/configuration/cb_syntax.md` for the syntax and `scripts/combus_builder/README.md` for the generator.

---

## 4. Adding a New Machine Family

### Step 1 — Create the Family Directory

```text
src/core/config/machines/<family_name>/
```

### Step 2 — Declare the ComBus Contract

Pick the `BASE` channels of the family in the `base:` section of `<family_name>/<family_name>.mtype`, from the [catalogue](../combus/channels/README.md) (a channel the catalogue lacks is a new model, written once there, see `doc/configuration/cb_syntax.md`). Its other channels (inputs, computed states) are `.cb` files of the family, which the builder discovers on its own.

**A family with lights takes the pack `light_core`** (`- set: light_core`), beside the packs of its norm (`light_13pin`, a private pack such as `light_truck`). It holds `LIGHT_OFF`, the enable that every light module reads. Without it, a board with lamps (`HAS_LIGHT_MODULE`) does not build. See the [light module](../../system/modules/light/README.md).

### Step 3 — Create the Family Umbrella

```text
<family_name>/<family_name>_config.h
```

Guard it with `#if defined(MACHINE_TYPE_<FAMILY>)` and include the sub-modules of the family (motion, inputs, light, sound).

### Step 4 — Add a Branch to `machine_type.h`

```cpp
#elif defined(MACHINE_TYPE_MY_NEW_MACHINE)
  #include <core/config/machines/my_new_machine/my_new_machine_config.h>
```

### Step 5 — Create a Vehicle Instance

Under `src/machines/config/machines/<instance>/`: an instance header that defines `MACHINE_TYPE_<FAMILY>`, and a branch for it in `machines.h`. Then add the `MACHINE_*` build flag in `platformio.ini`.

Also declare the new type in the builder's `MACHINE_TYPE_FLAGS` (`scripts/combus_builder/machine_type.py`) so channels under the family folder are filtered by machine type. If the family supports couplers, list them in `<family_name>/<family_name>.mtype`; without the file, it supports none.

---

## 5. Configuration Domains

### ComBus

Reference communication layout for the machine family: channel identifiers, types, directions, expected data flow. All compatible vehicles within the same family share the same reference ComBus structure.

### Motion

Motion-related configuration: drive train descriptors, steering models, transmission presets, actuator configuration, simulation parameters.

### Input Mapping

The inputs of the type (`inputs/input.cb`) and the default table of each command source (`inputs/ps4_map.cpp` for the PS4): from the channels of the source to the inputs. An instance may replace a table whole. These mappings define how commands enter the system while remaining independent from the execution logic. See the [command sources](../../system/input/README.md).

### Light

Light channels and presets of the family. The `BASE` light channels come from the packs of the catalogue (`core/config/combus/sets/`): always `light_core`, then the packs of the norm of the family.

### Sound

Optional sound-related definitions (engine sound profile of the family). They are included only when `SOUND_ENABLED` is defined, which no environment does yet. The former `SOUND_NODE` guard was removed on 2026-10-18 together with the stand-alone sound environment. The integration of these resources belongs to the "Machine / Sound convergence" work in `doc/roadmap.md`.

---

## 6. Build Environment Reference

```ini
[volvo_A60H_id]
build_flags =
    -D IS_MACHINE
    -D MACHINE_VOLVO_A60H_BRUDER
    -D MACHINE_TYPE_DUMPER_TRUCK
```

(`[volvo_A60H_id]` is a shared section, referenced as `${volvo_A60H_id.build_flags}` by the Volvo environments.)

`MACHINE_*` selects the machine instance; `MACHINE_TYPE_*` its family, read by the ComBus Builder (machine type filter) and by `machine_type.h`. Words: see the [glossary](../../../../doc/glossary.md).

**Category of the node**: every env sets exactly one category, checked by the ComBus Builder hook (`links.node_category()`): `IS_MACHINE` (a node that is driven) or `IS_REMOTE` (a node that drives).

**Sides of the couplers**: the place of a machine in the star of the links is the side of each of its couplers, never a fixed nature (a towed trommel is carried when hitched, stand-alone otherwise):

| Flag | Side | Per node |
|---|---|---|
| `HAS_COUPLER_SOCKET_<NAME>` | the socket: it carries (truck, excavator with its bucket) | 0 to n |
| `HAS_COUPLER_PLUG_<NAME>` | the plug: it is carried (trailer, trommel, dolly) | 0 or 1 |

A coupler declared on both sides of one node, two plugs, or a remote with a coupler is refused explicitly. A dolly has a plug and a socket; relaying from its plug to its socket (series) is for later. `[env:machines]` sets no category: each machine identity declares its own.

---

## 7. History

Until August 2026 the ComBus definitions were hand-written per family (`.inc` fragments assembled by `combus.h` / `combus_ids.h` dispatchers, enums wrapped in a per-family namespace and a `using namespace <Family>` in the dispatchers, and a two-section layout guarded by `#ifdef IS_MACHINE`). The ComBus Builder (2026-08-22) replaced all of it with generated headers in the global scope. The `.inc` fragments, the per-instance `combus.h` / `combus_ids.h` redirection headers and the namespaces were removed (the last cleanup is dated 2026-10-18). The former `core/system/combus/combus.h` (the `combus_init()` API) became `core/system/combus/combus_init.h`: `combus.h` is now always the generated file. Older commits and documents use these names.
