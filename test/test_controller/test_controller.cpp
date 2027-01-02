/******************************************************************************
 * @file test_controller.cpp
 * @brief The files of the controller (core/system/hw/controllers/), against the SoC headers.
 *
 * @details The lines of the pins are written by hand, raw, one table per chip.  This suite
 *   compares each chip with what ESP-IDF says of the family, in both directions: a capability in a
 *   line that the IDF does not give, or one the IDF gives that a line lacks, fails and names the
 *   chip and the pin.
 *   - from the headers: the pins that exist and those that can output (soc_caps.h), the DAC
 *     (dac_channel.h);
 *   - from the tables of the IDF, linked from its soc library: the ADC (adc_channel_io_map), the
 *     RTC pins (rtc_io_num_map), the touch pads (touch_sensor_channel_io_map);
 *   - the routed capabilities follow the direction of their pin;
 *   - a capability is in one state at most;
 *   - a pin that exists has its name in the datasheet (GPIOn), and a constant of that name;
 *   - a chip differs from the base of its family only on the pins of its in-package memory, all
 *     forbidden (table 2-5 of the datasheet, restated here);
 *   - the carriers: their rules, the chain (the chip, the busy pins, the names);
 *   - the values moved into these files are the ones the firmware used before.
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
#include <core/system/hw/controllers/esp32/modules/wroom32e.h>
#include <core/system/hw/controllers/esp32/modules/wroom32.h>
#include <core/system/hw/controllers/esp32/devboards/nodemcu32_38.h>

#include <soc/soc_caps.h>              // SOC_GPIO_VALID_GPIO_MASK, SOC_GPIO_VALID_OUTPUT_GPIO_MASK
#include <soc/dac_channel.h>           // DAC_CHANNEL_1_GPIO_NUM, DAC_CHANNEL_2_GPIO_NUM
#include <soc/adc_periph.h>            // adc_channel_io_map
#include <soc/rtc_io_periph.h>         // rtc_io_num_map
#include <soc/touch_sensor_periph.h>   // touch_sensor_channel_io_map

using namespace controller;



// =============================================================================
// FIXTURE
// =============================================================================

	/// The chips of the family, and the pins of their in-package memory (datasheet v5.3, table 2-5).
struct ChipCase {
	const ControllerChip* chip;
	uint64_t              memory;
};

static const ChipCase kChips[] = {
	{ &esp32::kD0wdV3,    0u },
	{ &esp32::kD0wdrh2V3, (1ULL << 6) | (1ULL << 7) | (1ULL << 8) | (1ULL << 9) | (1ULL << 10) | (1ULL << 16) },
	{ &esp32::kU4wdh,     (1ULL << 6) | (1ULL << 7) | (1ULL << 8) | (1ULL << 11) | (1ULL << 16) | (1ULL << 17) },
};
static constexpr uint8_t kChipCount = sizeof(kChips) / sizeof(kChips[0]);

	/// The capabilities a pin of a chip knows, whatever their state.
static uint32_t knows(const ControllerChip& chip, uint8_t pin)
{
	return chip.rows[pin].can | chip.rows[pin].forbid | chip.rows[pin].risk;
}


	/// The message of the first mismatch of a test, and the number of mismatches.
static char    s_msg[160];
static uint8_t s_fails = 0u;

static void resetFails() { s_msg[0] = '\0'; s_fails = 0u; }

static void fail(const ControllerChip& chip, uint8_t pin, const char* what)
{
	if (s_fails == 0u) { snprintf(s_msg, sizeof(s_msg), "%s GPIO%u: %s", chip.infoName, pin, what); }
	++s_fails;
}

static void endTest() { TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_fails, s_msg); }


/**
 * @brief Each chip, each pin: the table and the source agree on one capability.
 */

static void expectCap(uint32_t bit, const char* name, bool (*inSource)(uint8_t), const char* source)
{
	char what[96];

	resetFails();

	for (uint8_t c = 0u; c < kChipCount; ++c) {
		const ControllerChip& chip = *kChips[c].chip;

		for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
			const bool inTable = (knows(chip, pin) & bit) != 0u;

			if (inTable != inSource(pin)) {
				snprintf(what, sizeof(what), "%s: table %s, %s %s", name,
				         inTable ? "has it" : "lacks it", source, inTable ? "lacks it" : "has it");
				fail(chip, pin, what);
			}
		}
	}

	endTest();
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
// TESTS: THE CHIPS
// =============================================================================

	// R3: one line per pin, no gap
