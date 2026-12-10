/******************************************************************************
 * @file  test_chains_volvo.cpp
 * @brief The real chains of the Volvo, from the bus to the bus, on a driving scenario.
 *
 * @details The net of the move of the pipeline to signed values (WIP ComBus processors,
 *   section 5.6).  The input chains then the simulation chains run as in the main loop,
 *   on a hand-made clock (20 ms per pass), while a scripted driver moves the inputs:
 *   drive, brake, reverse while rolling, steering, dump, sub-gears, cruise, direct
 *   drive.  Every 10 passes, the outputs on the bus are compared with what the code
 *   gave when the net was made (golden.h).  The raw content of the bus must not change
 *   when the processors change what they see.
 *
 *   To make golden.h again: build with `-D E2E_RECORD` and read the `E2E,` lines.
 *
 *   No jumper needed.  Run: pio test -e test_chains_volvo
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>
#include <iterator>   // std::size

#include <combus.h>
#include <core/system/combus/combus_res.h>
#include <core/system/combus/processors/cb_time.h>
#include <core/system/combus/processors/proc_chain.h>
#include <machines/config/machines/volvo_A60H_bruder/combus/processors/input/proc_config.h>
#include <machines/config/machines/volvo_A60H_bruder/combus/processors/sim/proc_config.h>

#if !defined(E2E_RECORD)
#include "golden.h"
#endif


// =============================================================================
// 1. FIXTURE
// =============================================================================

	/// The outputs watched, in the order of the columns of golden.h.
static const AnalogComBusID kOutputs[] = {
	AnalogComBusID::THROTTLE_BUS,    AnalogComBusID::ESC_RPM_BUS,  AnalogComBusID::ESC_SPEED_BUS,
	AnalogComBusID::STEERING_BUS,    AnalogComBusID::DUMP_BUS,     AnalogComBusID::BRAKE_BUS,
	AnalogComBusID::GEAR_BUS,        AnalogComBusID::SUBGEAR_BUS,  AnalogComBusID::DRIVE_STATE_BUS,
};

static const char* const kOutputNames[] = {
	"THROTTLE_BUS", "ESC_RPM_BUS", "ESC_SPEED_BUS", "STEERING_BUS", "DUMP_BUS",
	"BRAKE_BUS", "GEAR_BUS", "SUBGEAR_BUS", "DRIVE_STATE_BUS",
};

static constexpr uint32_t kPassMs      = 20u;
static constexpr uint32_t kSampleEvery = 10u;

static uint32_t s_now    = 1000u;
static uint32_t s_pass   = 0u;
static uint32_t s_sample = 0u;


static uint32_t fakeNow(void)
{
	return s_now;
}


static void setA(AnalogComBusID id, uint16_t v)
{
	comBus.analogBus[static_cast<uint8_t>(id)].value = v;
}


static void setD(DigitalComBusID id, bool v)
{
	comBus.digitalBus[static_cast<uint8_t>(id)].value = v;
}


/** @brief Compare (or record) the outputs of this pass. */

static void sample(void)
{
#if defined(E2E_RECORD)
	Serial.print("E2E");

		// One value per watched output
	for (AnalogComBusID id : kOutputs) {
		Serial.print(',');
		Serial.print(comBus.analogBus[static_cast<uint8_t>(id)].value);
	}
	Serial.println();
#else
	TEST_ASSERT_TRUE_MESSAGE(s_sample < std::size(kGolden), "more samples than recorded");

		// Each watched output against what was recorded, to one unit
	for (size_t i = 0; i < std::size(kOutputs); ++i) {
		char msg[64];
		snprintf(msg, sizeof(msg), "sample %u (pass %u) %s", (unsigned)s_sample, (unsigned)s_pass, kOutputNames[i]);
		TEST_ASSERT_UINT16_WITHIN_MESSAGE(1u, kGolden[s_sample][i],
		                                  comBus.analogBus[static_cast<uint8_t>(kOutputs[i])].value, msg);
	}
#endif
	++s_sample;
}


/** @brief Run `passes` passes of the loop: input chains, then simulation chains. */

static void run(uint32_t passes)
{
	for (uint32_t i = 0; i < passes; ++i) {
		s_now += kPassMs;
		proc_chain_update(kInputChains, INPUT_CH_COUNT, comBus);
		proc_chain_update(kSimChannels, SIM_CH_COUNT, comBus);

			// Sample now and then
		if (++s_pass % kSampleEvery == 0u) {
			sample();
		}
	}
}


/** @brief A short press of a button: down for 5 passes, then up for 5. */

static void press(DigitalComBusID id)
{
	setD(id, true);
	run(5u);
	setD(id, false);
	run(5u);
}


