/******************************************************************************
 * @file  test_chains_volvo.cpp
 * @brief The chains of the dumper truck, from the remote to the actuators.
 *
 * @details The real chains generated from the `.cbchain` files run through the
 *   real runner of the machine (chain_runner.cpp), stage by stage, on a hand-made
 *   clock (20 ms per loop).  The tests write what the remote sends and read what
 *   the actuators get:
 *   - minimal level: the body of the chains alone, the controls move the machine directly;
 *   - simulation level: the steering and dump rams take their time, a reversal waits for the
 *     machine to stop and brakes meanwhile, the traction block runs;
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
#include <core/config/machines/dumper_truck/blocks/traction.h>   // TractionCfg, TractionIo, traction_update()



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


/** @brief `n` loops: the snapshot, the body of the chains, then the stages of the sim level. */

static void loops(uint32_t n)
{
	for (uint32_t i = 0u; i < n; ++i) {
		s_now += 20u;
		chains_begin(comBus);
		chains_body_update(comBus);
		chains_sim_update(comBus);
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


void test_minimal_the_direction_follows_the_stick_at_once(void)
{
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));     // +1

	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral - 1u, getA(AnalogComBusID::DIRECTION_BUS));     // -1, no wait

	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_minimal_a_stick_pulled_back_is_a_reverse_not_a_brake(void)
{
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(5u);
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(kBack, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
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


void test_sim_the_direction_is_the_one_the_machine_goes(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(kBack, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral - 1u, getA(AnalogComBusID::DIRECTION_BUS));

		// Released: the machine stands, and the bus says so
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_sim_a_reversal_brakes_then_waits_for_the_stop(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(10u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));

		// Pulled back at full speed: the brake cuts the demand, the machine stops
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(2u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::BRAKE_BUS) > 60000u);
	TEST_ASSERT_UINT16_WITHIN(5u, kRest, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, getA(AnalogComBusID::DIRECTION_BUS));

		// Stopped, but not for 400 ms yet: the brake is held
	loops(10u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::BRAKE_BUS) > 60000u);
	TEST_ASSERT_UINT16_WITHIN(5u, kRest, getA(AnalogComBusID::TRACTION_BUS));

		// 400 ms after the stop: the brake is released, the machine goes backward
	loops(15u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
	TEST_ASSERT_EQUAL_UINT16(kBack, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral - 1u, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_sim_a_machine_stopped_for_long_goes_the_other_way_at_once(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(5u);
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(30u);                                                   // stopped for 600 ms

	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(kBack, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
}


void test_sim_the_pedal_cuts_the_throttle(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(5u);

	setA(AnalogComBusID::BRAKE_STICK, kHalfFwd);                  // the pedal half down
	loops(1u);
	TEST_ASSERT_UINT16_WITHIN(10u, kHalfFwd, getA(AnalogComBusID::TRACTION_BUS));

	setA(AnalogComBusID::BRAKE_STICK, kFull);                     // the pedal down: the wheels stop
	loops(1u);
	TEST_ASSERT_UINT16_WITHIN(3u, kRest, getA(AnalogComBusID::TRACTION_BUS));
}


void test_sim_the_pedal_and_the_reversal_do_not_add_up(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(10u);

		// The pedal half down: alone it gives half the bus
	setA(AnalogComBusID::BRAKE_STICK, kHalfFwd);
	loops(1u);
	TEST_ASSERT_UINT16_WITHIN(2u, 32767u, getA(AnalogComBusID::BRAKE_BUS));

		// With a reversal on top: the greater of the two, never more than the bus
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(1u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::BRAKE_BUS) > 60000u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::BRAKE_BUS) <= kFull);
}


void test_sim_a_machine_that_is_not_running_forgets_the_way_it_came_from(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(10u);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));

		// Stopped by the key, the stick let go: the block starts again, with no way it came from
	setRunLevel(RunLevel::IDLE);
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(3u);
	setRunLevel(RunLevel::RUNNING);
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
	TEST_ASSERT_EQUAL_UINT16(kBack, getA(AnalogComBusID::TRACTION_BUS));
}


