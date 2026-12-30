/******************************************************************************
 * @file  controller.h
 * @brief The controller of the board: what each of its pins can do, what carries it, its limits.
 *
 * @details One folder per family of chips (`esp32/` today), chosen here by the target of the
 *   build.  The rest of the firmware only sees this neutral interface, `controller::`.
 *
 *   Four levels, each with its own files:
 *   - the chip (`<family>/<family>.h`): one line of capabilities per pin.  Every chip of a family
 *     is written in full, its lines those of the base of the family but for what it changes;
 *   - the module (`<family>/modules/`): the metal can that carries a chip, its flash and sometimes
 *     a PSRAM.  It sits on a chip;
 *   - the development board (`<family>/devboards/`): it carries a module, or a chip directly, and
 *     its connectors.  It sits on a module or on a chip, never on another development board;
 *   - the board of the project (`machines/config/boards/`): its ports, on the nearest of them.
 *   A module and a development board are both carriers (`ControllerCarrier`), told apart by their
 *   kind: a module is never a development board.
 *
 *   A line is raw: every capability of the pin is written, those routed through the matrix of the
 *   chip too.  A capability of a pin has one of four states:
 *   - absent: the pin cannot do it;
 *   - capable (`can`): the pin can do it;
 *   - forbidden (`forbid`, `!` in the text form): the pin can, but must not; refused at boot;
 *   - at risk (`risk`, `~` in the text form): the pin can, with many "if" and "unless"; a friendly
 *     warning at boot, and no logic for the special case.
 *   An empty line is a pin that does not exist.
 *
 *   A pin is named as its controller names it, in the datasheet and the registers of the chip:
 *   `GPIO12` on this family, a port and a bit (`PA05`) on others.  Never by its position on a
 *   package or on a module, never by the name a board prints.  Every level speaks of the pins of
 *   the chip: none renumbers them, each may take some and name them its own way.
 *
 *   Along the chain of a carrier (a development board, its module, its chip):
 *   - a pin is busy when one level takes it (`busy`, or forbidden in the line of the chip);
 *   - its name is the one of the nearest level that names it, else the name of the chip;
 *   - its capabilities are those of its chip: a carrier never changes the silicon.
 *   A pin may have a name on its carrier and still be busy (a development board that leads the
 *   pins of its flash out).
 *
 *   The checks at boot against these lines come with the norm of the ports.  The lines that come
 *   from the SoC headers of the framework, and the rules of the carriers, are proven by the suite
 *   test_controller.
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. THE CAPABILITIES OF A PIN
// =============================================================================

namespace controller {

/**
 * @brief What a pin can do, as a bit mask.
 *
 * @details The routed ones (PWM, UART, CAN, SPI, I2C, pulse input) go through the matrix of the
 *   chip: an output signal needs a pin that can output, an input signal a pin that can input.
 */
namespace Cap {

		// Digital
	static constexpr uint32_t IN        = 1u << 0;    ///< digital input
	static constexpr uint32_t OUT       = 1u << 1;    ///< digital output
	static constexpr uint32_t PULL_UP   = 1u << 2;    ///< internal pull-up
	static constexpr uint32_t PULL_DOWN = 1u << 3;    ///< internal pull-down

		// Analog and special
	static constexpr uint32_t ADC1      = 1u << 4;    ///< analog input, on the first ADC
	static constexpr uint32_t ADC2      = 1u << 5;    ///< analog input, on the second ADC
	static constexpr uint32_t DAC       = 1u << 6;    ///< analog output
	static constexpr uint32_t TOUCH     = 1u << 7;    ///< capacitive touch sensor
	static constexpr uint32_t RTC       = 1u << 8;    ///< alive in deep sleep, can wake the chip

		// Routed, output
	static constexpr uint32_t PWM       = 1u << 9;    ///< a PWM signal: a servo, a motor, a lamp
	static constexpr uint32_t UART_TX   = 1u << 10;   ///< UART transmit
	static constexpr uint32_t CAN_TX    = 1u << 11;   ///< CAN transmit
	static constexpr uint32_t SPI       = 1u << 12;   ///< SPI clock and data out

