# Light module

The lights of a machine. They follow the shape of the run level: one manager, and modules that are its clients.
- **The light manager** (`HAS_LIGHT_MANAGER`, one board per machine): its chains turn the buttons of the driver, the steering and the faults into the channels of the light norm (`LIGHTS_BUS`, `LOW_BEAM_BUS`, the indicators...). Its flasher is the only generator of the rhythm.
- **The light modules** (`HAS_LIGHT_MODULE`, any number of boards): each board that carries lamps renders them from these channels, with a table of its lamps (`light_render.h`). See [The Render](#the-render).

The manager runs on the board that acquires the commands and owns the run level (`HAS_INPUT_PROC`, `HAS_REMOTE`, `HAS_RUNLEVEL_MANAGER`). The flasher also needs the failsafe (`HAS_FAILSAFE`). A machine type without the light inputs leaves the flag out. Each chain is a block in the body, so it runs at every level.

**A machine type with lights takes the pack `light_core`** (`core/config/combus/sets/`), beside its norm (`light_13pin`, ...). A coupler that carries lights carries it too. It holds `LIGHT_OFF`, which every light module reads: a type without it does not build. The other channels of the norm are optional: the module reads them through `combus::opt` (the generated `combus_opt.h`), so a type takes only the packs it needs, and a role whose channel the type lacks stays off (a submarine has no beacon).

| File | Role |
|------|------|
| `light_levels.h` | The run levels where a command of the lights is on. Shared by the blocks. |
| `light_switch.h/.cpp` | The block `light_switch_update`: on or off, the level of the beams, the cab light. |
| `light_toggle.h/.cpp` | The block `light_toggle_update`: one light on or off by a button. |
| `light_beacon.h/.cpp` | The block `light_beacon_update`: the toggle of the beacon, and the mode it asks. |
| `light_flasher.h/.cpp` | The block `light_flasher_update`: the automatic indicators, the hazards, their rhythm. |
| `light_flasher_links.h/.cpp` | The links that carry the rhythm: the limit, from the setting of the flasher, and the check at boot. |
| `flasher.cbchain` | The chain `flasher`: the only generator of the rhythm of the node. |
| `light_switch.cbchain` | The chain `light_switch`: the switch and the beams. |
| `beacon.cbchain` | The chain `beacon`: the rotating beacon. |
| `work_lights.cbchain` | The chain `work_lights`: the work lights. |
| `light_render.h/.cpp` | The render: the table of the lamps of a board (`LightDev`), a level per lamp on its output; the external beacons (`LightBeacon`), brought to their mode by pulses. |
| `light_state.cb` | The state of the light modules: `LIGHT_FAULT` (SYSTEM). Their enable, `LIGHT_OFF`, is a BASE model (pack `light_core`). |
| `test_lamps.cb` | The outputs of the lamps of the suite `test_light`, never loaded by a real machine. |

## Commands, not Lamps

The channels of the norm carry what the driver asks, never what a lamp shows. The board of the lights derives the rest: the stop light from `BRAKE_BUS`, the reverse light from `DIRECTION_BUS`. A trailer reads the same channels through its plug.

The buttons are presses: a `_BTN` input is a short press, never a position. A command source decides how the driver makes it. On the PS4 of the dumper truck, CROSS tapped alone is the switch, and CROSS held with an arrow gives the other buttons ([command sources](../../input/README.md)). A remote with a button for each light sends the same inputs.

## The Switch and the Beams

- **The switch** turns the lights on or off. They come back at the level last chosen.
- **Up and down** move the level: position → low beam → high beam. The cycle stops at both ends; it never goes through "off". Lights off, up and down do nothing.
- **The levels add up**, as on a real truck:

| Level | `LIGHTS_BUS` | `LOW_BEAM_BUS` | `HIGH_BEAM_BUS` |
|---|---|---|---|
| position | 1 | 0 | 0 |
| low beam | 1 | 1 | 0 |
| high beam | 1 | 1 | 1 |

- **The cab light** (`CAB_LIGHT_BUS`) follows the position lights (`cabWithLights`, on by default).
- At boot: off, at the position level.

## The Beacon and the Work Lights

One press turns the light on, the next one off. The two chains are apart, so a machine can replace one without the other: for example, a beacon that turns while the body moves.

The beacon also asks a **mode**, on `BEACON_MODE`: its configured `mode` (1 by default) while it is on, 0 when it is off. Each light module brings its own beacons to that mode, so the beacons of a truck and of its trailer turn in the same mode. The gesture that changes the mode comes with the real protocol of the beacon.

## The Flasher

The flasher is the only generator of the rhythm of the node. The indicator channels carry the rhythm itself, as the 13-pin plug of a real truck: the boards of the truck and the trailer blink in step without a clock of their own.

- **The indicators by hand** (`INDICATOR_LEFT_BTN`, `INDICATOR_RIGHT_BTN`; CROSS + L1 and CROSS + R1 on the PS4 of the dumper truck): a press turns the indicator of its side on, the same press turns it off, the other side switches. It cancels by itself after the turn, as on a real truck: the steering beyond 40 % towards its side, then back under 20 %. It goes over the automatic indicators.
- **The automatic indicators**: the steering held beyond 40 % of a side for 300 ms starts the indicator of that side. Back under 20 %, it stops. The lower threshold keeps it from beating around a single one.
- **The modes** (`indicators`): `FlasherMode::BOTH` by default (the automatic indicators until a press by hand), `AUTO` (the buttons do nothing) or `MANUAL` (no automatic indicator). Only one side blinks at a time, the hazards aside.
- **The side**: the positive steering is the right side; `inverted` swaps them, for both modes.
- **The hazards**: a soft fault (`FAILSAFE_SOFT`) blinks both indicators, over the automatic ones, and sets `HAZARDS_BUS`. A soft fault sends the machine to IDLE, so the hazards run in IDLE too. The loss of the command source is a soft fault: the hazards blink until the controller connects. `runAtFailsafe: false` turns them off.
- **The rhythm**: 1.5 Hz, half lit (90 flashes a minute, the road norm). The first flash comes at once.
- **The links that carry it**: the other boards copy the on and off of the indicators. An edge waits for the next frame of a link, so a slow link makes the flashes uneven. At boot, the main board warns of each link that sends an indicator less often than a share of the shortest phase (`linkJitterPermil`, 25 %: 83 ms at 1.5 Hz). See `light_flasher_links.h`.

The flasher only reads `FAILSAFE_SOFT`, never a contributor of the failsafe: a contributor is raised again after every read, and the hazards would blink all the time.

## The Run Level

The chains switch their commands off outside the run levels of the drive. The trailer is the reason: it is another node, it never sees the run level of the truck, only its plug.

| Run level | Commands |
|---|---|
| STARTING, RUNNING, TURNING_OFF | as the driver set them; the indicators by hand and automatic |
| IDLE | off; with `keepInIdle`, what was on stays on (the position lights only, for the switch), as a parked vehicle; the hazards of a soft fault |
| SLEEPING, SHUTDOWN, an unknown value | off |

The buttons act at any level, as the switch of a dashboard moves with the contact off. Only the commands follow the run level. A button already down at boot is not a press.

## The Render

On a board that carries lamps (`HAS_LIGHT_MODULE`), the module turns the light channels into a level for each lamp.

### One Table, One Line per Lamp

The board describes its lamps in one table, `LightCfg`, in its config (`EnvCfg::light`). One line is one lamp, so one output:
- its name;
- the roles it serves, each with its own level;
- one effect for the whole lamp: none, a fade, or a xenon start;
- its output: an analog `BOARD` channel of its own.

For example, the rear left light of a truck serves three roles:

| Role | Level |
|---|---|
| position | 30 % |
| stop | 100 % |
| left indicator | 100 % |

At each loop, the lamp takes the strongest of its roles that are on, and writes it on its output. With the position lights on, it shows 30 %. When the driver brakes, or when the left indicator flashes, it shows 100 %.

The lamp never knows its pin. Its `DcDevice` reads the output channel, as a motor does, and `hw_update` applies it. The pin, the PWM and the capability of the port belong to the device ([Hardware](../../hw/README.md)). So the same table works with a pin of the controller or with a channel of an expander. A board without a table lights nothing.

### The Roles

Each role follows its command channel: the position lights, the two beams, the two indicators, the rear fog light, the beacon, the work lights and the cab light. Two roles come from the drive:
- **the stop**: `BRAKE_BUS` beyond `brakeOnPermil` (5 % of its scale by default);
- **the reverse**: `DIRECTION_BUS` below 0.

A role whose channel the machine type does not have stays off.

### The Run Level

| Run level | Roles |
|---|---|
| STARTING, RUNNING, TURNING_OFF | every role |
| IDLE | the commands only: no stop, no reverse |
| SLEEPING, SHUTDOWN, an unknown value | none: everything off |

The commands already follow the run level in the chains of the manager. The render checks it again, for the stop and the reverse, which have no chain.

### The Effects

- **Fade**: a straight ramp, the full scale in `fadeMs` (60 ms by default), when the lamp goes on, off, or from one level to another. It looks like a bulb.
- **Xenon**: from off, a short flash, then a rise from 30 % to the level in about one second, with a light flicker. Going off, or changing level, works as the fade.
- **A lamp that serves an indicator never fades**: the indicator carries the rhythm itself, and a fade would blur it.

### The External Beacons

Some beacons make their own effect: they only take a mode, set by pulses on their input. The device steps through a cycle (off, then mode 1, 2...), one step per pulse. Each one is a line of its own in the table (`LightBeacon`): its modes, the length of a pulse, the pulses at boot, its output.

The render cannot read the state of such a beacon. It assumes it, and sends the pulses that are missing, one by one:
- at boot, a whole cycle (5 pulses by default) brings it back to off;
- while the beacon role is on, it brings it to the mode asked on `BEACON_MODE` (a beacon with fewer modes takes its last one); otherwise, to off.

A lost pulse shifts the mode until the next boot. The length of a pulse (100 ms) is still a guess: it is to measure on the real device.

### At Boot

The table is checked once: a line without its roles, a level above 100 %, two lamps or beacons on one output, a beacon without modes or without a pulse length. A wrong table is not rendered, and the module reports it on `LIGHT_FAULT` (below). The state of each lamp is allocated at boot, at the size of the table: there is no limit on the number of lamps.

## The Enable and the State

A light module works as a chip with an enable pin. Two channels, never one per light:
- **`LIGHT_OFF`**, the command (`BASE`, pack `light_core`): at 1, each module turns every lamp off, at any run level. The lamps go out through their effect, and the beacons go back to off. A new bus is at 0, so the lights stay on by default. In `BASE`, it reaches every board of the node and every node behind a coupler: a trailer goes dark with its truck.
- **`LIGHT_FAULT`**, the state (`SYSTEM`, `both_or`): at 1, a module of the node cannot serve (its table was refused at boot). Each module writes its own term at every loop; one module in fault is enough. A board without a table has no fault, and a module turned off has no fault either.

`LIGHT_OFF` is a virtual switch. A chain of the manager writes it, for the reason the machine chooses (a "mute" switch, for example; none on the Volvo yet). It may also be wired to a hardware switch, the enable pin (EN) of a chip: an on/off device that reads the channel (`digitalChannel`, `polInv` for an EN active low), driven at every run level (`kHwAlwaysModeForState`), as `POWER_SW`.

The state comes from the health of the module only, never from its outputs: the indicators would make it flash. A lost board of lamps is not seen here: its lost link raises `BOARD_LINK_FAIL`, in the failsafe. The machine decides what to do with `LIGHT_FAULT`: feed the failsafe, show it on the remote, or nothing. It stays in its node: a trailer has its own.

## Changing It for a Machine

- **The settings**: a machine writes its own copy of the chain, with its `cfg` (`keepInIdle`, `cabWithLights`; for the flasher `inverted`, `runAtFailsafe`, `indicators`, the thresholds, the rhythm).
- **The behaviour**: a machine writes its own copy of a chain, with other steps or another block. The other chains of the module do not change.
- **The gesture**: the table of the command source, never the chains.