// =============================================================================
// 2. SCENARIO
// =============================================================================

static constexpr uint16_t kRest    = CbusNeutral;
static constexpr uint16_t kFull    = CbusMaxVal;                       // stick fully forward
static constexpr uint16_t kBack    = 0u;                               // stick fully back
static constexpr uint16_t kHalfFwd = CbusNeutral + CbusSide / 2u;
static constexpr uint16_t kHalfRev = CbusNeutral - CbusSide / 2u;


static void throttle(uint16_t v) { setA(AnalogComBusID::THROTTLE_STICK, v); }
static void steering(uint16_t v) { setA(AnalogComBusID::STEERING_STICK, v); }
static void dump(uint16_t v)     { setA(AnalogComBusID::DUMP_STICK, v); }
static void brake(uint16_t v)    { setA(AnalogComBusID::BRAKE_STICK, v); }


void test_the_driving_scenario_gives_the_recorded_outputs(void)
{
		// 1. At rest
	throttle(kRest);
	steering(kRest);
	dump(kRest);
	brake(kRest);
	setD(DigitalComBusID::DIRECT_DRIVE, false);
	setD(DigitalComBusID::INPUTS_SAFE_INIT, true);
	run(30u);

		// 2. Steering and dump, both ways, at standstill
	steering(kFull);
	run(80u);
	steering(kBack);
	run(120u);
	steering(kHalfFwd);
	run(60u);
	steering(kRest);
	run(80u);
	dump(kFull);
	run(100u);
	dump(kBack);
	run(120u);
	dump(kRest);
	run(80u);

		// 3. Sub-gears, engaged at standstill: forward, up, down, backwards, stop, out
	press(DigitalComBusID::SUBGEAR_SET_BTN);
	throttle(kFull);
	run(100u);
	press(DigitalComBusID::GEAR_UP_BTN);
	run(60u);
	press(DigitalComBusID::GEAR_DOWN_BTN);
	run(60u);
	throttle(kBack);
	run(200u);
	throttle(kRest);
	run(250u);
	press(DigitalComBusID::SUBGEAR_SET_BTN);
	run(40u);

		// 4. Backwards from rest
	throttle(kBack);
	run(200u);
	throttle(kHalfRev);
	run(80u);
	throttle(kRest);
	run(250u);

		// 5. The brake pedal while driving backwards
	throttle(kHalfRev);
	run(150u);
	brake(kFull);
	run(60u);
	brake(kHalfFwd);
	run(30u);
	brake(kRest);
	throttle(kRest);
	run(250u);

		// 6. Direct drive: no simulation
	press(DigitalComBusID::DIRECT_DRIVE_BTN);
	throttle(kFull);
	steering(kHalfRev);
	dump(kHalfFwd);
	brake(kHalfFwd);
	run(50u);
	throttle(kBack);
	run(50u);
	throttle(kRest);
	steering(kRest);
	dump(kRest);
	brake(kRest);
	run(40u);
	press(DigitalComBusID::DIRECT_DRIVE_BTN);
	run(250u);

		// From here, normal driving forward.  The gearbox hunts between two gears and the
		// ramp stalls (a known flaw of the simulation, pinned as it is): what follows runs
		// on that behaviour.

		// 7. Forward from rest: the upshifts, then the brake pedal
	throttle(kFull);
	run(250u);
	brake(kFull);
	run(60u);
	brake(kRest);
	run(60u);

		// 8. Cruise: engage while driving, release the stick, update, brake
	throttle(kHalfFwd);
	run(100u);
	press(DigitalComBusID::CRUISE_TOGGLE_BTN);
	throttle(kRest);
	run(80u);
	throttle(kFull);
	run(40u);
	press(DigitalComBusID::CRUISE_UPDATE_BTN);
	throttle(kRest);
	run(60u);
	brake(kFull);
	run(60u);
	brake(kRest);
	run(80u);

		// 9. Reverse stick while rolling forward: reverse brake and hold
	throttle(kBack);
	run(200u);
	throttle(kRest);
	run(100u);

#if !defined(E2E_RECORD)
	TEST_ASSERT_EQUAL_UINT32(std::size(kGolden), s_sample);
#endif
}


// =============================================================================
// 3. RUNNER
// =============================================================================

void setUp(void)
{
	cb_time_set_source(fakeNow);
}


void tearDown(void)
{
	cb_time_set_source(nullptr);
}


void setup()
{
	delay(2000u);
	UNITY_BEGIN();
	RUN_TEST(test_the_driving_scenario_gives_the_recorded_outputs);
	UNITY_END();
}


void loop() {}

// EOF test_chains_volvo.cpp
