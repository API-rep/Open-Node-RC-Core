/******************************************************************************
 * @file  test_chains_volvo.cpp
 * @brief The chains of the dumper truck, from the remote to the actuators.
 *
 * @details The real chains generated from the `.cbchain` files run through the
 *   real runner of the machine (chain_runner.cpp), stage by stage, on a hand-made
 *   clock (20 ms per loop).  The tests write what the remote sends and read what
 *   the actuators get:
 *   - minimal level: the processing alone, the controls move the machine directly;
 *   - simulation level: the steering and dump rams take their time;
 *   - the switch between the two;
 *   - a machine that is not running keeps no simulation state.
 *
 *   No jumper needed.  Run: pio test -e test_chains_volvo
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>

#include <combus.h>
#include <core/system/combus/combus_res.h>
#include <core/system/combus/processors/cb_time.h>
#include <machines/system/chain_runner.h>



// =============================================================================
// 1. FIXTURE
// =============================================================================

static constexpr uint16_t kRest    = CbusNeutral;
static constexpr uint16_t kFull    = CbusMaxVal;
static constexpr uint16_t kBack    = 0u;
static constexpr uint16_t kHalfFwd = CbusNeutral + CbusSide / 2u;
static constexpr uint16_t kHalfRev = CbusNeutral - CbusSide / 2u;

static uint32_t s_now = 1000u;


static uint32_t fakeNow(void)
{
	return s_now;
}


static void setA(AnalogComBusID id, uint16_t v)
{
	comBus.analogBus[static_cast<uint8_t>(id)].value = v;
}


static uint16_t getA(AnalogComBusID id)
{
	return comBus.analogBus[static_cast<uint8_t>(id)].value;
}


static void setD(DigitalComBusID id, bool v)
{
	comBus.digitalBus[static_cast<uint8_t>(id)].value = v;
}


static bool getD(DigitalComBusID id)
{
	return comBus.digitalBus[static_cast<uint8_t>(id)].value;
}


/** @brief `n` loops: the snapshot, the processing stage, then the simulation stage. */

static void loops(uint32_t n)
{
	for (uint32_t i = 0u; i < n; ++i) {
		s_now += 20u;
		chains_begin(comBus);
		chains_processing_update(comBus);
		chains_simulation_update(comBus);
	}
}


static void setRunLevel(RunLevel level)
{
	setA(AnalogComBusID::RUNLEVEL, static_cast<uint16_t>(level));
}


/** @brief A short press of the simulation button. */

static void pressSimButton(void)
{
	setD(DigitalComBusID::DIRECT_DRIVE_BTN, true);
	loops(3u);
	setD(DigitalComBusID::DIRECT_DRIVE_BTN, false);
	loops(3u);
}


void setUp(void)
{
	cb_time_set_source(fakeNow);
	setRunLevel(RunLevel::RUNNING);

		// The remote at rest, the minimal level
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	setA(AnalogComBusID::STEERING_STICK, kRest);
	setA(AnalogComBusID::DUMP_STICK,     kRest);
	setA(AnalogComBusID::BRAKE_STICK,    kRest);
	setD(DigitalComBusID::DIRECT_DRIVE_BTN, false);

		// Check that the previous test did not leave the simulation on
	if (getD(DigitalComBusID::SIM_ENABLE_CTRL)) {
		pressSimButton();
	}

	loops(100u);
}


void tearDown(void)
{
	cb_time_set_source(nullptr);
}



// =============================================================================
// 2. MINIMAL LEVEL
// =============================================================================

void test_minimal_the_wheels_get_exactly_what_the_stick_says(void)
{
	const uint16_t positions[] = { kBack, kHalfRev, kRest, kHalfFwd, kFull };

	for (uint16_t stick : positions) {
		setA(AnalogComBusID::THROTTLE_STICK, stick);
		loops(1u);
		TEST_ASSERT_EQUAL_UINT16(stick, getA(AnalogComBusID::TRACTION_BUS));
	}
}


void test_minimal_the_steering_and_the_dump_follow_at_once(void)
{
	setA(AnalogComBusID::STEERING_STICK, kFull);
	setA(AnalogComBusID::DUMP_STICK,     kHalfRev);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(kFull,    getA(AnalogComBusID::STEERING_BUS));
	TEST_ASSERT_EQUAL_UINT16(kHalfRev, getA(AnalogComBusID::DUMP_BUS));
}


void test_the_horn_follows_its_button(void)
{
	setD(DigitalComBusID::HORN_BTN, true);
	loops(1u);
	TEST_ASSERT_TRUE(getD(DigitalComBusID::HORN_BUS));

	setD(DigitalComBusID::HORN_BTN, false);
	loops(1u);
	TEST_ASSERT_FALSE(getD(DigitalComBusID::HORN_BUS));
}


void test_the_brake_goes_from_released_to_full(void)
{
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));

	setA(AnalogComBusID::BRAKE_STICK, kHalfFwd);
	loops(1u);
	TEST_ASSERT_UINT16_WITHIN(2u, 32767u, getA(AnalogComBusID::BRAKE_BUS));

	setA(AnalogComBusID::BRAKE_STICK, kFull);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(65535u, getA(AnalogComBusID::BRAKE_BUS));
}