		// Routed, input
	static constexpr uint32_t UART_RX   = 1u << 13;   ///< UART receive
	static constexpr uint32_t CAN_RX    = 1u << 14;   ///< CAN receive
	static constexpr uint32_t PULSE_IN  = 1u << 15;   ///< a pulse input: a RC receiver channel

		// Routed, both ways
	static constexpr uint32_t I2C       = 1u << 16;   ///< I2C data or clock

		/// The routed capabilities that need a pin able to output.
	static constexpr uint32_t NEEDS_OUT = PWM | UART_TX | CAN_TX | SPI | I2C;
		/// The routed capabilities that need a pin able to input.
	static constexpr uint32_t NEEDS_IN  = UART_RX | CAN_RX | PULSE_IN;

}  // namespace Cap



// =============================================================================
// 2. STRUCTURES
// =============================================================================

/**
 * @brief One pin of a chip: its name, and its capabilities, each in one state at most.
 */

struct ControllerPin {
		// The pin
	const char* infoName = nullptr;   ///< its name in the datasheet of the chip (GPIO12); nullptr: the pin does not exist

		// Its capabilities
	uint32_t can    = 0u;   ///< the capabilities it has
	uint32_t forbid = 0u;   ///< the ones it has but must not use: refused at boot
	uint32_t risk   = 0u;   ///< the ones it has with a doubt: a warning at boot
};


/**
 * @brief One chip: its name, and its lines, one per pin of its family.
 */

struct ControllerChip {
	const char*          infoName;   ///< its part number (ESP32-D0WD-V3)
	const ControllerPin* rows;       ///< one line per pin
	uint8_t              rowCount;   ///< the number of its lines
};


/**
 * @brief What a carrier is: a module or a development board.
 */

enum class CarrierKind : uint8_t {
	MODULE,     ///< a metal can on a chip
	DEVBOARD    ///< a development board, on a module or on a chip
};


/**
 * @brief What carries a chip, a module or a development board: what it sits on, its busy pins,
 *   its mapper.
 */

struct ControllerCarrier {
		// The carrier
	const char* infoName;   ///< its name, as printed on it
	CarrierKind kind;       ///< a module or a development board

		// What it sits on: exactly one of the two
	const ControllerCarrier* parent;   ///< the module a development board carries; nullptr: it sits on a chip
	const ControllerChip*    chip;     ///< the chip it sits on directly; nullptr: it sits on its parent

		// Its busy pins
	uint64_t busy;          ///< bit n set: pin n is busy on it, every capability forbidden

		// Its mapper
	const char* const* names = nullptr;   ///< the name of pin n on it, one per pin of the chip; nullptr: symmetric, the names below it
};

}  // namespace controller



// =============================================================================
// 3. THE FAMILY OF THE BUILD
// =============================================================================

#include <sdkconfig.h>

#if defined(CONFIG_IDF_TARGET_ESP32)
	#include "esp32/esp32.h"
#else
	#error "no controller file for this target: write src/core/system/hw/controllers/<family>/<family>.h"
#endif

	// A pin is the number its controller gives it.  The Arduino core can remap the pin numbers to
	// the names of a board (BOARD_HAS_PIN_REMAP): pinMode(2) would then reach D2, not GPIO2.
#if defined(BOARD_HAS_PIN_REMAP) && !defined(BOARD_USES_HW_GPIO_NUMBERS)
	#error "the Arduino core remaps the pins of this board: build it with BOARD_USES_HW_GPIO_NUMBERS"
#endif



// =============================================================================
// 4. THE CHAIN OF A CARRIER
// =============================================================================

