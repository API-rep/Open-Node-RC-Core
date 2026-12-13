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
static constexpr uint16_t kPullBack = CbusNeutral - CbusSide * 85u / 100u;   // pulled back, short of the emergency (90 %)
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


/** @brief The stick full forward long enough for the wheels to reach it: 100 steps of 50 ms, with room. */

static void reachFullSpeed(void)
{
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(300u);
}


void test_sim_the_wheels_take_their_time_to_reach_the_demand(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(10u);                                                   // 200 ms: a few steps of 1 %

	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) > kRest + 300u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kRest + 3000u);

	loops(300u);                                                  // 6 s: there
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_sim_a_released_stick_lets_the_wheels_roll_to_a_stop(void)
{
	pressSimButton();
	reachFullSpeed();

	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(20u);                                                   // 400 ms of free wheel: 8 steps of 1 %
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) > kHalfFwd);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kFull);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));

	loops(300u);
	TEST_ASSERT_EQUAL_UINT16(kRest, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, getA(AnalogComBusID::DIRECTION_BUS));      // standing: the bus says so
}


void test_sim_the_direction_is_the_one_the_machine_goes(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(10u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kRest);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral - 1u, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_sim_a_reversal_brakes_then_waits_for_the_neutral(void)
{
	pressSimButton();
	reachFullSpeed();
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));

		// Pulled back (not to the extreme) at full speed: the brake is on, the machine is still rolling
	setA(AnalogComBusID::THROTTLE_STICK, kPullBack);
	loops(2u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::BRAKE_BUS) > 50000u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::BRAKE_BUS) < kFull);                // not an emergency
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) > kHalfFwd);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));

		// The wheels have stopped: the brake is held in full, however long the stick stays pulled
	loops(100u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::BRAKE_BUS));
	TEST_ASSERT_UINT16_WITHIN(5u, kRest, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, getA(AnalogComBusID::DIRECTION_BUS));

		// Through the neutral: released; pulled again, the machine goes backward
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(3u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
	setA(AnalogComBusID::THROTTLE_STICK, kPullBack);
	loops(40u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kRest - 1000u);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral - 1u, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_sim_an_extreme_pull_is_an_emergency_brake_that_needs_the_neutral(void)
{
	pressSimButton();
	reachFullSpeed();

		// Pulled to the extreme: the whole brake at once
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(2u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::BRAKE_BUS));

		// Stopped, and held however long: the stick has not passed 0
	loops(100u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::BRAKE_BUS));
	TEST_ASSERT_UINT16_WITHIN(5u, kRest, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, getA(AnalogComBusID::DIRECTION_BUS));

		// Eased off, not at neutral: still held
	setA(AnalogComBusID::THROTTLE_STICK, kPullBack);
	loops(3u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::BRAKE_BUS));
	TEST_ASSERT_UINT16_WITHIN(5u, kRest, getA(AnalogComBusID::TRACTION_BUS));

		// Through the neutral: released, and the other way is free
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(3u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(20u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kRest);
}


void test_sim_a_machine_stopped_for_long_goes_the_other_way_at_once(void)
{
	pressSimButton();
	reachFullSpeed();
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(300u);                                                  // rolled to a stop, then stood for a second

	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(3u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
	loops(10u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kRest);
}


void test_sim_the_pedal_stops_the_wheels(void)
{
	pressSimButton();
	reachFullSpeed();

	setA(AnalogComBusID::BRAKE_STICK, kFull);                     // the pedal down
	loops(30u);
	TEST_ASSERT_UINT16_WITHIN(5u, kRest, getA(AnalogComBusID::TRACTION_BUS));
}


void test_sim_the_pedal_and_the_reversal_do_not_add_up(void)
{
	pressSimButton();
	reachFullSpeed();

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
	loops(100u);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));

		// Stopped by the key, the stick let go: the blocks start again, with no way it came from
	setRunLevel(RunLevel::IDLE);
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(3u);
	setRunLevel(RunLevel::RUNNING);
	setA(AnalogComBusID::THROTTLE_STICK, kBack);
	loops(10u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kRest);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral - 1u, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_sim_a_machine_that_enters_the_simulation_moving_does_not_jump(void)
{
	setA(AnalogComBusID::THROTTLE_STICK, kHalfFwd);               // minimal: the wheels follow the stick at once
	loops(5u);
	TEST_ASSERT_EQUAL_UINT16(kHalfFwd, getA(AnalogComBusID::TRACTION_BUS));

	pressSimButton();                                             // into the simulation, the stick still held
	TEST_ASSERT_UINT16_WITHIN(700u, kHalfFwd, getA(AnalogComBusID::TRACTION_BUS));
}


