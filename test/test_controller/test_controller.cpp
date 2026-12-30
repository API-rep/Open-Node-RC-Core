/******************************************************************************
 * @file test_controller.cpp
 * @brief The file of the controller (core/system/hw/controllers/), against the SoC headers.
 *
 * @details The lines of the pins are written by hand, raw.  This suite compares each of them
 *   with what ESP-IDF says of the chip, in both directions: a capability in a line that the IDF
 *   does not give, or one the IDF gives that a line lacks, fails and names the pin.
 *   - from the headers: the pins that exist and those that can output (soc_caps.h), the DAC
 *     (dac_channel.h);
 *   - from the tables of the IDF, linked from its soc library: the ADC (adc_channel_io_map), the
 *     RTC pins (rtc_io_num_map), the touch pads (touch_sensor_channel_io_map);
 *   - the routed capabilities follow the direction of their pin;
 *   - a capability is in one state at most;
 *   - a busy pin of a module is a pin of the chip;
 *   - a pin that exists has its name in the datasheet (GPIOn), and a mapper gives the name of a
 *     pin on its carrier, symmetric or from its table;
 *   - the values moved into this file are the ones the firmware used before.
 *   Not tested, their source is a datasheet: the pulls, the strapping pins (at risk), the pins of
 *   a module.
 *
 *   No jumper needed.  Run: pio test -e test_controller
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>
#include <stdio.h>
#include <string.h>

#include <core/system/hw/controllers/controller.h>

#include <soc/soc_caps.h>              // SOC_GPIO_VALID_GPIO_MASK, SOC_GPIO_VALID_OUTPUT_GPIO_MASK
#include <soc/dac_channel.h>           // DAC_CHANNEL_1_GPIO_NUM, DAC_CHANNEL_2_GPIO_NUM
#include <soc/adc_periph.h>            // adc_channel_io_map
#include <soc/rtc_io_periph.h>         // rtc_io_num_map
#include <soc/touch_sensor_periph.h>   // touch_sensor_channel_io_map

using namespace controller;



// =============================================================================
// FIXTURE
// =============================================================================

	/// The capabilities a pin knows, whatever their state.
static uint32_t knows(uint8_t pin)
{
	return kPins[pin].can | kPins[pin].forbid | kPins[pin].risk;
}


	/// The message of the first mismatch of a test, and the number of mismatches.
static char    s_msg[160];
static uint8_t s_fails = 0u;

static void resetFails() { s_msg[0] = '\0'; s_fails = 0u; }

static void mismatch(uint8_t pin, const char* cap, bool inTable, const char* source)
{
	if (s_fails == 0u) {
		snprintf(s_msg, sizeof(s_msg), "GPIO%u %s: table %s, %s %s",
		         pin, cap, inTable ? "has it" : "lacks it", source, inTable ? "lacks it" : "has it");
	}
	++s_fails;
}


/**
 * @brief Each pin: the table and the source agree on one capability.
 *
 * @param bit      The capability.
 * @param name     Its name, for the message.
 * @param inSource Whether the source gives it to a pin.
 * @param source   The name of the source.
 */

static void expectCap(uint32_t bit, const char* name, bool (*inSource)(uint8_t), const char* source)
{
	resetFails();

	for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
		const bool inTable = (knows(pin) & bit) != 0u;

		if (inTable != inSource(pin)) { mismatch(pin, name, inTable, source); }
	}

	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_fails, s_msg);
}


	/// The pins of one ADC unit, from the table of the IDF.
static bool onAdc(uint8_t unit, uint8_t pin)
{
	for (uint8_t ch = 0u; ch < SOC_ADC_CHANNEL_NUM(unit); ++ch) {
		if (adc_channel_io_map[unit][ch] == pin) { return true; }
	}
	return false;
}

static bool srcExists(uint8_t pin) { return (SOC_GPIO_VALID_GPIO_MASK >> pin) & 1ULL; }
static bool srcOutput(uint8_t pin) { return (SOC_GPIO_VALID_OUTPUT_GPIO_MASK >> pin) & 1ULL; }
static bool srcAdc1(uint8_t pin)   { return onAdc(0u, pin); }
static bool srcAdc2(uint8_t pin)   { return onAdc(1u, pin); }
static bool srcDac(uint8_t pin)    { return pin == DAC_CHANNEL_1_GPIO_NUM || pin == DAC_CHANNEL_2_GPIO_NUM; }
static bool srcRtc(uint8_t pin)    { return rtc_io_num_map[pin] >= 0; }