// =============================================================================
// 3. SIMULATION LEVEL
// =============================================================================

void test_the_button_switches_the_simulation_on_and_off(void)
{
	TEST_ASSERT_FALSE(getD(DigitalComBusID::SIM_ENABLE_CTRL));
	pressSimButton();
	TEST_ASSERT_TRUE(getD(DigitalComBusID::SIM_ENABLE_CTRL));
	pressSimButton();
	TEST_ASSERT_FALSE(getD(DigitalComBusID::SIM_ENABLE_CTRL));
}


void test_sim_the_steering_ram_takes_its_time_and_comes_back_at_once(void)
{
	pressSimButton();
	setA(AnalogComBusID::STEERING_STICK, kFull);
	loops(3u);

		// On its way: moved, not there yet
	TEST_ASSERT_TRUE(getA(AnalogComBusID::STEERING_BUS) > kRest);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::STEERING_BUS) < kHalfFwd);

		// 5 % of one side every 20 ms: there in about 20 steps
	loops(40u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::STEERING_BUS));

	setA(AnalogComBusID::STEERING_STICK, kRest);
	loops(2u);
	TEST_ASSERT_EQUAL_UINT16(kRest, getA(AnalogComBusID::STEERING_BUS));
}


void test_sim_the_dump_lifts_slower_than_it_lowers(void)
{
	pressSimButton();
	setA(AnalogComBusID::DUMP_STICK, kFull);
	loops(20u);
	const int32_t lifted = static_cast<int32_t>(getA(AnalogComBusID::DUMP_BUS)) - CbusNeutral;

	setA(AnalogComBusID::DUMP_STICK, kRest);
	loops(3u);
	setA(AnalogComBusID::DUMP_STICK, kBack);
	loops(20u);
	const int32_t lowered = static_cast<int32_t>(CbusNeutral) - getA(AnalogComBusID::DUMP_BUS);

	TEST_ASSERT_TRUE(lifted > 0);
	TEST_ASSERT_TRUE(lowered > lifted);
}


void test_sim_the_traction_is_still_direct(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::TRACTION_BUS));
}


void test_the_traction_module_runs_in_the_simulation_only(void)
{
	TEST_ASSERT_EQUAL_UINT8(0u, chains_active_module_count());
	pressSimButton();
	TEST_ASSERT_EQUAL_UINT8(1u, chains_active_module_count());

		// It copies the demand to the wheels, both ways
	const uint16_t positions[] = { kBack, kHalfRev, kRest, kHalfFwd, kFull };
	for (uint16_t stick : positions) {
		setA(AnalogComBusID::THROTTLE_STICK, stick);
		loops(1u);
		TEST_ASSERT_EQUAL_UINT16(stick, getA(AnalogComBusID::TRACTION_BUS));
	}

	pressSimButton();
	TEST_ASSERT_EQUAL_UINT8(0u, chains_active_module_count());
}


void test_back_to_minimal_the_steering_is_immediate_again(void)
{
	pressSimButton();
	pressSimButton();
	setA(AnalogComBusID::STEERING_STICK, kFull);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::STEERING_BUS));
}


void test_sim_a_machine_that_is_not_running_keeps_no_simulation_state(void)
{
	pressSimButton();
	setRunLevel(RunLevel::IDLE);
	setA(AnalogComBusID::STEERING_STICK, kFull);
	loops(40u);

		// The ram never leaves the straight position while the machine is not running
	TEST_ASSERT_EQUAL_UINT16(kRest, getA(AnalogComBusID::STEERING_BUS));

		// Running again: it starts from straight and takes its time
	setRunLevel(RunLevel::RUNNING);
	loops(3u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::STEERING_BUS) > kRest);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::STEERING_BUS) < kHalfFwd);
}


void test_minimal_a_machine_that_is_not_running_still_follows_the_sticks(void)
{
	setRunLevel(RunLevel::IDLE);
	setA(AnalogComBusID::STEERING_STICK, kFull);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::STEERING_BUS));
}



// =============================================================================
// 4. RUNNER
// =============================================================================

void setup()
{
	delay(2000u);
	UNITY_BEGIN();

	RUN_TEST(test_minimal_the_wheels_get_exactly_what_the_stick_says);
	RUN_TEST(test_minimal_the_steering_and_the_dump_follow_at_once);
	RUN_TEST(test_the_brake_goes_from_released_to_full);
	RUN_TEST(test_the_horn_follows_its_button);

	RUN_TEST(test_the_button_switches_the_simulation_on_and_off);
	RUN_TEST(test_sim_the_steering_ram_takes_its_time_and_comes_back_at_once);
	RUN_TEST(test_sim_the_dump_lifts_slower_than_it_lowers);
	RUN_TEST(test_sim_the_traction_is_still_direct);
	RUN_TEST(test_the_traction_module_runs_in_the_simulation_only);
	RUN_TEST(test_back_to_minimal_the_steering_is_immediate_again);
	RUN_TEST(test_sim_a_machine_that_is_not_running_keeps_no_simulation_state);
	RUN_TEST(test_minimal_a_machine_that_is_not_running_still_follows_the_sticks);

	UNITY_END();
}


void loop() {}

// EOF test_chains_volvo.cpp
