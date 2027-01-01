# Hardware

This folder is what the core knows of the hardware of a board: its communication ports, its devices and their drivers, one folder per family (`dev/`: `dc/`, `srv/`, `sig/`, `switch/`), the checks of its config at boot (`check/`), its sound output (`sound/`) and the registry of its pins (`pin_reg.*`). A lamp is a `DcDevice`, like a motor: the [light module](../modules/light/README.md) writes its level on a channel, and `hw_update` applies it.

Described here: the devices and their ports, then the communication ports.

## Devices and Their Ports

### Applying the Devices

Once per loop, `hw_update()` ([`hw_update.h`](hw_update.h)) applies every device of the machine. Each device has a **mode for state** (`HwModeForState`): the mode it takes at each run level. By default the one of its type; a device may name its own (`spec.modeForState`).

| Mode | What the device does |
|---|---|
| `SLEEP` | stopped, asleep, disabled |
| `STANDBY` | stopped, awake, disabled |
| `ARMED` | stopped, awake, enabled: ready |
| `DRIVEN` | applied from its channel, at every loop |

A motor is driven in `RUNNING` only (`kHwMotorModeForState`). A lamp is driven at every level except `SLEEPING` and `SHUTDOWN` (`kHwLightModeForState`): the light module decides what it shows. `POWER_SW` is driven at every level, `SHUTDOWN` included (`kHwAlwaysModeForState`).

`hw_update` knows the modes, never the hardware. A **backend** per family of devices (`dc_backend` for the DC devices today) knows how its hardware enters each mode and how it reads its channel. What a hardware cannot do (a servo does not sleep) is the choice of its backend.

### The Capability of a Port

Behind one connector, there may be an H-bridge (a motor), a MOSFET on a PWM pin (a lamp at levels) or a MOSFET or a relay on a simple pin (on/off). So the capability belongs to the **port**, not to the device: each port (`BoardPort`, `board_port.h`) says what it can deliver (`portCaps`, a mask of `PortCap`: `TWO_WAY_PWM`, `ONE_WAY_PWM`, `ON_OFF`, `SERVO_SIG`, and the inputs and buses). The device says what it asks (its `signal`). At boot, the check of the drivers refuses a device whose port cannot deliver its signal.

### Port Providers

The controller has few PWM channels, and the motors and the servos share them. A board that needs more outputs takes them from a **PWM expander** (a PCA9685, for example: 16 channels, on I2C).

- An expander is an optional module. At boot, it starts its chip, then registers as a **provider** ([`port_provider.h`](port_provider.h)): a name, and one verb, a level written on one of its channels. An expander that cannot start does not register.
- A port on an expander says so with its optional field `expander` (`PortExpander`): the provider and the channel. Without it, the port is on the controller's pins. The same structure will serve the other families of ports.
- A device on an expander never uses the controller's PWM: its backend writes its level through the provider. It is one way or on/off (a lamp, a relay).
- At boot, a device whose provider is not registered is refused.

No expander module exists yet: only the hook. Two devices on the same channel of an expander are not detected yet.

## Communication Ports

### Declaring a Port

A **`ComPortCfg`** ([`com_port.h`](com_port.h)) describes one connector of a board used as a communication port: its name, its kind, its connector (a `BoardPort`, which gives its pins), and the settings of that kind. It is purely descriptive and lives in flash: declaring a port does not start it.

The board lists all its ports in `comPorts[]` of its board file, even those that no link uses yet, each one created with the factory of its kind:

```cpp
const ComPortCfg comPorts[COM_PORT_COUNT] = {
	ComPortCfg::makeUart("USB",      boardPorts[PORT_USB],      { 0, UartMaxBaud }),   // UART0, behind the USB to serial bridge
	ComPortCfg::makeUart("COM/GPIO", boardPorts[PORT_COM_GPIO], { 2, UartMaxBaud }),   // UART2, extension port
};
```

The name is the one printed on the board, so that the logs point to the right connector. A link names the port it uses in its `ComDevMap`. At boot, a link is refused when its connector does not serve its end (no UART, not a logic signal, a missing pin), or when it is faster than one of its two ceilings: the line of the port (`lineMaxBaud`: a USB to serial bridge, a level shifter) or the UART of the controller.

*To come*: the configuration of the boards will move to configuration files, like the channels in `.cb` files. The ports will then be declared there.

### Transport Adapters

A transport adapter sets up one kind of port and drives it: everything specific to a UART, or tomorrow to a radio, stays inside it. The adapters live in `transport/`, one per kind; today, the [UART port](transport/uart_port.md).

At boot, the link manager calls the adapter of the port, with the line rate of the link and only the pins its end needs: a transmit-only end does not take the RX pin. The adapter claims the port and its pins, refuses a port claimed twice, and returns a `ComPort`.

### ComPort

A **`ComPort`** ([`com_port.h`](com_port.h)) is the accessor of a port once set up: a few functions filled by the adapter, to write bytes, read them, and know how many are waiting. A transport with several peers, such as a radio, is also told the only peer to listen to.

Each link keeps its `ComPort` for the whole run, and the [ComBus transmission](../combus/protocol/README.md) goes through it alone:

- the reception reads all the bytes from it, then hands each frame to its decoder;
- the data frames, the handshakes and the coupling frames are written to it;
- the pairing sets its peer, once a coupled link is hitched, and clears it when it is unhitched.

None of them touches anything else of the hardware, so a new medium only needs a new adapter.

### Adding a Kind of Port

1. One value in `ComPortType`.
2. One settings structure, and its member in the union of `ComPortCfg`, with its factory.
3. One adapter in `transport/`, which returns a `ComPort`.
4. One case where the link manager sets up its port (`setupPort()` in `combus_link_setup.cpp`).

## Going Further

- [ComBus transmission](../combus/protocol/README.md): what travels over the ports
- [The link manager](../combus/protocol/link/README.md): how a link names its port and starts