static bool srcTouch(uint8_t pin)
{
	for (uint8_t ch = 0u; ch < SOC_TOUCH_SENSOR_NUM; ++ch) {
		if (touch_sensor_channel_io_map[ch] == pin) { return true; }
	}
	return false;
}



// =============================================================================
// TESTS
// =============================================================================

	// R3: one line per pin, no gap
void test_there_is_one_line_per_pin_of_the_chip()
{
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(SOC_GPIO_PIN_COUNT, esp32::kRowCount, "lines written");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(SOC_GPIO_PIN_COUNT, kPinCount, "pins of the chip");
}


	// R3: an empty line is a pin that does not exist
void test_a_line_is_empty_exactly_when_the_pin_does_not_exist()
{
	resetFails();

	for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
		const bool inTable = knows(pin) != 0u;

		if (inTable != srcExists(pin)) { mismatch(pin, "any", inTable, "SOC_GPIO_VALID_GPIO_MASK"); }
	}

	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_fails, s_msg);
}


	// R4: a capability is in one state at most
void test_a_capability_is_in_one_state_at_most()
{
	resetFails();

	for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
		const ControllerPin& p = kPins[pin];

		if ((p.can & p.forbid) | (p.can & p.risk) | (p.forbid & p.risk)) {
			if (s_fails == 0u) { snprintf(s_msg, sizeof(s_msg), "GPIO%u: a capability in two states", pin); }
			++s_fails;
		}
	}

	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_fails, s_msg);
}


	// R7: the capabilities that come from the IDF
void test_in_matches_the_pins_of_the_chip()        { expectCap(Cap::IN,    "IN",    srcExists, "SOC_GPIO_VALID_GPIO_MASK"); }
void test_out_matches_the_output_pins_of_the_chip() { expectCap(Cap::OUT,   "OUT",   srcOutput, "SOC_GPIO_VALID_OUTPUT_GPIO_MASK"); }
void test_adc1_matches_the_map_of_the_idf()         { expectCap(Cap::ADC1,  "ADC1",  srcAdc1,   "adc_channel_io_map[0]"); }
void test_adc2_matches_the_map_of_the_idf()         { expectCap(Cap::ADC2,  "ADC2",  srcAdc2,   "adc_channel_io_map[1]"); }
void test_dac_matches_the_header()                  { expectCap(Cap::DAC,   "DAC",   srcDac,    "dac_channel.h"); }
void test_touch_matches_the_map_of_the_idf()        { expectCap(Cap::TOUCH, "TOUCH", srcTouch,  "touch_sensor_channel_io_map"); }
void test_rtc_matches_the_map_of_the_idf()          { expectCap(Cap::RTC,   "RTC",   srcRtc,    "rtc_io_num_map"); }


	// R7: a routed capability follows the direction of its pin
void test_the_routed_capabilities_follow_the_direction_of_their_pin()
{
	resetFails();

	for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
		const uint32_t k = knows(pin);

		if ((k & Cap::NEEDS_OUT) != 0u && (k & Cap::OUT) == 0u) {
			if (s_fails == 0u) { snprintf(s_msg, sizeof(s_msg), "GPIO%u: an output signal without OUT", pin); }
			++s_fails;
		}
		if ((k & Cap::NEEDS_IN) != 0u && (k & Cap::IN) == 0u) {
			if (s_fails == 0u) { snprintf(s_msg, sizeof(s_msg), "GPIO%u: an input signal without IN", pin); }
			++s_fails;
		}
	}

	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_fails, s_msg);
}


	// R5: a busy pin of a module is a pin of the chip
void test_a_busy_pin_of_a_module_is_a_pin_of_the_chip()
{
	const uint64_t busy = esp32::kWroom32E.busy;

	TEST_ASSERT_MESSAGE(busy != 0u, "the WROOM-32E takes pins");
	TEST_ASSERT_MESSAGE((busy & ~SOC_GPIO_VALID_GPIO_MASK) == 0u, "busy pins outside the chip");
}


	// R11: a pin that exists has a name, one that does not has none
