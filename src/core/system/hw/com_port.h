/******************************************************************************
 * @file  com_port.h
 * @brief Transport interface and communication ports: what the protocol sees of the hardware.
 *
 * @details Three layers, from the hardware up:
 *   - the connector (`BoardPort`, board_port.h): its pins, what its signal can do;
 *   - its use as a communication port (`ComPortCfg`, below): the kind of transport (UART), its
 *     settings, the ceiling of its line.  A fact of the board;
 *   - the transport while it runs (`ComPort`, below): the functions the protocol calls.
 *   A link of the ComBus (combus_link_defs.h) names a ComPortCfg; at init, a transport adapter
 *   (uart_port_init()) opens the port and returns a ComPort, kept for the whole run.
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <variant>

#include <core/system/hw/board_port.h>   // BoardPort, DirectPins, PortCap



// =============================================================================
// 1. TRANSPORT INTERFACE
// =============================================================================

/**
 * @brief The functions of a transport, filled by its adapter.
 */

struct ComPort {
	void*       ctx;                                                ///< private context of the adapter, passed to every function
	void      (*write)    (void* ctx, const uint8_t* data, size_t len); ///< send bytes
	int       (*readByte) (void* ctx);                              ///< read one byte (-1 = empty)
	int       (*available)(void* ctx);                              ///< number of RX bytes waiting
	const char* name;                                               ///< port identifier

		// The only peer this transport may deliver frames from, set once a coupled link is
		// paired, cleared when it is detached (addr nullptr).
		// nullptr: the transport has one possible peer by construction (a wire).
		// TODO(chantier 5, ESP-NOW): the ESP-NOW adapter implements it and drops, at
		// reception, every frame whose source MAC differs.
	void      (*setPeer)  (void* ctx, const uint8_t* addr, uint8_t len) = nullptr;
};



// =============================================================================
// 2. COMMUNICATION PORT DESCRIPTION
// =============================================================================

/**
 * @brief Kind of communication hardware described by a ComPortCfg.
 *
 * @details Only UART is implemented.  Each further kind (I2C, CAN, a native USB, the internal
 *   ESP-NOW controller) adds one value here, one configuration struct, one member in the
 *   ComPortCfg union and one case where the port is opened.
 */

enum class ComPortType : uint8_t {
	NONE = 0,   ///< unused entry
	UART        ///< hardware UART: a plain UART connector, or a USB connector behind a USB to serial bridge
};


/**
 * @brief UART port parameters.
 *
 * @details Its pins are those of its connector (`ComPortCfg::port`): TX first, RX second.  Two
 *   ceilings bound its rate, each with its own owner: the UART of the controller
 *   (controller::kUartMaxBaud) and the line of the board (`lineMaxBaud`: a USB to serial bridge,
 *   a level shifter).  A link is refused above either.
 */

struct UartPortCfg {
	uint8_t  index;         ///< UART peripheral number (0 = Serial, 1 = Serial1, 2 = Serial2)
	uint32_t lineMaxBaud;   ///< the ceiling of the line between the pins and the connector
};


/**
 * @brief One communication port of a board: a connector, used as a transport.
 *
 * @details Purely descriptive, it lives in Flash.  The active member of the union is
 *   given by `type`.  Created with the static factories, so a board table reads as a
 *   list of ports:
 * @code
 *   const ComPortCfg comPorts[] = {
 *       ComPortCfg::makeUart("COM/GPIO", boardPorts[PORT_COM_GPIO], { 2, UartMaxBaud }),
 *   };
 * @endcode
 */

struct ComPortCfg {
	const char*      name;      ///< port name, as printed on the board silkscreen
	ComPortType      type;      ///< selects the active member of the union below
	const BoardPort* port;      ///< its connector: its pins and what it can do; nullptr for an unused entry
	union {
		UartPortCfg uart;       ///< valid when type == ComPortType::UART
	};

	constexpr ComPortCfg() : name(""), type(ComPortType::NONE), port(nullptr), uart() {}
	constexpr ComPortCfg(const char* portName, const BoardPort& connector, const UartPortCfg& cfg)
		: name(portName), type(ComPortType::UART), port(&connector), uart(cfg) {}

	static constexpr ComPortCfg makeUart(const char* portName, const BoardPort& connector, const UartPortCfg& cfg) {
		return ComPortCfg(portName, connector, cfg);
	}
};



// =============================================================================
// 3. CHECK
// =============================================================================

/**
 * @brief What is wrong with a communication port for one end of a link, or nullptr.
 *
 * @details For a UART:
 *   - its connector exists, and offers a UART or a USB connector behind a serial bridge;
 *   - its signal is LOGIC;
 *   - its pins are direct pins of the controller: one for an end that transmits (TX), two for
 *     an end that receives (TX, RX).
 *   The rates are checked by the link itself, against both ceilings.
 *
 * @param cfg        The communication port.
 * @param transmits  The end transmits.
 * @param receives   The end receives.
 * @return The problem, as a short text for the log; nullptr when the port serves the end.
 */

static inline const char* com_port_problem(const ComPortCfg& cfg, bool transmits, bool receives)
{
		// Check
	if (cfg.type != ComPortType::UART) { return "a port with no usable type"; }
	if (cfg.port == nullptr)           { return "a port without its connector"; }

	const BoardPort& port = *cfg.port;

	if ((port.portCaps & (PortCap::UART | PortCap::USB_SERIAL)) == 0u) { return "its connector offers no UART"; }
	if (port.signalPower != SignalPower::LOGIC)                         { return "a UART needs a LOGIC connector"; }

	const DirectPins* const* direct = std::get_if<const DirectPins*>(&port.hw);

	if (direct == nullptr)                       { return "a UART needs direct pins"; }
	if (transmits && (*direct)->pinCount < 1u)   { return "an end that transmits needs its TX pin"; }
	if (receives  && (*direct)->pinCount < 2u)   { return "an end that receives needs its RX pin"; }

	return nullptr;
}

// EOF com_port.h
