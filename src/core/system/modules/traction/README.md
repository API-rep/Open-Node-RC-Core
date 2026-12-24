# The Traction Module

The traction module makes a machine drive like a heavy one: wheels with inertia, an engine with its gearbox, a cruise control, and sub-gears for slow work. A machine type turns it on with a flag, chooses its optional parts (cruise, sub-gears), and picks its drivetrain. It writes no logic of its own.

---

## The Module

**Four blocks, one model.** The module is a set of four [Processing Blocks](../../combus/processors/README.md), one per chain: `engine`, `traction`, `cruise` and `subgear`. Each block is the only author of its bus. The blocks read each other in the snapshot, one loop later (see [Processing Chains in Depth](../../combus/processors/chains.md)).

The four blocks share the drivetrain model (`drivetrain.h`). It is a set of pure functions:

* the engine speed in a gear, for a given speed of the wheels;
* the torque at a given engine speed;
* the multiplication of the torque converter;
* the gear that the automatic gearbox wants.

```text
  THROTTLE_STICK ───┬─► engine   ─► ENGINE_RPM_BUS, ENGINE_LOAD_BUS, GEAR_BUS, GEAR_CTRL
                    └─► traction ─► TRACTION_BUS, DIRECTION_BUS
  CRUISE_*_BTN      ──► cruise   ─► CRUISE_CTRL
  SUBGEAR_SET_BTN   ──► subgear  ─► GEAR_SUB_CTRL
  GEAR_UP/DOWN_BTN  ──► engine (by hand), subgear (in a sub-gear)
```

**The levels.** The blocks run at the `sim` level only. At the `minimal` level, the body of each chain drives the machine directly. The wheels and the engine speed follow the stick. There is no gear, no cruise and no sub-gear.

**The flags.**

| Flag | What it turns on |
|---|---|
| `HAS_SIM_TRACTION` | the module: the `traction` and `engine` chains |
| `HAS_SIM_CRUISE` | the `cruise` chain, on top of the module |
| `HAS_SIM_SUBGEAR` | the `subgear` chain, on top of the module |

A part that is left out writes nothing. Its bus stays at its safe value (cruise off, no sub-gear), and the other blocks read it that way.

**The drivetrain.** The data of a machine (its engine, its gearbox, its sub-gears) form a profile. The configuration of each block names this profile: `drivetrain: Drivetrain::VOLVO_A60H`. The engines and the gearboxes are separate presets, in [src/core/config/drivetrain/](../../../config/drivetrain/). A drivetrain puts together an engine, a gearbox and a set of sub-gears. To add a new machine, add its row to the table of drivetrains, and a value to the `Drivetrain` enumeration.

**The chains are protected.** The chains of the module are `protected: chain`. A machine type gives its own copy, in its `chains/` folder, to set the configuration (its drivetrain, its inertia). It never changes the steps. The closest copy wins.

---

## engine: the Gearbox, the Engine Speed, the Load

**Reads** the stick, the wheels, the cruise speed, the brake, the gear buttons and the sub-gear. **Writes** the engine speed, the load, the engaged gear and the gear asked by hand.

**What it tells the sound.** The engine block is the contract with the sound. A sound module only reads these buses; it simulates nothing itself.

| Bus | Meaning |
|---|---|
| `ENGINE_RPM_BUS` | the engine speed, in revolutions per minute, never below idle. It follows its target with its own inertia, so a shift sounds like a fall, then a rise |
| `ENGINE_LOAD_BUS` | how hard the engine works: the demand while the wheels speed up, part of it at a steady speed, nothing during a shift or without demand (with a high engine speed, this is the engine brake) |
| `GEAR_BUS` | the engaged gear, 1 to N. **0 during a shift**: the clutch is open and there is no pull |
| `GEAR_CTRL` | the gear asked by hand; 0 in automatic |

**The automatic.**

* Each gear has a window of engine speeds. Among the gears whose engine speed is inside their window, a policy chooses one: from the lowest gear (more pull) to the highest (more economy).
* With the stick at its end, the box asks for the lowest gear (kick-down).
* The box shifts up one gear at a time, and shifts down directly to the gear it wants.
* After a shift, it waits a moment before it chooses again. This stops it from hunting between two gears.
* If the engine races or labours, the box shifts at once.
* At a stop, it is in first gear, without a shift.
* At a low speed, the torque converter lets the engine speed rise with the demand, up to the stall speed.

**By hand.**

* On the road, a gear button switches to manual mode and asks for the next gear, up or down. The box keeps the gear asked; the policy no longer chooses.
* A gear is refused if its engine speed would go out of the limits for driving by hand. These limits are wider than the windows of the automatic. You can take a lower gear for more torque on a slope, or a higher one for a lower engine speed on a long road.
* A protection stays active at the extremes only. Above the governor speed, the box shifts up; near a stall, it shifts down. The gear asked follows.
* A long press on a gear button switches back to automatic.
* The manual mode stays on through a stop, in first gear, as with a mechanical gearbox.
* In a sub-gear, the gear buttons choose the sub-gear instead.