void test_a_pin_has_a_name_exactly_when_it_exists()
{
	resetFails();

	for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
		const bool named = kPins[pin].infoName != nullptr;

		if (named != srcExists(pin)) { mismatch(pin, "name", named, "SOC_GPIO_VALID_GPIO_MASK"); }
	}

	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_fails, s_msg);
}


	// R11: the name of a pin is its name in the datasheet of the chip: GPIOn on this controller
void test_the_name_of_a_pin_is_its_name_in_the_datasheet()
{
	char expected[8];

	resetFails();

	for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
		if (kPins[pin].infoName == nullptr) { continue; }

		snprintf(expected, sizeof(expected), "GPIO%u", pin);
		if (strcmp(expected, kPins[pin].infoName) != 0) {
			if (s_fails == 0u) { snprintf(s_msg, sizeof(s_msg), "line %u named %s, not %s", pin, kPins[pin].infoName, expected); }
			++s_fails;
		}
	}

	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_fails, s_msg);
	TEST_ASSERT_EQUAL_STRING_MESSAGE("?", pinName(24u), "a pin that does not exist");
	TEST_ASSERT_EQUAL_STRING_MESSAGE("?", pinName(kPinCount), "a pin beyond the chip");
}


	// R11: a symmetric mapper gives the name of the chip
void test_a_symmetric_mapper_gives_the_name_of_the_chip()
{
	for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
		TEST_ASSERT_EQUAL_STRING_MESSAGE(pinName(pin), carrierName(esp32::kWroom32E, pin), "WROOM-32E, symmetric");
	}
}


	// R11: a mapper with a table gives its own names, and the name of the chip where it has none
void test_a_mapper_gives_its_own_names()
{
	static const char* const names[SOC_GPIO_PIN_COUNT] = { "BOOT" };   // GPIO0 only
	static const ControllerModule board = { .infoName = "a board", .busy = 0u, .names = names };

	TEST_ASSERT_EQUAL_STRING_MESSAGE("BOOT",  carrierName(board, 0u), "its own name");
	TEST_ASSERT_EQUAL_STRING_MESSAGE("GPIO1", carrierName(board, 1u), "no name of its own: the chip");
	TEST_ASSERT_EQUAL_STRING_MESSAGE("?",     carrierName(board, kPinCount), "a pin beyond the chip");
}


	// R8, R10: the values moved into this file are the ones the firmware used before
void test_the_moved_values_are_unchanged()
{
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(3u, kUartCount, "UartHwChannelMax and UartMaxPorts were 3");
	TEST_ASSERT_EQUAL_INT8_MESSAGE(1, kUart0TxPin, "Txd0Pin was 1");
	TEST_ASSERT_EQUAL_INT8_MESSAGE(3, kUart0RxPin, "Rxd0Pin was 3");
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(4095u, kAdcMaxCount, "ADC_MAX_COUNT was 4095");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(3.3f, kAdcFullScaleVolt, "AdcRefVoltage was 3.3 V");
}



void setup() {
	delay(2000u);
	UNITY_BEGIN();

	RUN_TEST(test_there_is_one_line_per_pin_of_the_chip);
	RUN_TEST(test_a_line_is_empty_exactly_when_the_pin_does_not_exist);
	RUN_TEST(test_a_capability_is_in_one_state_at_most);
	RUN_TEST(test_in_matches_the_pins_of_the_chip);
	RUN_TEST(test_out_matches_the_output_pins_of_the_chip);
	RUN_TEST(test_adc1_matches_the_map_of_the_idf);
	RUN_TEST(test_adc2_matches_the_map_of_the_idf);
	RUN_TEST(test_dac_matches_the_header);
	RUN_TEST(test_touch_matches_the_map_of_the_idf);
	RUN_TEST(test_rtc_matches_the_map_of_the_idf);
	RUN_TEST(test_the_routed_capabilities_follow_the_direction_of_their_pin);
	RUN_TEST(test_a_busy_pin_of_a_module_is_a_pin_of_the_chip);
	RUN_TEST(test_a_pin_has_a_name_exactly_when_it_exists);
	RUN_TEST(test_the_name_of_a_pin_is_its_name_in_the_datasheet);
	RUN_TEST(test_a_symmetric_mapper_gives_the_name_of_the_chip);
	RUN_TEST(test_a_mapper_gives_its_own_names);
	RUN_TEST(test_the_moved_values_are_unchanged);

	UNITY_END();
}

void loop() {}

// EOF test_controller.cpp