void test_every_chip_has_one_line_per_pin()
{
	resetFails();

	for (uint8_t c = 0u; c < kChipCount; ++c) {
		if (kChips[c].chip->rowCount != SOC_GPIO_PIN_COUNT && s_fails++ == 0u) {
			snprintf(s_msg, sizeof(s_msg), "%s: %u lines written, not %u", kChips[c].chip->infoName, kChips[c].chip->rowCount, SOC_GPIO_PIN_COUNT);
		}
	}

	endTest();
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(SOC_GPIO_PIN_COUNT, kPinCount, "pins of the family");
}


	// R3: an empty line is a pin that does not exist
void test_a_line_is_empty_exactly_when_the_pin_does_not_exist()
{
	resetFails();

	for (uint8_t c = 0u; c < kChipCount; ++c) {
		for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
			if ((knows(*kChips[c].chip, pin) != 0u) != srcExists(pin)) { fail(*kChips[c].chip, pin, "empty line against SOC_GPIO_VALID_GPIO_MASK"); }
		}
	}

	endTest();
}


	// R4: a capability is in one state at most
void test_a_capability_is_in_one_state_at_most()
{
	resetFails();

	for (uint8_t c = 0u; c < kChipCount; ++c) {
		for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
			const ControllerPin& p = kChips[c].chip->rows[pin];

			if ((p.can & p.forbid) | (p.can & p.risk) | (p.forbid & p.risk)) { fail(*kChips[c].chip, pin, "a capability in two states"); }
		}
	}

	endTest();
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

	for (uint8_t c = 0u; c < kChipCount; ++c) {
		for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
			const uint32_t k = knows(*kChips[c].chip, pin);

			if ((k & Cap::NEEDS_OUT) != 0u && (k & Cap::OUT) == 0u) { fail(*kChips[c].chip, pin, "an output signal without OUT"); }
			if ((k & Cap::NEEDS_IN)  != 0u && (k & Cap::IN)  == 0u) { fail(*kChips[c].chip, pin, "an input signal without IN"); }
		}
	}

	endTest();
}


	// R11: a pin that exists has its name in the datasheet, GPIOn; one that does not has none
void test_a_pin_is_named_as_in_the_datasheet()
{
	char expected[8];

	resetFails();

	for (uint8_t c = 0u; c < kChipCount; ++c) {
		for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
			const char* name = kChips[c].chip->rows[pin].infoName;

			snprintf(expected, sizeof(expected), "GPIO%u", pin);
			if ((name != nullptr) != srcExists(pin))                  { fail(*kChips[c].chip, pin, "a name against SOC_GPIO_VALID_GPIO_MASK"); }
			else if (name != nullptr && strcmp(expected, name) != 0) { fail(*kChips[c].chip, pin, "named after another pin"); }
		}
	}

	endTest();
	TEST_ASSERT_EQUAL_STRING_MESSAGE("?", pinName(24u), "a pin that does not exist");
	TEST_ASSERT_EQUAL_STRING_MESSAGE("?", pinName(kPinCount), "a pin beyond the chip");
}


	// Rb6: a constant GPIOn per pin that exists, its value the pin of that name
struct NamedPin {
	uint8_t     pin;
	const char* name;
};

#define NAMED_PIN(n) { GPIO##n, "GPIO" #n }

static const NamedPin kNamedPins[] = {
	NAMED_PIN(0),  NAMED_PIN(1),  NAMED_PIN(2),  NAMED_PIN(3),  NAMED_PIN(4),  NAMED_PIN(5),
	NAMED_PIN(6),  NAMED_PIN(7),  NAMED_PIN(8),  NAMED_PIN(9),  NAMED_PIN(10), NAMED_PIN(11),
	NAMED_PIN(12), NAMED_PIN(13), NAMED_PIN(14), NAMED_PIN(15), NAMED_PIN(16), NAMED_PIN(17),
	NAMED_PIN(18), NAMED_PIN(19), NAMED_PIN(20), NAMED_PIN(21), NAMED_PIN(22), NAMED_PIN(23),
	NAMED_PIN(25), NAMED_PIN(26), NAMED_PIN(27),
	NAMED_PIN(32), NAMED_PIN(33), NAMED_PIN(34), NAMED_PIN(35), NAMED_PIN(36), NAMED_PIN(37),
	NAMED_PIN(38), NAMED_PIN(39),
};

#undef NAMED_PIN

void test_a_pin_constant_is_the_pin_of_its_name()
{
	uint64_t seen = 0u;

	resetFails();

	for (const NamedPin& p : kNamedPins) {
		if (p.pin >= kPinCount || kPins[p.pin].infoName == nullptr || strcmp(kPins[p.pin].infoName, p.name) != 0) {
			if (s_fails++ == 0u) { snprintf(s_msg, sizeof(s_msg), "%s = %u: not the pin of that name", p.name, p.pin); }
		}
		else if ((seen >> p.pin) & 1ULL) {
			if (s_fails++ == 0u) { snprintf(s_msg, sizeof(s_msg), "%s: two constants for one pin", p.name); }
		}
		seen |= 1ULL << p.pin;
	}

	endTest();
	TEST_ASSERT_MESSAGE(seen == SOC_GPIO_VALID_GPIO_MASK, "a pin that exists without its constant");
}


	// R12: a chip is the base of its family but for its in-package memory, every capability forbidden
