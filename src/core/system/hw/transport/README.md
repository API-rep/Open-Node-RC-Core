# Transport Adapters

A link needs a wire, or a radio, to reach another board. The transport adapter turns a port of the board into that path: bytes in, bytes out, whatever the medium.

## What a Communication Port Adds

A communication port is what a link talks through. Most of the time, it is a regular port of the board, with what a link needs on top:

- **its kind**: a UART today; a radio, I2C or CAN tomorrow;
- **the settings of that kind**: for a UART, which UART of the controller it uses, and the top rate of its line;
- **its pins**, taken from its connector, in a fixed order. A UART uses two: TX first, then RX.

A link uses only the pins its end needs: a transmit-only end takes TX, and leaves RX free.

A radio inside the controller (ESP-NOW) is a communication port too, but it has no connector and no pin. A radio on an external module has its pins, like a UART.

## The Rates

A port has two top rates: the one of its line (a USB to serial bridge, a level shifter), and the one of the UART of the controller. A link faster than either of them is refused.

## The Adapter

There is one adapter per kind of port. At boot, the link manager calls the adapter of its port, with the rate of the link and the pins its end needs. The adapter sets up the port, claims its pins, and returns a **ComPort**.

## The ComPort

A ComPort is the access to a port once set up: a few functions to write bytes, read them, and know how many are waiting. A transport with several peers, such as a radio, is also told the only peer to listen to.

The [ComBus transmission](../../combus/protocol/README.md) goes through the ComPort alone: nothing else touches the hardware of the link. So a new medium only needs a new adapter.

## The Adapters

- [The UART port](uart_port.md).
