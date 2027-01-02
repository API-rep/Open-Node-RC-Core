# Hardware

A board is a set of connectors. On each one, the machine plugs something: a motor, a lamp, a servo, a switch, or a link to another board. The core describes each connector once, checks that what is plugged into it fits, then drives it from the ComBus channels.

## Ports

A **port** is one connector of the board, described once:

- its name, as printed on the board;
- what it can deliver: a two-way PWM, a one-way PWM, on/off, a servo signal, the inputs and the buses;
- the nature of its signal: logic or power;
- what is behind it: the output of a DC driver, direct pins of the controller, or a channel of an expander.

One port can serve several kinds of users. For example:

- the output of an H-bridge: a motor, a lamp at levels, a relay;
- a servo connector: a servo, a lamp on a MOSFET, a switch;
- an extension connector: a link (UART), an I2C bus, or two on/off pins.

So each port declares what it can deliver.

### Communication Ports

A **communication port** is a special port of the board, used by a link. It adds to a regular port what a link needs: its kind (a UART today), and the settings of that kind (which UART of the controller, the top rate of its line). A communication port may also have no hardware behind it: a radio inside the controller (ESP-NOW) has no connector and no pin. The board lists all of them, even those that no link uses yet. Declaring a port does not start it.

A link is refused when the pins of the controller behind its connector cannot serve its end: they have no UART, the signal is not a logic one, or a pin is missing. Once a link starts, its port is set up by the [transport adapter](transport/README.md) of its kind.

### Port Providers

The controller has a limited number of pins and PWM channels. A board that needs more I/O takes them from an **expander**: a chip on the board, or plugged into it (a MCP23017, a PCA9685...). An expander is not part of the controller, and each kind of expander is driven its own way. So each kind has its own access module in the firmware.

At boot, the module starts its chip, then registers as a **provider**: a name, and one function that writes a channel of the chip. A port on an expander then names its provider and its channel, instead of a pin of the controller.

A device whose provider is not registered at init stops the board (see [At Boot](#at-boot)).

## Devices

A **device** is what the machine plugs into a port: a motor, an actuator, a lamp, a servo. It takes its command from a ComBus channel, and asks its port for what it needs. It is described by a few fields, each about one thing:

- **its channel**: the ComBus channel that commands it, analog or digital;
- **its type**: a motor, an actuator, a lamp;
- **the nature of its input**: logic or power;
- **its port**: the connector it is plugged into;
- **its config**: the kind of signal it asks (two ways, one way, on/off) and its settings (the PWM frequency, the speed limits). Devices that do the same thing share one config.

The check matches its config and the nature of its input with what its port can deliver.

## Checking the Config

A wrong config is an error of the firmware, not a fault of the hardware. The board must not start with it.

So the config is checked before the hardware starts. Today, the board checks it at boot. The configuration builder will check it at build time: a wrong config will then not build.

What is checked:

- each pin belongs to one port only. Except a line that several bridges share, such as their enable: it may be in several ports, with the same role in each;
- one connector, one use: two devices on the same connector are an error. Only a bus can carry several devices, each at its own address;
- each device and each link has a channel and a config, and its port can deliver what it asks.

Every problem is listed, not the first one only: one reading of the log is enough to fix them all.

### At Boot

Some of the config only becomes real when the hardware starts. Each user claims its pins. The PWM channels are handed out, and the controller has only so many. The expanders must answer. None of this can be checked in the tables alone: the board checks it at boot, while it starts its hardware.

Any problem there is a **clean stop**, as a wrong table is. `setup()` never returns. The list of the problems is printed again every 5 seconds, whatever the debug flags. The indicator of errors of the board (LED, ...) warns: three flashes, then a pause. Nothing else starts, and no other output is touched.

## Applying the Hardware

Once per loop, the hardware update applies every device of the machine. Each device has a **mode for state**: the mode it takes at each run level. By default, it is the mode of its type. A device may name its own.

| Mode | What the device does |
|---|---|
| `SLEEP` | stopped, asleep, disabled |
| `STANDBY` | stopped, awake, disabled |
| `ARMED` | stopped, awake, enabled: ready |
| `DRIVEN` | applied from its channel, at every loop |

The modes of each type, level by level, are set in the code. The hardware update knows the modes, never the hardware. A **backend** per family of devices knows how its hardware enters each mode and how it reads its channel. The backend also decides what its hardware cannot do (a servo does not sleep).

## Going Further

- [ComBus transmission](../combus/protocol/README.md): what travels over the ports
- [The link manager](../combus/protocol/link/README.md): how a link names its port and starts