void test_the_traction_block_cuts_the_demand_by_the_brake_and_tells_the_direction(void)
{
	const TractionCfg cfg { .stopBand = 655u };
	TractionIo io {};

	io = { .demand = 20000, .brake = 0, .wheels = 0, .direction = 0 };
	traction_update(cfg, io);
	TEST_ASSERT_EQUAL_INT32(20000, io.wheels);
	TEST_ASSERT_EQUAL_INT32(1, io.direction);

	io = { .demand = -20000, .brake = CbusMaxVal, .wheels = 0, .direction = 0 };           // the bus at its maximum stops the wheels
	traction_update(cfg, io);
	TEST_ASSERT_EQUAL_INT32(0, io.wheels);
	TEST_ASSERT_EQUAL_INT32(0, io.direction);

	io = { .demand = 20000, .brake = CbusMaxVal / 2, .wheels = 0, .direction = 0 };        // half the brake, half the demand
	traction_update(cfg, io);
	TEST_ASSERT_INT32_WITHIN(2, 10000, io.wheels);

	io = { .demand = -655, .brake = 0, .wheels = 0, .direction = 0 };                      // within the stop band: standing
	traction_update(cfg, io);
	TEST_ASSERT_EQUAL_INT32(0, io.direction);

	io = { .demand = -656, .brake = 0, .wheels = 0, .direction = 0 };
	traction_update(cfg, io);
	TEST_ASSERT_EQUAL_INT32(-1, io.direction);
}


void test_the_blocks_run_in_the_simulation_only(void)
{
	TEST_ASSERT_EQUAL_UINT8(0u, chains_active_block_count());
	pressSimButton();
	TEST_ASSERT_EQUAL_UINT8(2u, chains_active_block_count());      // the brake of a reversal, the traction

		// With no brake, the wheels get the demand (one way only: a reversal brakes, see its own tests)
	const uint16_t positions[] = { kRest, kHalfFwd, kFull, kHalfFwd, kRest };
	for (uint16_t stick : positions) {
		setA(AnalogComBusID::THROTTLE_STICK, stick);
		loops(1u);
		TEST_ASSERT_EQUAL_UINT16(stick, getA(AnalogComBusID::TRACTION_BUS));
	}

	pressSimButton();
	TEST_ASSERT_EQUAL_UINT8(0u, chains_active_block_count());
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
	RUN_TEST(test_minimal_the_direction_follows_the_stick_at_once);
	RUN_TEST(test_minimal_a_stick_pulled_back_is_a_reverse_not_a_brake);
	RUN_TEST(test_the_horn_follows_its_button);

	RUN_TEST(test_the_button_switches_the_simulation_on_and_off);
	RUN_TEST(test_sim_the_steering_ram_takes_its_time_and_comes_back_at_once);
	RUN_TEST(test_sim_the_dump_lifts_slower_than_it_lowers);
	RUN_TEST(test_sim_the_traction_is_still_direct);
	RUN_TEST(test_sim_the_direction_is_the_one_the_machine_goes);
	RUN_TEST(test_sim_a_reversal_brakes_then_waits_for_the_stop);
	RUN_TEST(test_sim_a_machine_stopped_for_long_goes_the_other_way_at_once);
	RUN_TEST(test_sim_the_pedal_cuts_the_throttle);
	RUN_TEST(test_sim_the_pedal_and_the_reversal_do_not_add_up);
	RUN_TEST(test_sim_a_machine_that_is_not_running_forgets_the_way_it_came_from);
	RUN_TEST(test_the_traction_block_cuts_the_demand_by_the_brake_and_tells_the_direction);
	RUN_TEST(test_the_blocks_run_in_the_simulation_only);
	RUN_TEST(test_back_to_minimal_the_steering_is_immediate_again);
	RUN_TEST(test_sim_a_machine_that_is_not_running_keeps_no_simulation_state);
	RUN_TEST(test_minimal_a_machine_that_is_not_running_still_follows_the_sticks);

	UNITY_END();
}


void loop() {}

// EOF test_chains_volvo.cpp