**Backwards.** The reverse gears are separate. The box chooses them from the direction of the wheels. On a model, the top speed is also the top command sent to the motor. The highest reverse gear keeps it low enough, so the machine can still climb a slope backwards.

*Not taken:* a manual mode that only nudges the automatic. Its effect was hard to feel: the automatic took its own gear back at its next choice. And the kick-down already gives the torque needed on a slope.

---

## traction: the Wheels

**Reads** the demand of the stick, the brake, the gear, the engine speed, the cruise speed and the sub-gear. **Writes** the speed of the wheels and the direction the machine moves.

The wheels have inertia, like those of a heavy machine. Their speed moves towards a target:

* **The target** is the stick, or the cruise speed when it is higher in the same direction. The brake cuts it.
* **To speed up**, the engine pulls through its gear. A low gear pulls harder; a high gear goes faster. The pull follows the torque at the current engine speed and the torque converter at a low speed, and it grows with the demand. During a shift, the gear is 0 and nothing pulls: the machine rolls on.
* **To slow down**, the wheels coast. They slow down more in a low gear (the engine brake), and the brake adds to it. The wheels cross zero only to go the other way.
* **The mass** divides every step: twice the mass, twice the time. This is where a load, a slope or a trailer will come in later.

The direction it gives is the direction the wheels move, not the direction the stick asks. The reversal brake reads it.

---

## cruise: the Speed Held

**Reads** the cruise buttons (toggle, up, down), the stick, the wheels, the brake, the sub-gear and the run level. **Writes** the speed held, signed, or 0 when off.

* A **short press** on the toggle holds the current speed, whether the cruise is off or on. A **long press** releases it.
* **Up and down** change the speed held by a step of about 1 km/h. When the cruise is off, they switch it on, one step above or below the current speed. This is how you slow down without the stick.
* Pushing the stick further makes the machine go faster. When you release the stick, the machine goes back to the speed held.
* The cruise **releases**, and never comes back by itself, when: you brake, you pull the stick the other way, the wheels go the other way, the machine stops, the sub-gear mode changes, or the run level leaves `RUNNING`.
* In a sub-gear, the speed held never goes above the top speed of the sub-gear. A lower sub-gear brings it down; a higher one never raises it.

*Not taken:* resuming an old speed. After a brake, a machine that starts again by itself at its old speed is dangerous.

The key keeps its idle timeout when the cruise is on: if no input is touched, the machine stops. This works as a dead-man's switch, on purpose. A steering correction resets the timeout.

---

## subgear: the Slow Work

**Reads** the sub-gear button, the gear buttons and the direction. **Writes** the sub-gear: 0 for none, then 1 up to the number of sub-gears of the drivetrain.

* The sub-gear button switches the mode on (first sub-gear) or off, **only at a stop**. The mode never changes while the machine moves.
* In the mode, the gear buttons choose the sub-gear, at any time.
* When the run level leaves `RUNNING`, the mode is off at the next start.
* A drivetrain without sub-gears never enters the mode.

In a sub-gear, the traction **spreads the stick** under the top speed of the sub-gear. The full stick gives the top speed; half the stick gives half of it. The whole travel of the thumb serves the slow work, as on a hydrostatic machine, and releasing the stick slows the machine down. The sub-gear reduces the pull, never the demand: it limits the speed, not the foot on the pedal.

*Not taken:* a mode that holds a speed by itself (as on a farm tractor, with a hand lever that sets the engine speed). The speed only went up. After going down one sub-gear and up again, the machine went back to an old speed. And pulling the stick back to slow down braked and cut everything. A heavy machine is driven with the pedal, and so is this one.

---

## Beside the Module

**The reversal brake** is not part of the module. It is a template chain of the core ([src/core/config/combus/chains/brake.cbchain](../../../config/combus/chains/brake.cbchain), flag `HAS_SIM_BRAKE`), built around the core block `cb_rev_stick_brake`. When the stick is pulled against the direction of the machine, the machine brakes before it reverses. The block reads the speed of the wheels to tell manoeuvres from road driving. It needs a traction chain that writes the direction and the speed of the wheels: the module, or a chain of the machine.

---

## Later

* **A load, a slope, a trailer**: a mass read live instead of a fixed one, from telemetry or from a hitched trailer.
* **The real motor**: the speed of the wheels sent to a real speed controller, once the hardware exists.
* **An automatic downshift** while slowing down in manual mode, based on the engine speed.
