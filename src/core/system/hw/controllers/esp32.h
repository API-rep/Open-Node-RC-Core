/******************************************************************************
 * @file  esp32.h
 * @brief The ESP32 chip: one line of capabilities per pin, its modules, its limits.
 *
 * @details Included by controller.h only, for the target ESP32.  The rest of the firmware reads
 *   it through `controller::`.
 *
 *   The sources, one per fact:
 *   - the SoC headers of ESP-IDF 4.4, shipped with framework-arduinoespressif32
 *     (tools/sdk/esp32/include/soc/esp32/include/soc/): which pins exist and can output
 *     (soc_caps.h), the ADC (adc_channel.h), the DAC (dac_channel.h), the touch pads
 *     (touch_sensor_channel.h), the RTC pins (rtc_io_channel.h), the direct UART pins
 *     (uart_channel.h), the limits (soc_caps.h).  Proven by the suite test_controller;
 *   - ESP32 Series Datasheet v5.3: the strapping pins (section 3, table 3-1), the pins without
 *     an internal pull (table 6-1, note 2), the range of the ADC (table 4-4).  Not testable;
 *   - ESP32-WROOM-32E Datasheet v2.1: the pins of the module (section 3, table 3, notes 2 and 3).
 *     Not testable.
 *   The routed capabilities are written on every pin whose direction allows them: the matrix of
 *   the chip routes them to any such pin (datasheet v5.3, section 2.3.1).
 *
 *   A strapping pin is sampled at reset (datasheet v5.3, section 3): what an external circuit
 *   holds on it then chooses the boot mode (GPIO0, GPIO2), the voltage of the flash (GPIO12), the
 *   boot log and the SDIO timing (GPIO15, GPIO5).  During a reset, every pin takes back its
 *   default pull (table 6-1, note 9): a pull set by the firmware does no harm, the circuit wired
 *   on the pin may.  So every capability of a strapping pin is at risk, none is forbidden.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <soc/soc_caps.h>        // SOC_GPIO_PIN_COUNT, SOC_UART_NUM, SOC_I2C_NUM, SOC_ADC_MAX_BITWIDTH
#include <soc/uart_channel.h>    // UART_NUM_0_TXD_DIRECT_GPIO_NUM, UART_NUM_0_RXD_DIRECT_GPIO_NUM



// =============================================================================
// 1. THE PINS
// =============================================================================

namespace controller {
namespace esp32 {

using namespace Cap;

	/// One line per pin, indexed by its number, from 0 to SOC_GPIO_PIN_COUNT - 1.
static constexpr ControllerPin kRows[] = {

	/* GPIO0   strapping: the boot mode */
	{ .infoName = "GPIO0",
	  .risk = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO1   U0TXD */
	{ .infoName = "GPIO1",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO2   strapping: the boot mode */
	{ .infoName = "GPIO2",
	  .risk = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO3   U0RXD */
	{ .infoName = "GPIO3",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO4 */
	{ .infoName = "GPIO4",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO5   strapping: the SDIO timing */
	{ .infoName = "GPIO5",
	  .risk = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO6   the flash, on most modules */
	{ .infoName = "GPIO6",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO7   the flash, on most modules */
	{ .infoName = "GPIO7",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO8   the flash, on most modules */
	{ .infoName = "GPIO8",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO9   the flash, on most modules */
	{ .infoName = "GPIO9",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO10  the flash, on most modules */
	{ .infoName = "GPIO10",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO11  the flash, on most modules */
	{ .infoName = "GPIO11",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO12  strapping (MTDI): the voltage of the flash */
	{ .infoName = "GPIO12",
	  .risk = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO13 */
	{ .infoName = "GPIO13",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO14 */
	{ .infoName = "GPIO14",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO15  strapping (MTDO): the boot log, the SDIO timing */
	{ .infoName = "GPIO15",
	  .risk = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO16  the PSRAM, on a module that has one */
	{ .infoName = "GPIO16",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO17 */
	{ .infoName = "GPIO17",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO18 */
	{ .infoName = "GPIO18",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO19 */
	{ .infoName = "GPIO19",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO20  in the chip, led out by few packages */
	{ .infoName = "GPIO20",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO21 */
	{ .infoName = "GPIO21",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO22 */
	{ .infoName = "GPIO22",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO23 */
	{ .infoName = "GPIO23",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO24  does not exist */
	{},
	/* GPIO25 */
	{ .infoName = "GPIO25",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | DAC | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO26 */
	{ .infoName = "GPIO26",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | DAC | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO27 */
	{ .infoName = "GPIO27",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN | ADC2 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO28  does not exist */
	{},
	/* GPIO29  does not exist */
	{},
	/* GPIO30  does not exist */
	{},
	/* GPIO31  does not exist */
	{},
	/* GPIO32 */
	{ .infoName = "GPIO32",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN | ADC1 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO33 */
	{ .infoName = "GPIO33",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN | ADC1 | TOUCH | RTC
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO34  input only, no pull */
	{ .infoName = "GPIO34",
	  .can  = IN | ADC1 | RTC | UART_RX | CAN_RX | PULSE_IN },
	/* GPIO35  input only, no pull */
	{ .infoName = "GPIO35",
	  .can  = IN | ADC1 | RTC | UART_RX | CAN_RX | PULSE_IN },
	/* GPIO36  input only, no pull (SENSOR_VP) */
	{ .infoName = "GPIO36",
	  .can  = IN | ADC1 | RTC | UART_RX | CAN_RX | PULSE_IN },
	/* GPIO37  input only, no pull */
	{ .infoName = "GPIO37",
	  .can  = IN | ADC1 | RTC | UART_RX | CAN_RX | PULSE_IN },
	/* GPIO38  input only, no pull */
	{ .infoName = "GPIO38",
	  .can  = IN | ADC1 | RTC | UART_RX | CAN_RX | PULSE_IN },
	/* GPIO39  input only, no pull (SENSOR_VN) */
	{ .infoName = "GPIO39",
	  .can  = IN | ADC1 | RTC | UART_RX | CAN_RX | PULSE_IN },
};

	/// The number of lines written above, checked against the chip by test_controller.
static constexpr uint8_t kRowCount = sizeof(kRows) / sizeof(kRows[0]);



// =============================================================================
// 2. THE MODULES
// =============================================================================

/**
 * @brief ESP32-WROOM-32E: GPIO6 to GPIO11 wired to its flash and not led out (table 3, note 2);
 *   GPIO20, GPIO37 and GPIO38 not led out (absent from table 3).
 *
 * @details Its variants with a PSRAM also take GPIO16 (note 3): they need a module of their own.
 *   Its mapper is symmetric for now: a pin keeps the name of the chip.  Table 3 names them
 *   otherwise (IO0, SENSOR_VP, TXD0): a table of names, when a board needs it.
 */

static constexpr ControllerModule kWroom32E = {
	.infoName = "ESP32-WROOM-32E",
	.busy     = (1ULL << 6) | (1ULL << 7) | (1ULL << 8) | (1ULL << 9) | (1ULL << 10) | (1ULL << 11)
	          | (1ULL << 20) | (1ULL << 37) | (1ULL << 38),
	.names    = nullptr,   // symmetric: the name of the chip
};

}  // namespace esp32



// =============================================================================
// 3. THE CHIP, SEEN BY THE REST OF THE FIRMWARE
// =============================================================================

	// The pins
static constexpr uint8_t              kPinCount = SOC_GPIO_PIN_COUNT;   ///< the pins of the chip, numbered from 0
static constexpr const ControllerPin* kPins     = esp32::kRows;         ///< one line per pin, kPinCount lines

	// The UART
static constexpr uint8_t kUartCount  = SOC_UART_NUM;                     ///< the UART of the chip
static constexpr int8_t  kUart0TxPin = UART_NUM_0_TXD_DIRECT_GPIO_NUM;   ///< the TX pin of UART0, wired to the USB bridge of most boards
static constexpr int8_t  kUart0RxPin = UART_NUM_0_RXD_DIRECT_GPIO_NUM;   ///< the RX pin of UART0

	// The I2C
static constexpr uint8_t kI2cCount = SOC_I2C_NUM;                        ///< the I2C buses of the chip

	// The ADC
static constexpr uint8_t  kAdcBits     = SOC_ADC_MAX_BITWIDTH;                        ///< the width of a reading
static constexpr uint16_t kAdcMaxCount = static_cast<uint16_t>((1u << kAdcBits) - 1u); ///< the full-scale reading (4095)

	/// The voltage of a full-scale reading: the default of a board, and its ceiling.  3.3 V, the
	/// value the firmware has always used.  At the highest attenuation the datasheet gives an
	/// effective range of 150 to 2450 mV (table 4-4), 2450 mV being a reading of about 3000:
	/// 4095 would be about 3.34 V by linearity, the accuracy getting worse above 2450 mV.
static constexpr float kAdcFullScaleVolt = 3.3f;

}  // namespace controller

// EOF esp32.h
