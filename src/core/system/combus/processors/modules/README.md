# ComBus Processor Modules

Specialized micro-environments — cohesive systems with FSM state and business logic.

Each module resides in its own subfolder (multiple files allowed).

## Distinction vs. Generic Processors

| **Processors** (`base/`, `input/`, `motion/`) | **Modules** (`modules/`) |
|-----------------------------------------------|--------------------------|
| Single responsibility, composable             | Complete system with FSM |
| 1 file, ~50–100 lines                         | N files allowed          |
| Reusable tools (ramp, bypass, scale)          | Domain-specific logic (gear, trailer, winch) |
| No complex FSM state                          | Multi-cycle state (FSM, timing, accumulators) |

## Module Architecture

A module is a subfolder: its pure logic, unit-testable, with no `ComBus&` nor `CbProc*`, and the
blocks or processors that give it to a chain.

**Separation rule:**
- `*_fsm.h/.cpp` — Pure logic, unit-testable, no `ComBus&` nor `CbProc*`.
- `cb_*.h/.cpp` — The block or the processors calling it, as a chain binds them.

## Current Modules

- **`gear/`** — only the shift threshold profile of the old virtual gearbox (`gear_struct.h`),
  read by the sound profile.  Its processors (`cb_gear`, `gear_fsm`) were retired on 2026-12-22:
  the gearbox of a machine type is now a block of the type (the dumper: `engine_update`).
- **`sound/`** (future refactor) — Sound engine with mixer, generators, effects

## When to Add a Module

Create a new module when:
- Multiple functions form a **cohesive system** (FSM + conversions + bridges)
- Runtime state is **complex** (not reducible to a simple counter or timer)
- The system has clear **business semantics** (transmission, hydraulics, winch…)

If a function is standalone and reusable → `processors/base|input|motion/`.
