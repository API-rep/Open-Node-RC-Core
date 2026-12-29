# Light module

The lights of a machine. The module holds two parts:
- the **commands**: the chains of the main board that turn the buttons of the driver, the steering and the faults into the channels of the light norm (`LIGHTS_BUS`, `LOW_BEAM_BUS`, the indicators...);
- the **render**: on the board that carries the lamps, a table of its lamps turned into a level per lamp (`light_render.h`, with `HAS_LIGHT_RENDER`). Its full description comes at the end of the rework.

The chains run on the board that acquires the commands and owns the run level (`HAS_INPUT_PROC`, `HAS_REMOTE`, `HAS_RUNLEVEL_MANAGER`), with `HAS_LIGHT_COMMANDS`. The flasher also needs the failsafe (`HAS_FAILSAFE`). A machine type without the light inputs leaves the flag out. Each chain is a block in the body, so it runs at every level.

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
| `light_state.cb` | The enable of the module and its state: `LIGHT_OFF`, `LIGHT_FAULT` (SYSTEM). |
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

## The Enable and the State

The module works as a chip with an enable pin. Two channels per node, never one per light:
- **`LIGHT_OFF`**, the command: at 1, the render turns every lamp off, at any run level. The lamps go out through their effect, and the beacons go back to off. A new bus is at 0, so the lights stay on by default. The reason to turn the lights off belongs to the machine: on the Volvo, a "mute" switch.
- **`LIGHT_FAULT`**, the state: at 1, the module cannot serve (its table was refused at boot). The render writes it at every loop. A board without a table has no fault, and a module turned off has no fault either.

The state comes from the health of the module only, never from its outputs: the indicators would make it flash. A lost board of lamps is not seen here: its lost link raises `BOARD_LINK_FAIL`, in the failsafe. The machine decides what to do with `LIGHT_FAULT`: feed the failsafe, show it on the remote, or nothing.

## Changing It for a Machine

- **The settings**: a machine writes its own copy of the chain, with its `cfg` (`keepInIdle`, `cabWithLights`; for the flasher `inverted`, `runAtFailsafe`, `indicators`, the thresholds, the rhythm).
- **The behaviour**: a machine writes its own copy of a chain, with other steps or another block. The other chains of the module do not change.
- **The gesture**: the table of the command source, never the chains.
