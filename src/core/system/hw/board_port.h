/******************************************************************************
 * @file  board_port.h
 * @brief The ports of a board: each connector described once, what its signal can do, what is behind it.
 *
 * @details A port is a connector of the board (M-1A, SRV-1A, COM/GPIO), described once, whatever
 *   is plugged into it.  It says:
 *   - its name, the one printed on the board;
 *   - what its signal can do (`PortCap`, a mask: several at once), fixed by the electronics of the
 *     board;
 *   - the electrical nature of that signal (`PortLevel`): a logic signal, or a power output;
 *   - whether its connector also carries a power source beside the signal (the rail of a servo
 *     connector);
 *   - what is behind it, one kind known by its type (`PortHw`): a bridge output (bridge_out.h),
 *     direct pins of the controller, or a channel of an expander (port_provider.h).
 *   Each kind has only its own fields.
 *
 *   A device names its port and asks what it needs (`PortDemand`).  portProblem() checks the part
 *   common to every device: the capability, the nature, the power source.  What a family of
 *   devices accepts behind a port (a DC device on direct pins: on/off or one way only) is checked
 *   by its own module.
 *
 *   The pins are those of the controller, by their name (controller::GPIO32).
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <variant>

#include <core/system/hw/port_provider.h>   // PortExpander



// =============================================================================
// 1. WHAT THE SIGNAL OF A PORT CAN DO
// =============================================================================

/**
 * @brief What the signal of a port can do, as a bit mask: a port may offer several.
 *
 * @details The capability belongs to the port, not to the device: behind one connector, a
 *   H-bridge offers `TWO_WAY_PWM`, a MOSFET on a PWM pin `ONE_WAY_PWM` and `ON_OFF`, a bare pin
 *   `ON_OFF` only.  Not tied to a family of ports: a servo port may offer `SERVO_SIG`,
 *   `ONE_WAY_PWM` and `ON_OFF`.
 */
namespace PortCap {

		// Outputs
	static constexpr uint16_t NONE        = 0u;
	static constexpr uint16_t TWO_WAY_PWM = 1u << 0;   ///< bidirectional PWM (a H-bridge)
	static constexpr uint16_t ONE_WAY_PWM = 1u << 1;   ///< unidirectional PWM: levels (a MOSFET on a PWM pin)
	static constexpr uint16_t ON_OFF      = 1u << 2;   ///< on or off only (a bare output)
	static constexpr uint16_t SERVO_SIG   = 1u << 3;   ///< a servo signal, 50 Hz

		// Inputs
	static constexpr uint16_t DIGITAL_IN  = 1u << 4;   ///< a digital input (a switch)
	static constexpr uint16_t PULSE_IN    = 1u << 5;   ///< a pulse input (a channel of a RC receiver)
	static constexpr uint16_t ANALOG_IN   = 1u << 6;   ///< an analog input

		// Buses
	static constexpr uint16_t UART        = 1u << 7;   ///< a serial link: TX, then RX
	static constexpr uint16_t I2C         = 1u << 8;   ///< an I2C bus: SDA, then SCL

}  // namespace PortCap


/**
 * @brief The electrical nature of the signal of a port.
 */

enum class PortLevel : uint8_t {
	LOGIC,   ///< at the level of the controller, a few mA, no load: a servo signal, an input
	POWER    ///< the signal carries the load itself, at the voltage of its supply: a H-bridge output
};



// =============================================================================
// 2. WHAT IS BEHIND A PORT
// =============================================================================

	/// The most pins a connector of direct pins has (a JST PH has 2, 3 or 4).
static constexpr uint8_t kDirectPinsMax = 4u;

/**
 * @brief Direct pins of the controller, in the order of the connector.
 *
 * @details The device gives each pin its role: a servo signal on the first, a UART TX then RX.
 */

struct DirectPins {
	uint8_t pin[kDirectPinsMax];   ///< the pins of the controller (controller::GPIOn)
	uint8_t count;                 ///< how many are wired, 1 to kDirectPinsMax
};


	// Defined with the DC drivers (core/system/hw/dev/bridge_out.h).
struct BridgeOut;

	/// What is behind a port: one kind, known by its type.
using PortHw = std::variant<const BridgeOut*, const DirectPins*, const PortExpander*>;



// =============================================================================
// 3. THE PORT
// =============================================================================

/**
 * @brief One connector of the board.
 */

struct BoardPort {
		// The port
	const char* infoName;           ///< its name, as printed on the board (M-1A)

		// Its signal
	uint16_t  caps;                 ///< what it can do (PortCap)
	PortLevel level;                ///< its electrical nature

		// What its connector also carries
	bool hasPowerSource = false;    ///< a power source beside the signal (the rail of a servo connector)

		// What is behind it
	PortHw hw;                      ///< a bridge output, direct pins, or a channel of an expander
};



// =============================================================================
// 4. WHAT A DEVICE ASKS OF ITS PORT
// =============================================================================

/**
 * @brief What a device asks of its port: one capability, a nature, maybe a power source.
 */

struct PortDemand {
	uint16_t  cap;                       ///< the capability it uses (one PortCap); NONE: nothing to check
	PortLevel level;                     ///< the nature of signal it needs
	bool      needsPowerSource = false;  ///< it takes its current on the connector (a servo)
};


/**
 * @brief What is wrong between a demand and a port, or nullptr when they agree.
 *
 * @details The part common to every device, in order:
 *   - the port offers the capability asked;
 *   - the natures agree: a logic device on a power output would take its voltage, a power device
 *     on a logic signal would ask too much current;
 *   - the port carries a power source when the device needs one.
 *
 * @param demand  What the device asks.
 * @param port    Its port.
 * @return The problem, as a short text for the log; nullptr when they agree.
 */

const char* portProblem(const PortDemand& demand, const BoardPort& port);

// EOF board_port.h