void test_a_chip_differs_from_the_base_only_by_its_in_package_memory()
{
	const ControllerChip& base = esp32::kD0wdV3;

	resetFails();

	for (uint8_t c = 0u; c < kChipCount; ++c) {
		const ControllerChip& chip = *kChips[c].chip;

		for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
			const ControllerPin& p = chip.rows[pin];
			const ControllerPin& b = base.rows[pin];

			if ((kChips[c].memory >> pin) & 1ULL) {
				if (p.can != 0u || p.risk != 0u || p.forbid != knows(base, pin)) { fail(chip, pin, "its in-package memory, not all forbidden"); }
			}
			else if (p.can != b.can || p.forbid != b.forbid || p.risk != b.risk) {
				fail(chip, pin, "differs from the D0WD-V3 off its in-package memory");
			}
		}
	}

	endTest();
}



// =============================================================================
// TESTS: THE CARRIERS
// =============================================================================

	/// Fake carriers: what the rules must refuse, and a chain to resolve.
static const char* const kModNames[SOC_GPIO_PIN_COUNT] = { "IO0", "TXD0" };   // GPIO0, GPIO1
static const char* const kDevNames[SOC_GPIO_PIN_COUNT] = { "BOOT" };          // GPIO0

static constexpr ControllerCarrier kFakeModule     = { "a module",          CarrierKind::MODULE,   nullptr,                &esp32::kD0wdV3, 1ULL << 6, kModNames };
static constexpr ControllerCarrier kDevOnModule    = { "a devboard",        CarrierKind::DEVBOARD, &kFakeModule,           nullptr,         1ULL << 2, kDevNames };
static constexpr ControllerCarrier kDevOnChip      = { "a bare devboard",   CarrierKind::DEVBOARD, nullptr,                &esp32::kU4wdh,  0u,        nullptr };
static constexpr ControllerCarrier kModOnModule    = { "a module on a module", CarrierKind::MODULE, &esp32::kWroom32E,     nullptr,         0u,        nullptr };
static constexpr ControllerCarrier kModNoChip      = { "a module, no chip", CarrierKind::MODULE,   nullptr,                nullptr,         0u,        nullptr };
static constexpr ControllerCarrier kDevOnBoth      = { "a devboard on both", CarrierKind::DEVBOARD, &esp32::kWroom32E,     &esp32::kD0wdV3, 0u,        nullptr };
static constexpr ControllerCarrier kDevOnNothing   = { "a devboard on nothing", CarrierKind::DEVBOARD, nullptr,            nullptr,         0u,        nullptr };
static constexpr ControllerCarrier kDevOnDev       = { "a devboard on a devboard", CarrierKind::DEVBOARD, &kDevOnModule,   nullptr,         0u,        nullptr };
static constexpr ControllerCarrier kBusyOutside    = { "busy beyond",       CarrierKind::MODULE,   nullptr,                &esp32::kD0wdV3, 1ULL << 24, nullptr };


	// R12: the carriers of the project are right
void test_the_carriers_of_the_project_are_right()
{
	TEST_ASSERT_NULL_MESSAGE(carrierProblem(esp32::kWroom32E), "WROOM-32E");
	TEST_ASSERT_TRUE_MESSAGE(chipOf(esp32::kWroom32E) == &esp32::kD0wdV3, "the chip of the WROOM-32E");
	TEST_ASSERT_NULL_MESSAGE(carrierProblem(esp32::kWroom32), "WROOM-32");
	TEST_ASSERT_TRUE_MESSAGE(chipOf(esp32::kWroom32) == &esp32::kD0wdV3, "the chip of the WROOM-32");
	TEST_ASSERT_NULL_MESSAGE(carrierProblem(esp32::kNodeMcu32_38), "NodeMCU-32 38 pins");
	TEST_ASSERT_TRUE_MESSAGE(chipOf(esp32::kNodeMcu32_38) == &esp32::kD0wdV3, "the chip of the NodeMCU-32 38 pins");
	TEST_ASSERT_NULL_MESSAGE(carrierProblem(kDevOnModule), "a devboard on a module");
	TEST_ASSERT_NULL_MESSAGE(carrierProblem(kDevOnChip), "a devboard on a chip");
}


	// R12: a module sits on a chip; a devboard on a module or a chip, never on a devboard
