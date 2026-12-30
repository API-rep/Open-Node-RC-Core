/******************************************************************************
 * @file  controller.h
 * @brief The controller of the board: what each of its pins can do, and its limits.
 *
 * @details One file per chip describes it (`esp32.h` today), chosen here by the target of the
 *   build.  The rest of the firmware only sees this neutral interface, `controller::`: the number
 *   of pins, one line of capabilities per pin, the modules that carry the chip, and the limits of
 *   the chip that no other part of the firmware holds.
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
 *   `GPIO12` on this controller, a port and a bit (`PA05`) on others.  Never by its position on a
 *   package or on a module, never by the name a board prints.  In the code, a pin is the index of
 *   its line; its name is the `infoName` of that line.
 *
 *   What carries the chip (a module, the metal can with its flash and sometimes a PSRAM, or a
 *   development board) has two facts of its own:
 *   - its busy pins: taken by it, or not led out; every capability forbidden;
 *   - its mapper: the name of each pin of the chip on it (`IO0`, `SENSOR_VP`, a silkscreen).
 *     Without a table, the mapper is symmetric: the name of the chip.
 *   A pin may have a name on its carrier and still be busy (a development board that leads the
 *   pins of its flash out).  One file per chip, one carrier per module or board.
 *
 *   The checks at boot against these lines come with the norm of the ports.  The lines that come
 *   from the SoC headers of the framework are proven by the suite test_controller.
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
 * @brief One pin of the chip: its name, and its capabilities, each in one state at most.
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
 * @brief What carries the chip, a module or a development board: its busy pins, its mapper.
 */

struct ControllerModule {
		// The carrier
	const char* infoName;   ///< its name, as printed on it

		// Its busy pins
	uint64_t busy;          ///< bit n set: pin n is busy, every capability forbidden

		// Its mapper
	const char* const* names = nullptr;   ///< the name of pin n on it, one per pin of the chip; nullptr: symmetric, the name of the chip
};

}  // namespace controller



// =============================================================================
// 3. THE CHIP OF THE BUILD
// =============================================================================

#include <sdkconfig.h>

#if defined(CONFIG_IDF_TARGET_ESP32)
	#include "esp32.h"
#else
	#error "no controller file for this target: write src/core/system/hw/controllers/<chip>.h"
#endif

	// A pin is the number its controller gives it.  The Arduino core can remap the pin numbers to
	// the names of a board (BOARD_HAS_PIN_REMAP): pinMode(2) would then reach D2, not GPIO2.
#if defined(BOARD_HAS_PIN_REMAP) && !defined(BOARD_USES_HW_GPIO_NUMBERS)
	#error "the Arduino core remaps the pins of this board: build it with BOARD_USES_HW_GPIO_NUMBERS"
#endif



// =============================================================================
// 4. THE NAMES OF A PIN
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
 * @brief The name of a pin on what carries the chip: its mapper, or the name of the chip.
 *
 * @param carrier  The module or the board.
 * @param pin      The pin.
 * @return Its name on the carrier; the name of the chip when the mapper is symmetric or has none.
 */

static constexpr const char* carrierName(const ControllerModule& carrier, uint8_t pin)
{
	return (carrier.names != nullptr && pin < kPinCount && carrier.names[pin] != nullptr)
	     ? carrier.names[pin] : pinName(pin);
}

}  // namespace controller

// EOF controller.h
