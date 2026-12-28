# Light module

The lights of a machine. Today, the module holds the **commands** of the lights: the chains of the main board that turn the buttons of the driver into the channels of the light norm (`LIGHTS_BUS`, `LOW_BEAM_BUS`...). The part that drives the lamps, on the board that carries them, comes next.

The chains run on the board that acquires the commands and owns the run level (`HAS_INPUT_PROC`, `HAS_REMOTE`, `HAS_RUNLEVEL_MANAGER`), with `HAS_LIGHT_COMMANDS`. A machine type without the light inputs leaves the flag out. Each chain is a block in the body, so it runs at every level.

| File | Role |
|------|------|
| `light_levels.h` | The run levels where a command of the lights is on. Shared by the blocks. |
| `light_switch.h/.cpp` | The block `light_switch_update`: on or off, the level of the beams, the cab light. |
| `light_toggle.h/.cpp` | The block `light_toggle_update`: one light on or off by a button. |
| `light_switch.cbchain` | The chain `light_switch`: the switch and the beams. |
| `beacon.cbchain` | The chain `beacon`: the rotating beacon. |
| `work_lights.cbchain` | The chain `work_lights`: the work lights. |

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

One press turns the light on, the next one off. The two chains use the same block, so a machine can replace one without the other: for example, a beacon that turns while the body moves.

## The Run Level

The chains switch their commands off outside the run levels of the drive. The trailer is the reason: it is another node, it never sees the run level of the truck, only its plug.

| Run level | Commands |
|---|---|
| STARTING, RUNNING, TURNING_OFF | as the driver set them |
| IDLE | off; with `keepInIdle`, what was on stays on (the position lights only, for the switch), as a parked vehicle |
| SLEEPING, SHUTDOWN, an unknown value | off |

The buttons act at any level, as the switch of a dashboard moves with the contact off. Only the commands follow the run level. A button already down at boot is not a press.

## Changing It for a Machine

- **The settings**: a machine writes its own copy of the chain, with its `cfg` (`keepInIdle`, `cabWithLights`).
- **The behaviour**: a machine writes its own copy of a chain, with other steps or another block. The other chains of the module do not change.
- **The gesture**: the table of the command source, never the chains.
