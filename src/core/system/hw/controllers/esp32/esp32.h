/******************************************************************************
 * @file  esp32.h
 * @brief The ESP32 family: its chips, one line of capabilities per pin each, and its limits.
 *
 * @details Included by controller.h only, for the target ESP32.  The rest of the firmware reads
 *   it through `controller::`.  Its modules are in modules/, its development boards in devboards/.
 *
 *   Every chip of the family derives from the ESP32-D0WD-V3, the bare chip with nothing in its
 *   package: the same silicon, the same SoC headers.  Each chip is written in full, no clone:
 *   its lines are those of the D0WD-V3, but for the pins its in-package memory takes, every
 *   capability forbidden (datasheet v5.3, table 2-5; test_controller checks that nothing else
 *   differs):
 *   - ESP32-D0WD-V3: nothing in its package, the base;
 *   - ESP32-D0WDRH2-V3: 2 MB of PSRAM, on GPIO6, 7, 8, 9, 10 and 16;
 *   - ESP32-U4WDH: 4 MB of flash, on GPIO6, 7, 8, 11, 16 and 17 (GPIO9 and 10 stay free).
 *   Not written: the chips not recommended for new designs or at their end of life (D0WD,
 *   D0WDQ6, D0WDQ6-V3, S0WD, D0WDR2-V3; table 1-1).  Those without memory in their package have
 *   the lines of the D0WD-V3: their package or their number of cores differs, not their pins.
 *
 *   The sources, one per fact:
 *   - the SoC headers of ESP-IDF 4.4, shipped with framework-arduinoespressif32
 *     (tools/sdk/esp32/include/soc/esp32/include/soc/): which pins exist and can output
 *     (soc_caps.h), the ADC (adc_channel.h), the DAC (dac_channel.h), the touch pads
 *     (touch_sensor_channel.h), the RTC pins (rtc_io_channel.h), the direct UART pins
 *     (uart_channel.h), the limits (soc_caps.h).  Proven by the suite test_controller;
 *   - ESP32 Series Datasheet v5.3: the strapping pins (section 3, table 3-1), the pins without
 *     an internal pull (table 6-1, note 2), the range of the ADC (table 4-4), the in-package
 *     memory (table 2-5).  Not testable, but the in-package memory is checked against the base.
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

#include <soc/soc_caps.h>        // SOC_GPIO_PIN_COUNT, SOC_UART_NUM, SOC_UART_BITRATE_MAX, SOC_I2C_NUM, SOC_ADC_MAX_BITWIDTH
#include <soc/uart_channel.h>    // UART_NUM_0_TXD_DIRECT_GPIO_NUM, UART_NUM_0_RXD_DIRECT_GPIO_NUM



// =============================================================================
// 1. THE PINS
// =============================================================================

namespace controller {
namespace esp32 {

using namespace Cap;

	/// ESP32-D0WD-V3: the bare chip, nothing in its package.  The base of the family.
static constexpr ControllerPin kRowsD0wdV3[] = {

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


	/// ESP32-D0WDRH2-V3: the D0WD-V3 with 2 MB of PSRAM in its package (table 2-5).
static constexpr ControllerPin kRowsD0wdrh2V3[] = {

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
	/* GPIO6   the in-package PSRAM (SCLK) */
	{ .infoName = "GPIO6",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
	          | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO7   the in-package PSRAM (SIO1/SO) */
	{ .infoName = "GPIO7",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
	          | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO8   the in-package PSRAM (SIO0/SI) */
	{ .infoName = "GPIO8",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
	          | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO9   the in-package PSRAM (SIO3) */
	{ .infoName = "GPIO9",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
	          | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO10  the in-package PSRAM (SIO2) */
	{ .infoName = "GPIO10",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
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
	/* GPIO16  the in-package PSRAM (CE#) */
	{ .infoName = "GPIO16",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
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


	/// ESP32-U4WDH: the D0WD-V3 with 4 MB of flash in its package (table 2-5).
static constexpr ControllerPin kRowsU4wdh[] = {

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
	/* GPIO6   the in-package flash (CLK) */
	{ .infoName = "GPIO6",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
	          | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO7   the in-package flash (IO2/WP#) */
	{ .infoName = "GPIO7",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
	          | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO8   the in-package flash (IO0/DI) */
	{ .infoName = "GPIO8",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
	          | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO9   the flash, on most modules */
	{ .infoName = "GPIO9",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO10  the flash, on most modules */
	{ .infoName = "GPIO10",
	  .can  = IN | OUT | PULL_UP | PULL_DOWN
	        | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO11  the in-package flash (IO3/HOLD#) */
	{ .infoName = "GPIO11",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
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
	/* GPIO16  the in-package flash (CS#) */
	{ .infoName = "GPIO16",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
	          | PWM | UART_TX | CAN_TX | SPI | UART_RX | CAN_RX | PULSE_IN | I2C },
	/* GPIO17  the in-package flash (IO1/DO) */
	{ .infoName = "GPIO17",
	  .forbid = IN | OUT | PULL_UP | PULL_DOWN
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



// =============================================================================
// 2. THE CHIPS
// =============================================================================

static constexpr ControllerChip kD0wdV3 = {
	.infoName = "ESP32-D0WD-V3",
	.rows     = kRowsD0wdV3,
	.rowCount = sizeof(kRowsD0wdV3) / sizeof(kRowsD0wdV3[0]),
};

static constexpr ControllerChip kD0wdrh2V3 = {
	.infoName = "ESP32-D0WDRH2-V3",
	.rows     = kRowsD0wdrh2V3,
	.rowCount = sizeof(kRowsD0wdrh2V3) / sizeof(kRowsD0wdrh2V3[0]),
};

static constexpr ControllerChip kU4wdh = {
	.infoName = "ESP32-U4WDH",
	.rows     = kRowsU4wdh,
	.rowCount = sizeof(kRowsU4wdh) / sizeof(kRowsU4wdh[0]),
};

}  // namespace esp32



// =============================================================================
// 3. THE FAMILY, SEEN BY THE REST OF THE FIRMWARE
// =============================================================================

	// The pins
static constexpr uint8_t              kPinCount = SOC_GPIO_PIN_COUNT;   ///< the pins of the family, numbered from 0
static constexpr const ControllerPin* kPins     = esp32::kRowsD0wdV3;   ///< the lines of the base, D0WD-V3: the names of the pins, the same on every chip of the family

	/// The pins by their name in the datasheet: a board writes GPIO32, never 32.  One per pin that
	/// exists; test_controller checks each one against its line.
static constexpr uint8_t GPIO0  = 0;
static constexpr uint8_t GPIO1  = 1;
static constexpr uint8_t GPIO2  = 2;
static constexpr uint8_t GPIO3  = 3;
static constexpr uint8_t GPIO4  = 4;
static constexpr uint8_t GPIO5  = 5;
static constexpr uint8_t GPIO6  = 6;
static constexpr uint8_t GPIO7  = 7;
static constexpr uint8_t GPIO8  = 8;
static constexpr uint8_t GPIO9  = 9;
static constexpr uint8_t GPIO10 = 10;
static constexpr uint8_t GPIO11 = 11;
static constexpr uint8_t GPIO12 = 12;
static constexpr uint8_t GPIO13 = 13;
static constexpr uint8_t GPIO14 = 14;
static constexpr uint8_t GPIO15 = 15;
static constexpr uint8_t GPIO16 = 16;
static constexpr uint8_t GPIO17 = 17;
static constexpr uint8_t GPIO18 = 18;
static constexpr uint8_t GPIO19 = 19;
static constexpr uint8_t GPIO20 = 20;
static constexpr uint8_t GPIO21 = 21;
static constexpr uint8_t GPIO22 = 22;
static constexpr uint8_t GPIO23 = 23;
// GPIO24  does not exist on the chip (SOC_GPIO_VALID_GPIO_MASK)
static constexpr uint8_t GPIO25 = 25;
static constexpr uint8_t GPIO26 = 26;
static constexpr uint8_t GPIO27 = 27;
// GPIO28  does not exist on the chip (SOC_GPIO_VALID_GPIO_MASK)
// GPIO29  does not exist on the chip (SOC_GPIO_VALID_GPIO_MASK)
// GPIO30  does not exist on the chip (SOC_GPIO_VALID_GPIO_MASK)
// GPIO31  does not exist on the chip (SOC_GPIO_VALID_GPIO_MASK)
static constexpr uint8_t GPIO32 = 32;
static constexpr uint8_t GPIO33 = 33;
static constexpr uint8_t GPIO34 = 34;
static constexpr uint8_t GPIO35 = 35;
static constexpr uint8_t GPIO36 = 36;
static constexpr uint8_t GPIO37 = 37;
static constexpr uint8_t GPIO38 = 38;
static constexpr uint8_t GPIO39 = 39;

	// The UART
static constexpr uint8_t kUartCount  = SOC_UART_NUM;                     ///< the UART of the chip
static constexpr int8_t  kUart0TxPin = UART_NUM_0_TXD_DIRECT_GPIO_NUM;   ///< the TX pin of UART0, wired to the USB bridge of most boards
static constexpr int8_t  kUart0RxPin = UART_NUM_0_RXD_DIRECT_GPIO_NUM;   ///< the RX pin of UART0
static constexpr uint32_t kUartMaxBaud = SOC_UART_BITRATE_MAX;           ///< the highest rate its UART can do; the line of a port may set a lower one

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