void test_the_rules_of_the_carriers_refuse_the_wrong_ones()
{
	TEST_ASSERT_EQUAL_STRING("a module sits on a chip, and on nothing else", carrierProblem(kModOnModule));
	TEST_ASSERT_EQUAL_STRING("a module sits on a chip, and on nothing else", carrierProblem(kModNoChip));
	TEST_ASSERT_EQUAL_STRING("a devboard sits on a module or on a chip, exactly one of the two", carrierProblem(kDevOnBoth));
	TEST_ASSERT_EQUAL_STRING("a devboard sits on a module or on a chip, exactly one of the two", carrierProblem(kDevOnNothing));
	TEST_ASSERT_EQUAL_STRING("a devboard sits on a module, never on another devboard", carrierProblem(kDevOnDev));
	TEST_ASSERT_EQUAL_STRING("busy pins outside its chip", carrierProblem(kBusyOutside));
}


	// R12: along the chain, a pin is busy when one level takes it
void test_a_pin_is_busy_when_one_level_of_the_chain_takes_it()
{
	TEST_ASSERT_TRUE_MESSAGE(chipOf(kDevOnModule) == &esp32::kD0wdV3, "the chip of a devboard on a module");
	TEST_ASSERT_TRUE_MESSAGE(isBusy(kDevOnModule, 2u),  "taken by the devboard");
	TEST_ASSERT_TRUE_MESSAGE(isBusy(kDevOnModule, 6u),  "taken by its module");
	TEST_ASSERT_FALSE_MESSAGE(isBusy(kDevOnModule, 4u), "taken by nobody");
	TEST_ASSERT_TRUE_MESSAGE(isBusy(kDevOnChip, 17u),   "taken by the in-package flash of the U4WDH");
	TEST_ASSERT_FALSE_MESSAGE(isBusy(kDevOnChip, 9u),   "free on the U4WDH");
	TEST_ASSERT_TRUE_MESSAGE(isBusy(kDevOnChip, 24u),   "a pin that does not exist");
	TEST_ASSERT_TRUE_MESSAGE(isBusy(esp32::kWroom32E, 37u), "not led out by the WROOM-32E");
	TEST_ASSERT_TRUE_MESSAGE(isBusy(esp32::kNodeMcu32_38, 9u),  "led out as SD2, wired to the flash of its module");
	TEST_ASSERT_FALSE_MESSAGE(isBusy(esp32::kNodeMcu32_38, 2u), "the LED: at risk on the chip, not busy");
}


	// R11, R12: the name of a pin is the one of the nearest level that names it, else the chip
void test_a_pin_takes_the_name_of_the_nearest_level()
{
	TEST_ASSERT_EQUAL_STRING_MESSAGE("BOOT",  carrierName(kDevOnModule, 0u), "named by the devboard");
	TEST_ASSERT_EQUAL_STRING_MESSAGE("TXD0",  carrierName(kDevOnModule, 1u), "named by its module");
	TEST_ASSERT_EQUAL_STRING_MESSAGE("GPIO3", carrierName(kDevOnModule, 3u), "named by nobody: the chip");
	TEST_ASSERT_EQUAL_STRING_MESSAGE("?",     carrierName(kDevOnModule, kPinCount), "a pin beyond the chip");

	for (uint8_t pin = 0u; pin < kPinCount; ++pin) {
		TEST_ASSERT_EQUAL_STRING_MESSAGE(pinName(pin), carrierName(esp32::kWroom32E, pin), "WROOM-32E, symmetric");
		TEST_ASSERT_EQUAL_STRING_MESSAGE(pinName(pin), carrierName(esp32::kNodeMcu32_38, pin), "NodeMCU-32 38 pins, symmetric");
	}
}



// =============================================================================
// TESTS: THE MOVED VALUES
// =============================================================================

	// R8, R10: the values moved into these files are the ones the firmware used before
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

	RUN_TEST(test_every_chip_has_one_line_per_pin);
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
	RUN_TEST(test_a_pin_is_named_as_in_the_datasheet);
	RUN_TEST(test_a_pin_constant_is_the_pin_of_its_name);
	RUN_TEST(test_a_chip_differs_from_the_base_only_by_its_in_package_memory);
	RUN_TEST(test_the_carriers_of_the_project_are_right);
	RUN_TEST(test_the_rules_of_the_carriers_refuse_the_wrong_ones);
	RUN_TEST(test_a_pin_is_busy_when_one_level_of_the_chain_takes_it);
	RUN_TEST(test_a_pin_takes_the_name_of_the_nearest_level);
	RUN_TEST(test_the_moved_values_are_unchanged);

	UNITY_END();
}

void loop() {}

// EOF test_controller.cpp