// ----- the traction block alone ------------------------------------------------

static const TractionCfg kInertia { .stopBand = 655u, .stepMs = 50u, .accelStep = 328u, .coastStep = 328u,
                                    .brakeStep = 3277u, .massPct = 100u };


/** @brief One call of the block at an hour; the clock is the one of the tests. */

static TractionIo tractionAt(TractionState& st, uint32_t nowMs, int32_t demand, int32_t brake,
                             const TractionCfg& cfg = kInertia)
{
	TractionIo io { .demand = demand, .brake = brake, .wheels = 0, .direction = 0 };

	s_now = nowMs;
	traction_update(cfg, st, io);

	return io;
}


void test_the_traction_block_takes_the_demand_at_its_first_call(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	TEST_ASSERT_EQUAL_INT32(20000, tractionAt(st, t0, 20000, 0).wheels);        // no jump from nothing
}


void test_the_traction_block_moves_one_step_every_50_ms(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(0,   tractionAt(st, t0 + 10u, 20000, 0).wheels);     // not yet
	TEST_ASSERT_EQUAL_INT32(0,   tractionAt(st, t0 + 49u, 20000, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(328, tractionAt(st, t0 + 50u, 20000, 0).wheels);     // 1 %
	TEST_ASSERT_EQUAL_INT32(328, tractionAt(st, t0 + 90u, 20000, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(656, tractionAt(st, t0 + 100u, 20000, 0).wheels);
	s_now = t0 + 200u;
}


void test_the_traction_block_stops_at_the_demand(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(328,  tractionAt(st, t0 + 50u,  1000, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(656,  tractionAt(st, t0 + 100u, 1000, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(984,  tractionAt(st, t0 + 150u, 1000, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(1000, tractionAt(st, t0 + 200u, 1000, 0).wheels);    // no overshoot
	TEST_ASSERT_EQUAL_INT32(1000, tractionAt(st, t0 + 250u, 1000, 0).wheels);
	s_now = t0 + 300u;
}


void test_the_traction_block_rolls_on_a_free_wheel_when_the_demand_falls(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 10000, 0);                                                // at 10000
	TEST_ASSERT_EQUAL_INT32(9672, tractionAt(st, t0 + 50u, 0, 0).wheels);        // 1 % per step
	TEST_ASSERT_EQUAL_INT32(9344, tractionAt(st, t0 + 100u, 0, 0).wheels);
	s_now = t0 + 200u;
}


void test_the_traction_block_brakes_harder_with_the_brake(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 10000, 0);
	TEST_ASSERT_EQUAL_INT32(10000 - 328 - 3277, tractionAt(st, t0 + 50u, 0, CbusMaxVal).wheels);    // coast + the full brake
	s_now = t0 + 100u;
}


void test_the_traction_block_does_not_accelerate_against_the_full_brake(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(0, tractionAt(st, t0 + 500u, 20000, CbusMaxVal).wheels);   // the brake cuts the demand
	s_now = t0 + 600u;
}


void test_the_traction_block_crosses_zero_to_go_the_other_way(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 500, 0);                                                   // at 500
	TEST_ASSERT_EQUAL_INT32(172,  tractionAt(st, t0 + 50u,  -20000, 0).wheels);   // slows
	TEST_ASSERT_EQUAL_INT32(0,    tractionAt(st, t0 + 100u, -20000, 0).wheels);   // stops, does not cross in one step
	TEST_ASSERT_EQUAL_INT32(-328, tractionAt(st, t0 + 150u, -20000, 0).wheels);   // then gains speed the other way
	s_now = t0 + 200u;
}


void test_the_traction_block_divides_its_steps_by_the_mass(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};
	TractionCfg    heavy = kInertia;

	heavy.massPct = 200u;                                                         // twice the mass
	tractionAt(st, t0, 0, 0, heavy);
	TEST_ASSERT_EQUAL_INT32(164, tractionAt(st, t0 + 50u, 20000, 0, heavy).wheels);
	s_now = t0 + 100u;
}


void test_the_traction_block_tells_the_direction_the_wheels_go(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	TEST_ASSERT_EQUAL_INT32(0,  tractionAt(st, t0, 655, 0).direction);            // within the stop band
	TractionState  st2 {};
	TEST_ASSERT_EQUAL_INT32(1,  tractionAt(st2, t0, 656, 0).direction);
	TractionState  st3 {};
	TEST_ASSERT_EQUAL_INT32(-1, tractionAt(st3, t0, -656, 0).direction);
	TractionState  st4 {};
	TEST_ASSERT_EQUAL_INT32(0,  tractionAt(st4, t0, -655, 0).direction);
}


void test_the_traction_block_catches_up_no_more_than_8_steps(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(8 * 328, tractionAt(st, t0 + 10000u, 30000, 0).wheels);   // a long stall: not a jump
	s_now = t0 + 10100u;
}


void test_the_traction_block_across_the_wrap_of_millis(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, 0xFFFFFFE0u, 0, 0);
	TEST_ASSERT_EQUAL_INT32(0,   tractionAt(st, 0xFFFFFFF0u, 20000, 0).wheels);        // 16 ms
	TEST_ASSERT_EQUAL_INT32(328, tractionAt(st, 0x00000020u, 20000, 0).wheels);        // 64 ms, the clock has wrapped
	s_now = t0 + 1000u;
}


void test_the_blocks_run_in_the_simulation_only(void)
{
	TEST_ASSERT_EQUAL_UINT8(0u, chains_active_block_count());
	pressSimButton();
	TEST_ASSERT_EQUAL_UINT8(2u, chains_active_block_count());      // the brake of a reversal, the traction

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
	RUN_TEST(test_sim_the_wheels_take_their_time_to_reach_the_demand);
	RUN_TEST(test_sim_a_released_stick_lets_the_wheels_roll_to_a_stop);
	RUN_TEST(test_sim_the_direction_is_the_one_the_machine_goes);
	RUN_TEST(test_sim_a_reversal_brakes_then_waits_for_the_neutral);
	RUN_TEST(test_sim_an_extreme_pull_is_an_emergency_brake_that_needs_the_neutral);
	RUN_TEST(test_sim_a_machine_stopped_for_long_goes_the_other_way_at_once);
	RUN_TEST(test_sim_the_pedal_stops_the_wheels);
	RUN_TEST(test_sim_the_pedal_and_the_reversal_do_not_add_up);
	RUN_TEST(test_sim_a_machine_that_is_not_running_forgets_the_way_it_came_from);
	RUN_TEST(test_sim_a_machine_that_enters_the_simulation_moving_does_not_jump);
	RUN_TEST(test_the_traction_block_takes_the_demand_at_its_first_call);
	RUN_TEST(test_the_traction_block_moves_one_step_every_50_ms);
	RUN_TEST(test_the_traction_block_stops_at_the_demand);
	RUN_TEST(test_the_traction_block_rolls_on_a_free_wheel_when_the_demand_falls);
	RUN_TEST(test_the_traction_block_brakes_harder_with_the_brake);
	RUN_TEST(test_the_traction_block_does_not_accelerate_against_the_full_brake);
	RUN_TEST(test_the_traction_block_crosses_zero_to_go_the_other_way);
	RUN_TEST(test_the_traction_block_divides_its_steps_by_the_mass);
	RUN_TEST(test_the_traction_block_tells_the_direction_the_wheels_go);
	RUN_TEST(test_the_traction_block_catches_up_no_more_than_8_steps);
	RUN_TEST(test_the_traction_block_across_the_wrap_of_millis);
	RUN_TEST(test_the_blocks_run_in_the_simulation_only);
	RUN_TEST(test_back_to_minimal_the_steering_is_immediate_again);
	RUN_TEST(test_sim_a_machine_that_is_not_running_keeps_no_simulation_state);
	RUN_TEST(test_minimal_a_machine_that_is_not_running_still_follows_the_sticks);

	UNITY_END();
}


void loop() {}

// EOF test_chains_volvo.cpp