namespace controller {

/**
 * @brief The name of a pin in the datasheet of the chip (GPIO12).
 *
 * @param pin  The pin.
 * @return Its name; "?" for a pin that does not exist.
 */

static constexpr const char* pinName(uint8_t pin)
{
	return (pin < kPinCount && kPins[pin].infoName != nullptr) ? kPins[pin].infoName : "?";
}


/**
 * @brief The chip at the end of the chain of a carrier.
 *
 * @param carrier  The module or the development board.
 * @return Its chip; nullptr when the chain has none.
 */

static constexpr const ControllerChip* chipOf(const ControllerCarrier& carrier)
{
	return (carrier.chip != nullptr) ? carrier.chip
	     : (carrier.parent != nullptr) ? chipOf(*carrier.parent) : nullptr;
}


/**
 * @brief Whether a pin is busy along the chain of a carrier: taken by a level, or forbidden in
 *   every capability by the line of its chip (its in-package memory).
 *
 * @param carrier  The module or the development board.
 * @param pin      The pin.
 * @return true when the pin is busy, does not exist, or is beyond the chip.
 */

static constexpr bool isBusy(const ControllerCarrier& carrier, uint8_t pin)
{
	const ControllerChip* chip = chipOf(carrier);

		// Check
	if (pin >= 64u || chip == nullptr || pin >= chip->rowCount) { return true; }

	const ControllerPin& row = chip->rows[pin];

	return ((carrier.busy >> pin) & 1ULL) != 0u
	    || (carrier.parent != nullptr && isBusy(*carrier.parent, pin))
	    || row.infoName == nullptr
	    || (row.can == 0u && row.risk == 0u && row.forbid != 0u);
}


/**
 * @brief The name of a pin on a carrier: the nearest level that names it, else the chip.
 *
 * @param carrier  The module or the development board.
 * @param pin      The pin.
 * @return Its name on the carrier.
 */

static constexpr const char* carrierName(const ControllerCarrier& carrier, uint8_t pin)
{
	return (carrier.names != nullptr && pin < kPinCount && carrier.names[pin] != nullptr) ? carrier.names[pin]
	     : (carrier.parent != nullptr) ? carrierName(*carrier.parent, pin) : pinName(pin);
}


/**
 * @brief What is wrong with a carrier and its chain, or nullptr when it is right.
 *
 * @details Checked by test_controller on every carrier of the project, and at boot later:
 *   - a module sits on a chip, and on nothing else;
 *   - a development board sits on a module or on a chip, exactly one of the two, never on
 *     another development board;
 *   - the chip has one line per pin of its family;
 *   - its busy pins are pins of its chip.
 *
 * @param carrier  The module or the development board.
 * @return The problem, as a short text for the log; nullptr when the carrier is right.
 */

static constexpr const char* carrierProblem(const ControllerCarrier& carrier)
{
	if (carrier.kind == CarrierKind::MODULE && (carrier.chip == nullptr || carrier.parent != nullptr)) {
		return "a module sits on a chip, and on nothing else";
	}
	if (carrier.kind == CarrierKind::DEVBOARD && ((carrier.chip == nullptr) == (carrier.parent == nullptr))) {
		return "a devboard sits on a module or on a chip, exactly one of the two";
	}
	if (carrier.parent != nullptr && carrier.parent->kind != CarrierKind::MODULE) {
		return "a devboard sits on a module, never on another devboard";
	}
	if (carrier.parent != nullptr && carrierProblem(*carrier.parent) != nullptr) {
		return carrierProblem(*carrier.parent);
	}

	const ControllerChip* chip = chipOf(carrier);

	if (chip->rowCount != kPinCount) { return "its chip does not have one line per pin"; }

	for (uint8_t pin = 0u; pin < 64u; ++pin) {
		const bool taken  = ((carrier.busy >> pin) & 1ULL) != 0u;
		const bool exists = pin < chip->rowCount && chip->rows[pin].infoName != nullptr;

		if (taken && !exists) { return "busy pins outside its chip"; }
	}
	return nullptr;
}

}  // namespace controller

// EOF controller.h
