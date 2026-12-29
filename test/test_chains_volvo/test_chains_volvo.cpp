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
#include <core/config/machines/dumper_truck/blocks/sim_switch.h>   // SimSwitchCfg, SimSwitchIo, sim_switch_update()
#include <core/system/modules/traction/traction.h>               // TractionCfg, TractionIo, traction_update()
#include <core/system/modules/traction/drivetrain.h>             // the gears, the torque, the converter
#include <core/system/modules/traction/engine.h>                 // EngineCfg, EngineIo, engine_update()
#include <core/system/modules/traction/cruise.h>                 // CruiseCfg, CruiseIo, cruise_update()
#include <core/system/modules/traction/subgear.h>                // SubGearCfg, SubGearState, SubGearIo, subgear_update()
#include <core/system/modules/light/light_switch.h>              // LightSwitchCfg, LightSwitchIo, light_switch_update()
#include <core/system/modules/light/light_toggle.h>              // LightToggleCfg, LightToggleIo, light_toggle_update()
#include <core/system/modules/light/light_flasher.h>             // LightFlasherCfg, LightFlasherIo, light_flasher_update()
#include <core/system/modules/light/light_beacon.h>              // LightBeaconCfg, LightBeaconIo, light_beacon_update()
#include <core/config/drivetrain/engines/volvo_d16.h>            // kEngineVolvoD16: the figures under test
#include <core/config/drivetrain/gearboxes/allison_6630.h>       // kGearboxAllison6630

	/// The drivetrain of the dumper under test: the Volvo A60H, and its figures.
static const DrivetrainProfile& kA60H = drivetrain_profile(Drivetrain::VOLVO_A60H);

static constexpr int32_t kIdleRpm      = kEngineVolvoD16.idleRpm;
static constexpr int32_t kPeakRpm      = kEngineVolvoD16.peakRpm;
static constexpr int32_t kPeakEndRpm   = kEngineVolvoD16.peakEndRpm;
static constexpr int32_t kRatedRpm     = kEngineVolvoD16.ratedRpm;
static constexpr int32_t kGovernorRpm  = kEngineVolvoD16.governorRpm;
static constexpr int32_t kStallRpm     = kEngineVolvoD16.stallRpm;
static constexpr int32_t kGearCount    = kGearboxAllison6630.gearCount;
static constexpr int32_t kReverseCount = kGearboxAllison6630.reverseCount;
#include <defs/machines_defs.h>                                    // RunLevel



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
	setD(DigitalComBusID::CRUISE_TOGGLE_BTN, false);
	setD(DigitalComBusID::SUBGEAR_SET_BTN,   false);
	setD(DigitalComBusID::GEAR_UP_BTN,       false);
	setD(DigitalComBusID::GEAR_DOWN_BTN,     false);
	setD(DigitalComBusID::CRUISE_UP_BTN,     false);
	setD(DigitalComBusID::CRUISE_DOWN_BTN,   false);
	loops(3u);
}


void setUp(void)
{
	cb_time_set_source(fakeNow);
		// The failsafe found everything healthy: the run-level chain of the body keeps the level the test sets
	setD(DigitalComBusID::FAILSAFE_HARD, false);
	setD(DigitalComBusID::FAILSAFE_SOFT, false);
	setRunLevel(RunLevel::RUNNING);

		// The remote at rest, the minimal level
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	setA(AnalogComBusID::STEERING_STICK, kRest);
	setA(AnalogComBusID::DUMP_STICK,     kRest);
	setA(AnalogComBusID::BRAKE_STICK,    kRest);
	setD(DigitalComBusID::DIRECT_DRIVE_BTN, false);

		// Check that the previous test did not leave the simulation on: the machine stops (not running:
		// the wheels follow the sticks at rest), then the button is taken
	if (getD(DigitalComBusID::SIM_ENABLE_CTRL)) {
		setRunLevel(RunLevel::IDLE);
		loops(3u);
		setRunLevel(RunLevel::RUNNING);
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
	TEST_ASSERT_UINT16_WITHIN(8u, 16383u, getA(AnalogComBusID::BRAKE_BUS));       // half the pedal, through its curve: a quarter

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


/** @brief The stick full forward long enough for the wheels to reach the top speed through the six gears: 80 s, with room. */

static void reachFullSpeed(void)
{
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(4000u);
}


void test_sim_the_wheels_take_their_time_to_reach_the_demand(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(10u);                                                   // 200 ms: a few steps of the first gear

	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) > kRest + 300u);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kRest + 4000u);

	loops(4000u);                                                 // 80 s: there
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_sim_a_released_stick_lets_the_wheels_roll_to_a_stop(void)
{
	pressSimButton();
	reachFullSpeed();

	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(20u);                                                   // 400 ms of free wheel: 8 small steps
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) > kHalfFwd);
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kFull);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 1u, getA(AnalogComBusID::DIRECTION_BUS));

	loops(1500u);                                                 // 30 s: about 15 s to roll to a stop
	TEST_ASSERT_EQUAL_UINT16(kRest, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, getA(AnalogComBusID::DIRECTION_BUS));      // standing: the bus says so
}


void test_sim_the_stick_covers_the_whole_range_and_the_gear_follows_the_speed(void)
{
	pressSimButton();
	TEST_ASSERT_EQUAL_UINT16(1u, getA(AnalogComBusID::GEAR_BUS));                 // at rest: the first

	reachFullSpeed();
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::TRACTION_BUS));          // the whole range, no scale
	TEST_ASSERT_EQUAL_UINT16(6u, getA(AnalogComBusID::GEAR_BUS));                 // the top speed: the sixth

	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(1000u);
	TEST_ASSERT_EQUAL_UINT16(kRest, getA(AnalogComBusID::TRACTION_BUS));
	TEST_ASSERT_EQUAL_UINT16(1u, getA(AnalogComBusID::GEAR_BUS));                 // stopped: the first again
}


void test_sim_a_shift_cuts_the_pull_the_wheels_hold_their_speed_and_the_gears_go_one_by_one(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);

	uint16_t before  = getA(AnalogComBusID::TRACTION_BUS);
	uint16_t engaged = 1u;
	bool     cut     = false;

	for (uint16_t i = 0u; i < 4000u; ++i) {
		loops(1u);
		const uint16_t gear = getA(AnalogComBusID::GEAR_BUS);

		TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) >= before);            // the full stick: never a loss
		before = getA(AnalogComBusID::TRACTION_BUS);

		if (gear == 0u) {
			cut = true;
			TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::ENGINE_LOAD_BUS));   // the clutch open: no load
		} else {
			TEST_ASSERT_TRUE(gear == engaged || gear == engaged + 1u);             // one gear at a time upwards
			engaged = gear;
		}
	}

	TEST_ASSERT_TRUE(cut);                                                        // a shift was heard
	TEST_ASSERT_EQUAL_UINT16(6u, engaged);                                        // up to the sixth
}


void test_sim_the_engine_speed_never_falls_below_the_idle_nor_beyond_the_governor(void)
{
	pressSimButton();
	TEST_ASSERT_EQUAL_UINT16(kIdleRpm, getA(AnalogComBusID::ENGINE_RPM_BUS));      // at rest: the idle

	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	for (uint16_t i = 0u; i < 4000u; ++i) {
		loops(1u);
		TEST_ASSERT_TRUE(getA(AnalogComBusID::ENGINE_RPM_BUS) >= kIdleRpm);
		TEST_ASSERT_TRUE(getA(AnalogComBusID::ENGINE_RPM_BUS) <= kGovernorRpm);
	}
}


void test_sim_backwards_two_gears_pull_up_to_55_percent_of_the_top_speed(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kPullBack);                              // from a stop: a start backwards
	loops(4000u);                                                                 // 80 s

	const int32_t back = static_cast<int32_t>(CbusNeutral) - static_cast<int32_t>(getA(AnalogComBusID::TRACTION_BUS));

	TEST_ASSERT_TRUE(back > static_cast<int32_t>(CbusSide) * 50 / 100);           // the second pulls up to its governor
	TEST_ASSERT_TRUE(back < static_cast<int32_t>(CbusSide) * 56 / 100);           // and no further
	TEST_ASSERT_EQUAL_UINT16(2u, getA(AnalogComBusID::GEAR_BUS));
}


void test_minimal_the_engine_speed_and_the_load_follow_the_stick(void)
{
	TEST_ASSERT_EQUAL_UINT16(kIdleRpm, getA(AnalogComBusID::ENGINE_RPM_BUS));
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::ENGINE_LOAD_BUS));

	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(1u);
	TEST_ASSERT_EQUAL_UINT16(kGovernorRpm, getA(AnalogComBusID::ENGINE_RPM_BUS));   // at once, no inertia at the minimal level
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::ENGINE_LOAD_BUS));
}


void test_sim_the_cruise_control_holds_the_speed_by_hand_and_lets_go_at_the_brake(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kHalfFwd);
	loops(1500u);
	const uint16_t speed = getA(AnalogComBusID::TRACTION_BUS);

	setD(DigitalComBusID::CRUISE_TOGGLE_BTN, true);
	loops(3u);
	setD(DigitalComBusID::CRUISE_TOGGLE_BTN, false);
	setA(AnalogComBusID::THROTTLE_STICK, kRest);                                  // the thumb off the stick
	loops(500u);
	TEST_ASSERT_UINT16_WITHIN(400u, speed, getA(AnalogComBusID::TRACTION_BUS));   // held

	setA(AnalogComBusID::BRAKE_STICK, kHalfFwd);                                  // the pedal
	loops(3u);
	setA(AnalogComBusID::BRAKE_STICK, kRest);
	loops(1000u);
	TEST_ASSERT_EQUAL_UINT16(kRest, getA(AnalogComBusID::TRACTION_BUS));           // let go, and never back by itself
}


/** @brief A press of a button: down for 3 loops, then up for 3 loops. */

static void press(DigitalComBusID id)
{
	setD(id, true);
	loops(3u);
	setD(id, false);
	loops(3u);
}


void test_sim_the_cruise_control_on_square_up_goes_faster_by_steps_a_long_press_lets_go(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kHalfFwd);
	loops(1500u);
	const uint16_t speed = getA(AnalogComBusID::TRACTION_BUS);

	press(DigitalComBusID::CRUISE_TOGGLE_BTN);                                    // short: the speed of the moment
	setA(AnalogComBusID::THROTTLE_STICK, kRest);
	loops(500u);
	TEST_ASSERT_UINT16_WITHIN(400u, speed, getA(AnalogComBusID::TRACTION_BUS));   // held

	for (uint8_t i = 0u; i < 5u; ++i) { press(DigitalComBusID::CRUISE_UP_BTN); }   // five steps of 2 %
	loops(1000u);
	const uint16_t faster = static_cast<uint16_t>(speed + 5u * (CbusSide * 20u / 1000u));
	TEST_ASSERT_UINT16_WITHIN(400u, faster, getA(AnalogComBusID::TRACTION_BUS));  // 10 % faster
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::GEAR_SUB_CTRL));            // and no sub-gear on the road

	setD(DigitalComBusID::CRUISE_TOGGLE_BTN, true);                               // long: 3 s held down
	loops(160u);
	setD(DigitalComBusID::CRUISE_TOGGLE_BTN, false);
	loops(1500u);
	TEST_ASSERT_EQUAL_UINT16(kRest, getA(AnalogComBusID::TRACTION_BUS));           // let go: rolled to a stop
}


void test_sim_the_arrows_ask_a_gear_by_hand_and_a_long_press_gives_the_automatic_back(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, static_cast<uint16_t>(CbusNeutral + CbusSide * 21u / 100u));   // 21 %: the 2nd and the 3rd are playable
	loops(1500u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::GEAR_CTRL));                // the automatic
	const uint16_t engaged = getA(AnalogComBusID::GEAR_BUS);
	TEST_ASSERT_EQUAL_UINT16(3u, engaged);                                        // the policy: the 3rd

	press(DigitalComBusID::GEAR_DOWN_BTN);                                        // left: a gear down, by hand
	loops(100u);
	TEST_ASSERT_EQUAL_UINT16(engaged - 1u, getA(AnalogComBusID::GEAR_CTRL));
	TEST_ASSERT_EQUAL_UINT16(engaged - 1u, getA(AnalogComBusID::GEAR_BUS));

	setD(DigitalComBusID::GEAR_UP_BTN, true);                                     // right held 3 s: the automatic
	loops(160u);
	setD(DigitalComBusID::GEAR_UP_BTN, false);
	loops(3u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::GEAR_CTRL));
}


void test_sim_a_sub_gear_spreads_the_stick_under_its_ceiling_and_slows_with_it(void)
{
	pressSimButton();
	press(DigitalComBusID::SUBGEAR_SET_BTN);                                      // at a stop: the first sub-gear
	TEST_ASSERT_EQUAL_UINT16(1u, getA(AnalogComBusID::GEAR_SUB_CTRL));

	const uint16_t ceiling = static_cast<uint16_t>(CbusNeutral + CbusSide * 200u / 1000u);
	const uint16_t half    = static_cast<uint16_t>(CbusNeutral + CbusSide * 100u / 1000u);

	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(1500u);
	TEST_ASSERT_UINT16_WITHIN(2u, ceiling, getA(AnalogComBusID::TRACTION_BUS));   // the whole stick: 20 % of the top speed

	setA(AnalogComBusID::THROTTLE_STICK, kHalfFwd);                               // eased to half: slows, no brake
	loops(1500u);
	TEST_ASSERT_UINT16_WITHIN(20u, half, getA(AnalogComBusID::TRACTION_BUS));     // half of the ceiling
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));

	setA(AnalogComBusID::THROTTLE_STICK, kRest);                                  // released
	loops(1500u);
	TEST_ASSERT_EQUAL_UINT16(kRest, getA(AnalogComBusID::TRACTION_BUS));           // stopped: nothing held of itself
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


void test_sim_at_the_speed_of_the_manoeuvres_a_reversal_goes_on_without_the_neutral(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kRest + CbusSide / 10u);   // 10 % of the top speed: the manoeuvres
	loops(100u);
	TEST_ASSERT_EQUAL_UINT16(1u, getA(AnalogComBusID::GEAR_BUS));

		// Pulled back (not to the extreme): it brakes, then goes the other way, the stick never at neutral
	setA(AnalogComBusID::THROTTLE_STICK, kPullBack);
	loops(80u);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BRAKE_BUS));
	TEST_ASSERT_TRUE(getA(AnalogComBusID::TRACTION_BUS) < kRest - 1000u);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral - 1u, getA(AnalogComBusID::DIRECTION_BUS));
}


void test_sim_at_the_speed_of_the_manoeuvres_an_emergency_brakes_hard_then_goes_the_other_way_without_the_neutral(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kRest + CbusSide / 10u);   // 10 % of the top speed: the first gear
	loops(100u);
	TEST_ASSERT_EQUAL_UINT16(1u, getA(AnalogComBusID::GEAR_BUS));

	setA(AnalogComBusID::THROTTLE_STICK, kBack);                    // the extreme: the emergency
	loops(2u);
	TEST_ASSERT_EQUAL_UINT16(kFull, getA(AnalogComBusID::BRAKE_BUS));

	loops(80u);                                                     // stopped, the stick still at the extreme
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
	loops(1000u);                                                 // rolled to a stop (about 15 s), then stood for a while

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

	setA(AnalogComBusID::BRAKE_STICK, kFull);                     // the pedal down: about 1 s from the top speed
	loops(80u);
	TEST_ASSERT_UINT16_WITHIN(5u, kRest, getA(AnalogComBusID::TRACTION_BUS));
}


void test_sim_the_pedal_and_the_reversal_do_not_add_up(void)
{
	pressSimButton();
	reachFullSpeed();

		// The pedal half down: alone, through its curve (1000 ‰), a quarter of the bus
	setA(AnalogComBusID::BRAKE_STICK, kHalfFwd);
	loops(1u);
	TEST_ASSERT_UINT16_WITHIN(8u, 16383u, getA(AnalogComBusID::BRAKE_BUS));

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


void test_the_button_is_lost_while_a_control_is_off_zero(void)
{
	const AnalogComBusID controls[] = { AnalogComBusID::THROTTLE_STICK, AnalogComBusID::STEERING_STICK,
	                                    AnalogComBusID::DUMP_STICK,     AnalogComBusID::BRAKE_STICK };

	for (const AnalogComBusID id : controls) {
		setA(id, kHalfFwd);
		loops(3u);
		pressSimButton();
		TEST_ASSERT_FALSE(getD(DigitalComBusID::SIM_ENABLE_CTRL));        // a control off zero: the press is lost

		setA(id, kRest);
		loops(3u);
	}

	pressSimButton();                                                     // everything at zero: taken
	TEST_ASSERT_TRUE(getD(DigitalComBusID::SIM_ENABLE_CTRL));
}


void test_the_button_is_lost_while_the_machine_rolls_and_taken_once_stopped(void)
{
	pressSimButton();
	setA(AnalogComBusID::THROTTLE_STICK, kFull);
	loops(100u);
	setA(AnalogComBusID::THROTTLE_STICK, kRest);                          // the stick is at zero, the wheels still roll
	loops(3u);

	pressSimButton();
	TEST_ASSERT_TRUE(getD(DigitalComBusID::SIM_ENABLE_CTRL));              // lost: still in the simulation

	loops(400u);                                                          // stopped
	pressSimButton();
	TEST_ASSERT_FALSE(getD(DigitalComBusID::SIM_ENABLE_CTRL));            // taken
}


// ----- the traction block alone ------------------------------------------------
//
// In the sixth at the peak torque, the full demand and a speed where the converter is coupled,
// the pull is exactly `accelStep`: the tests of the inertia stay simple there.

static const TractionCfg kInertia { .stopBand = 655u, .stepMs = 50u, .accelStep = 328u, .coastStep = 328u,
                                    .brakeStep = 3277u, .massPct = 100u };

static constexpr int32_t kSixth   = 6;
static constexpr int32_t kPeak    = kPeakRpm;           // the peak torque
static constexpr int32_t kAll     = CbusSide;           // the full demand
static constexpr int32_t kCoupled = 10000;              // the converter couples below this speed


/** @brief One call of the block at an hour; the clock is the one of the tests. */

static TractionIo tractionAt(TractionState& st, uint32_t nowMs, int32_t demand, int32_t brake,
                             const TractionCfg& cfg = kInertia, int32_t gear = kSixth, int32_t rpm = kPeak,
                             int32_t cruise = 0, int32_t sub = 0)
{
	TractionIo io { .demand = demand, .brake = brake, .gear = gear, .rpm = rpm, .cruise = cruise, .sub = sub,
	                .wheels = 0, .direction = 0 };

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

	tractionAt(st, t0, kCoupled, 0);
	TEST_ASSERT_EQUAL_INT32(kCoupled,       tractionAt(st, t0 + 10u,  kAll, 0).wheels);   // not yet
	TEST_ASSERT_EQUAL_INT32(kCoupled,       tractionAt(st, t0 + 49u,  kAll, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(kCoupled + 328, tractionAt(st, t0 + 50u,  kAll, 0).wheels);   // one step
	TEST_ASSERT_EQUAL_INT32(kCoupled + 328, tractionAt(st, t0 + 90u,  kAll, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(kCoupled + 656, tractionAt(st, t0 + 100u, kAll, 0).wheels);
	s_now = t0 + 200u;
}


void test_the_traction_block_stops_at_the_demand(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 32000, 0);
	TEST_ASSERT_EQUAL_INT32(32328, tractionAt(st, t0 + 50u,  kAll, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(32656, tractionAt(st, t0 + 100u, kAll, 0).wheels);
	TEST_ASSERT_EQUAL_INT32(kAll,  tractionAt(st, t0 + 150u, kAll, 0).wheels);    // no overshoot
	TEST_ASSERT_EQUAL_INT32(kAll,  tractionAt(st, t0 + 200u, kAll, 0).wheels);
	s_now = t0 + 300u;
}


void test_the_traction_block_rolls_on_a_free_wheel_when_the_demand_falls(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 10000, 0);                                                // at 10000, in the sixth
	TEST_ASSERT_EQUAL_INT32(9672, tractionAt(st, t0 + 50u, 0, 0).wheels);        // the free wheel alone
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
	TEST_ASSERT_EQUAL_INT32(172,  tractionAt(st, t0 + 50u,  -kAll, 0).wheels);    // slows
	TEST_ASSERT_EQUAL_INT32(0,    tractionAt(st, t0 + 100u, -kAll, 0).wheels);    // stops, does not cross in one step
	TEST_ASSERT_EQUAL_INT32(-606, tractionAt(st, t0 + 150u, -kAll, 0).wheels);    // then the other way: the converter at a stall, 1.85
	s_now = t0 + 200u;
}


void test_the_traction_block_divides_its_steps_by_the_mass(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};
	TractionCfg    heavy = kInertia;

	heavy.massPct = 200u;                                                         // twice the mass
	tractionAt(st, t0, kCoupled, 0, heavy);
	TEST_ASSERT_EQUAL_INT32(kCoupled + 164, tractionAt(st, t0 + 50u, kAll, 0, heavy).wheels);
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

	tractionAt(st, t0, kCoupled, 0);
	TEST_ASSERT_EQUAL_INT32(kCoupled + 8 * 328, tractionAt(st, t0 + 10000u, kAll, 0).wheels);   // a long stall: not a jump
	s_now = t0 + 10100u;
}


void test_the_traction_block_across_the_wrap_of_millis(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, 0xFFFFFFE0u, kCoupled, 0);
	TEST_ASSERT_EQUAL_INT32(kCoupled,       tractionAt(st, 0xFFFFFFF0u, kAll, 0).wheels);   // 16 ms
	TEST_ASSERT_EQUAL_INT32(kCoupled + 328, tractionAt(st, 0x00000020u, kAll, 0).wheels);   // 64 ms, the clock has wrapped
	s_now = t0 + 1000u;
}


void test_the_traction_block_a_low_gear_pulls_harder(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

		// The first gear: the share of the sixth over its own (1000 / 168), at the peak torque
	tractionAt(st, t0, kCoupled, 0, kInertia, 1, 1300);
	TEST_ASSERT_EQUAL_INT32(kCoupled + 328 * 1000 / 168, tractionAt(st, t0 + 50u, kAll, 0, kInertia, 1, 1300).wheels);
	s_now = t0 + 100u;
}


void test_the_traction_block_pulls_less_with_less_torque(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, kCoupled, 0, kInertia, kSixth, kGovernorRpm);
	TEST_ASSERT_EQUAL_INT32(kCoupled, tractionAt(st, t0 + 50u, kAll, 0, kInertia, kSixth, kGovernorRpm).wheels);   // the governor: nothing
	TractionState  st2 {};
	tractionAt(st2, t0, kCoupled, 0, kInertia, kSixth, kRatedRpm);
	TEST_ASSERT_EQUAL_INT32(kCoupled + 328 * 850 / 1000, tractionAt(st2, t0 + 50u, kAll, 0, kInertia, kSixth, kRatedRpm).wheels);   // the rated speed: 85 %
	s_now = t0 + 100u;
}


void test_the_traction_block_a_part_of_the_demand_pulls_less_never_below_a_quarter(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, kCoupled, 0);
	TEST_ASSERT_EQUAL_INT32(kCoupled + 328 / 2, tractionAt(st, t0 + 50u, kAll / 2, 0).wheels);    // half the stick: half the pull
	TractionState  st2 {};
	tractionAt(st2, t0, 1000, 0, kInertia, kSixth, kPeak);
	const int32_t quarter = tractionAt(st2, t0 + 50u, 2000, 0).wheels - 1000;
	TEST_ASSERT_TRUE(quarter > 0);
	TEST_ASSERT_TRUE(quarter >= 328 / 4);                                                          // a small demand still moves
	s_now = t0 + 100u;
}


void test_the_traction_block_no_pull_during_a_shift(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, kCoupled, 0, kInertia, 0);
	TEST_ASSERT_EQUAL_INT32(kCoupled, tractionAt(st, t0 + 200u, kAll, 0, kInertia, 0).wheels);   // the gear 0: it rolls, no gain, no loss
	s_now = t0 + 300u;
}


void test_the_traction_block_the_engine_brakes_harder_in_a_low_gear(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 4000, 0, kInertia, 1, 1300);
	TEST_ASSERT_EQUAL_INT32(4000 - 328 * (1000 + 832) / 1000, tractionAt(st, t0 + 50u, 0, 0, kInertia, 1, 1300).wheels);   // the whole engine brake in the first
	s_now = t0 + 100u;
}


void test_the_traction_block_follows_the_cruise_speed_and_the_stick_beyond_it(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};

	tractionAt(st, t0, 20000, 0, kInertia, kSixth, kPeak, 20000);
	TEST_ASSERT_EQUAL_INT32(20000, tractionAt(st, t0 + 500u, 0, 0, kInertia, kSixth, kPeak, 20000).wheels);         // released: the cruise holds
	TEST_ASSERT_TRUE(tractionAt(st, t0 + 1000u, kAll, 0, kInertia, kSixth, kPeak, 20000).wheels > 20000);           // pushed further: faster
	s_now = t0 + 1100u;
}


void test_the_traction_block_a_sub_gear_caps_the_speed_and_eases_the_pull(void)
{
	const uint32_t t0 = s_now;
	TractionState  st {};
	const int32_t  ceiling = CbusSide * 200 / 1000;                               // the first sub-gear: 20 %

	TEST_ASSERT_EQUAL_INT32(ceiling, tractionAt(st, t0, kAll, 0, kInertia, kSixth, kPeak, 0, 1).wheels);           // the full stick asks for the ceiling
	TEST_ASSERT_EQUAL_INT32(ceiling, tractionAt(st, t0 + 400u, kAll, 0, kInertia, kSixth, kPeak, 0, 1).wheels);    // and no more

	TractionState  spread {};
	TEST_ASSERT_INT32_WITHIN(1, ceiling / 2, tractionAt(spread, t0, CbusSide / 2, 0, kInertia, kSixth, kPeak, 0, 1).wheels);   // half the stick: half the ceiling

	TractionState  eased {};
	TractionState  free  {};
	const int32_t  fromSub  = tractionAt(eased, t0, 15000, 0, kInertia, kSixth, kPeak, 0, 1).wheels;   // about 3000: the stick spread under the ceiling
	const int32_t  fromRoad = tractionAt(free,  t0, 3000,  0, kInertia, kSixth, kPeak, 0, 0).wheels;
	const int32_t  inSub    = tractionAt(eased, t0 + 50u, kAll, 0, kInertia, kSixth, kPeak, 0, 1).wheels - fromSub;
	const int32_t  onRoad   = tractionAt(free,  t0 + 50u, kAll, 0, kInertia, kSixth, kPeak, 0, 0).wheels - fromRoad;
	TEST_ASSERT_TRUE(inSub > 0);
	TEST_ASSERT_INT32_WITHIN(1, onRoad * 300 / 1000, inSub);                      // a gentler pull: the share of the sub-gear only,
	                                                                              // the full stick stays a full demand under the ceiling
	s_now = t0 + 500u;
}


// ----- the drivetrain and the engine block alone ---------------------------------

void test_the_drivetrain_engine_speed_is_the_wheels_over_the_share_of_the_gear(void)
{
	TEST_ASSERT_EQUAL_INT32(kA60H.rpmAtTop, drivetrain_rpm(kA60H, 6, CbusSide));           // the top speed in the sixth
	TEST_ASSERT_EQUAL_INT32(0,         drivetrain_rpm(kA60H, 1, 0));
	TEST_ASSERT_INT32_WITHIN(2, 1131,  drivetrain_rpm(kA60H, 1, CbusSide / 10));       // 10 % in the first
	TEST_ASSERT_EQUAL_INT32(drivetrain_rpm(kA60H, 2, 9000), drivetrain_rpm(kA60H, 1, -9000));   // backwards, the gears of their own: R1 is the ratio of the 2nd
}


void test_the_drivetrain_torque_follows_the_curve_of_the_d16(void)
{
	TEST_ASSERT_EQUAL_INT32(600,  drivetrain_torque_permil(kA60H, 0));                 // below the idle: the idle
	TEST_ASSERT_EQUAL_INT32(600,  drivetrain_torque_permil(kA60H, kIdleRpm));
	TEST_ASSERT_EQUAL_INT32(1000, drivetrain_torque_permil(kA60H, kPeakRpm));
	TEST_ASSERT_EQUAL_INT32(1000, drivetrain_torque_permil(kA60H, kPeakEndRpm));
	TEST_ASSERT_EQUAL_INT32(850,  drivetrain_torque_permil(kA60H, kRatedRpm));
	TEST_ASSERT_EQUAL_INT32(0,    drivetrain_torque_permil(kA60H, kGovernorRpm));
	TEST_ASSERT_EQUAL_INT32(0,    drivetrain_torque_permil(kA60H, 3000));
}


void test_the_drivetrain_converter_multiplies_at_a_stall_and_couples(void)
{
	TEST_ASSERT_EQUAL_INT32(1850, drivetrain_converter_permil(kA60H, 0));
	TEST_ASSERT_TRUE(drivetrain_converter_permil(kA60H, 1500) < 1850);
	TEST_ASSERT_TRUE(drivetrain_converter_permil(kA60H, 1500) > 1000);
	TEST_ASSERT_EQUAL_INT32(1000, drivetrain_converter_permil(kA60H, kCoupled));
}


void test_the_drivetrain_wants_the_first_at_a_stop_and_the_sixth_at_the_top(void)
{
	TEST_ASSERT_EQUAL_INT32(1, drivetrain_wanted_gear(kA60H, 0, 0, 500));
	TEST_ASSERT_EQUAL_INT32(6, drivetrain_wanted_gear(kA60H, CbusSide, 500, 500));
}


void test_the_drivetrain_backwards_has_two_gears_of_its_own_up_to_55_percent(void)
{
	TEST_ASSERT_EQUAL_INT32(kReverseCount, drivetrain_gear_count(kA60H, -1));
	TEST_ASSERT_EQUAL_INT32(kGearCount,    drivetrain_gear_count(kA60H, 0));             // at a stop: the forward gears
	TEST_ASSERT_EQUAL_INT32(2,             drivetrain_wanted_gear(kA60H, -CbusSide, 500, 500));   // never beyond the second

	const int32_t top = drivetrain_rpm(kA60H, 2, -CbusSide * 55 / 100);                 // 55 %: the second at the governor
	TEST_ASSERT_INT32_WITHIN(20, kGovernorRpm, top);

	const int32_t up = -CbusSide * 26 / 100;                                       // where the first races, the second still pulls
	TEST_ASSERT_TRUE(drivetrain_rpm(kA60H, 1, up) >= drivetrain_gear(kA60H, 1, up).upRpm);
	TEST_ASSERT_TRUE(drivetrain_rpm(kA60H, 2, up) >  drivetrain_gear(kA60H, 2, up).downRpm);
}


void test_the_drivetrain_policy_picks_among_the_playable_gears(void)
{
	const int32_t speed = CbusSide * 22 / 100;                                  // 22 %: the 2nd and the 3rd are playable

	const int32_t low  = drivetrain_wanted_gear(kA60H, speed, 300, 0);
	const int32_t mid  = drivetrain_wanted_gear(kA60H, speed, 300, 500);
	const int32_t high = drivetrain_wanted_gear(kA60H, speed, 300, 1000);

	TEST_ASSERT_TRUE(low < high);
	TEST_ASSERT_TRUE(low <= mid && mid <= high);
	TEST_ASSERT_EQUAL_INT32(low, drivetrain_wanted_gear(kA60H, speed, 950, 1000));     // the kick-down: the lowest, whatever the policy
}


static const EngineCfg kEngine {};


/** @brief One call of the engine block at an hour. */

static EngineIo engineAt(EngineState& st, uint32_t nowMs, int32_t stick, int32_t wheels, int32_t brake = 0, int32_t cruise = 0,
                         int32_t up = 0, int32_t down = 0, int32_t sub = 0)
{
	EngineIo io { .stick = stick, .wheels = wheels, .cruise = cruise, .brake = brake, .up = up, .down = down, .sub = sub,
	              .rpm = 0, .gear = 0, .load = 0, .ctrl = 0 };

	s_now = nowMs;
	engine_update(kEngine, st, io);

	return io;
}


void test_the_engine_block_idles_in_the_first_at_a_stop(void)
{
	EngineState st {};
	const EngineIo io = engineAt(st, s_now, 0, 0);

	TEST_ASSERT_EQUAL_INT32(1,        io.gear);
	TEST_ASSERT_EQUAL_INT32(kIdleRpm, io.rpm);
	TEST_ASSERT_EQUAL_INT32(0,        io.load);
}


void test_the_engine_block_revs_against_the_converter_at_a_stall(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};

	engineAt(st, t0, 0, 0);
	EngineIo io {};
	for (uint32_t i = 1u; i <= 100u; ++i) { io = engineAt(st, t0 + 20u * i, CbusSide, 0); }   // full stick 2 s, the wheels held
	TEST_ASSERT_EQUAL_INT32(kStallRpm, io.rpm);                                  // up to the stall, no more
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, io.load);                                // it works fully
	s_now = t0 + 2100u;
}


void test_the_engine_block_speed_has_an_inertia_of_its_own(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};

	engineAt(st, t0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(kIdleRpm + 60, engineAt(st, t0 + 20u, CbusSide, 0).rpm);    // one step of `rpmRise`
	s_now = t0 + 100u;
}


void test_the_engine_block_shifts_up_one_gear_at_a_time_with_the_pull_cut(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};

	engineAt(st, t0, CbusSide / 2, 1000);                                        // the first, a slow start
	const int32_t fast = CbusSide * 20 / 100;                                    // 20 %: the first races, the second does not

	TEST_ASSERT_EQUAL_INT32(0, engineAt(st, t0 + 20u, CbusSide / 2, fast).gear);           // a shift: the gear 0
	TEST_ASSERT_EQUAL_INT32(0, engineAt(st, t0 + 20u + 399u, CbusSide / 2, fast).gear);    // for `shiftUpMs`
	TEST_ASSERT_EQUAL_INT32(0, engineAt(st, t0 + 20u + 399u, CbusSide / 2, fast).load);    // no load while it shifts
	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 20u + 400u, CbusSide / 2, fast).gear);    // one gear up, never two
	s_now = t0 + 1000u;
}


void test_the_engine_block_goes_no_further_than_the_second_backwards(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};

	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0, -CbusSide, -CbusSide).gear);    // the top speed backwards: the second

	EngineIo io {};
	for (uint32_t i = 1u; i <= 300u; ++i) { io = engineAt(st, t0 + 20u * i, -CbusSide, -CbusSide); }   // 6 s racing
	TEST_ASSERT_EQUAL_INT32(2,            io.gear);                             // never a shift beyond
	TEST_ASSERT_EQUAL_INT32(kGovernorRpm, io.rpm);                              // the governor holds the engine
	s_now = t0 + 6100u;
}


void test_the_engine_block_waits_the_guard_before_a_choice_of_the_policy(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};
	const int32_t  speed = CbusSide * 22 / 100;                                 // the 2nd and the 3rd playable, the policy wants the 3rd

	engineAt(st, t0, CbusSide / 4, 0);
	engineAt(st, t0 + 20u, CbusSide / 4, speed);                                // the first races: up to the second
	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 420u,  CbusSide / 4, speed).gear);   // the second, the shift done
	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 1900u, CbusSide / 4, speed).gear);   // within the guard: kept
	TEST_ASSERT_EQUAL_INT32(0, engineAt(st, t0 + 1920u, CbusSide / 4, speed).gear);   // the guard over: a shift
	TEST_ASSERT_EQUAL_INT32(3, engineAt(st, t0 + 2320u, CbusSide / 4, speed).gear);   // to the third, the one the policy wants: one gear up, never two
	s_now = t0 + 2400u;
}


void test_the_engine_block_braking_asks_nothing_of_the_engine(void)
{
	EngineState st {};

	engineAt(st, s_now, 0, 0);
	TEST_ASSERT_EQUAL_INT32(0, engineAt(st, s_now + 100u, CbusSide, 0, CbusMaxVal).load);
}


void test_the_engine_block_a_steady_speed_is_a_share_of_the_load(void)
{
	EngineState st {};

	engineAt(st, s_now, 0, 0);
	const EngineIo io = engineAt(st, s_now + 100u, 0, 0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(0, io.load);                                           // released: nothing
	const EngineIo held = engineAt(st, s_now + 200u, 3000, 3000);                   // the wheels at the demand, in the first
	TEST_ASSERT_TRUE(held.load > 0);
	TEST_ASSERT_TRUE(held.load < static_cast<int32_t>(static_cast<int64_t>(CbusMaxVal) * 3000 / CbusSide));   // less than the demand
}


	/// 21 %: the policy wants the 3rd; 28 %: the 2nd beyond the governor; 50 %: the 5th alone in the windows of the policy.
static constexpr int32_t kHalfStick = CbusSide / 2;
static constexpr int32_t kAt21      = CbusSide * 21 / 100;
static constexpr int32_t kAt28      = CbusSide * 28 / 100;
static constexpr int32_t kAt50      = CbusSide / 2;


void test_the_engine_block_by_hand_keeps_the_gear_asked_refuses_one_out_of_its_window_and_protects_the_engine(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};

	TEST_ASSERT_EQUAL_INT32(3, engineAt(st, t0, kHalfStick, kAt21).gear);                          // the automatic: the 3rd
	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 20u, kHalfStick, kAt21, 0, 0, 0, 1).ctrl);        // down, by hand: the 2nd asked
	engineAt(st, t0 + 40u, kHalfStick, kAt21);
	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 400u, kHalfStick, kAt21).gear);                   // engaged
	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 3000u, kHalfStick, kAt21).gear);                  // kept, past the guard: never the policy

	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 3020u, kHalfStick, kAt21, 0, 0, 0, 1).ctrl);      // down again: the 1st would race, refused
	engineAt(st, t0 + 3040u, kHalfStick, kAt21);
	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 3060u, kHalfStick, kAt21).gear);

	TEST_ASSERT_EQUAL_INT32(2, engineAt(st, t0 + 3080u, kHalfStick, CbusSide * 26 / 100).ctrl);    // 26 %: the 2nd at 1975 rpm, beyond the window of the policy: held
	TEST_ASSERT_EQUAL_INT32(3, engineAt(st, t0 + 3100u, kHalfStick, kAt28).ctrl);                  // 28 %: beyond the governor, up all the same, the gear asked follows
	s_now = t0 + 4000u;
}


void test_the_engine_block_by_hand_a_gear_down_the_policy_would_refuse_is_accepted_and_held(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};

	TEST_ASSERT_EQUAL_INT32(5, engineAt(st, t0, kHalfStick, kAt50).gear);                          // 50 %: the 5th, the only gear of the policy
	TEST_ASSERT_EQUAL_INT32(4, engineAt(st, t0 + 20u, kHalfStick, kAt50, 0, 0, 0, 1).ctrl);        // left: the 4th at 1915 rpm, within the limits by hand
	engineAt(st, t0 + 40u, kHalfStick, kAt50);
	TEST_ASSERT_EQUAL_INT32(4, engineAt(st, t0 + 400u, kHalfStick, kAt50).gear);                   // engaged
	TEST_ASSERT_EQUAL_INT32(4, engineAt(st, t0 + 3000u, kHalfStick, kAt50).gear);                  // and held: no protection under the governor

	TEST_ASSERT_EQUAL_INT32(5, engineAt(st, t0 + 3020u, kHalfStick, kAt50, 0, 0, 1).ctrl);        // right: back to the 5th
	engineAt(st, t0 + 3040u, kHalfStick, kAt50);
	TEST_ASSERT_EQUAL_INT32(5, engineAt(st, t0 + 3500u, kHalfStick, kAt50).gear);
	TEST_ASSERT_EQUAL_INT32(5, engineAt(st, t0 + 3520u, kHalfStick, kAt50, 0, 0, 1).ctrl);        // right again: the 6th at 950 rpm, under the limit, refused
	s_now = t0 + 4000u;
}


void test_the_engine_block_an_arrow_held_3_s_goes_back_to_the_automatic(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};

	engineAt(st, t0, kHalfStick, kAt21);
	TEST_ASSERT_EQUAL_INT32(3, engineAt(st, t0 + 20u,   kHalfStick, kAt21, 0, 0, 1).ctrl);         // up refused (the 4th labours): the manual mode on the 3rd
	TEST_ASSERT_EQUAL_INT32(3, engineAt(st, t0 + 3019u, kHalfStick, kAt21, 0, 0, 1).ctrl);         // held, short of 3 s
	TEST_ASSERT_EQUAL_INT32(0, engineAt(st, t0 + 3020u, kHalfStick, kAt21, 0, 0, 1).ctrl);         // 3 s: the automatic
	s_now = t0 + 3100u;
}


void test_the_engine_block_the_manual_mode_lasts_through_a_stop_in_the_first(void)
{
	const uint32_t t0 = s_now;
	EngineState    st {};

	engineAt(st, t0, kHalfStick, kAt21);
	engineAt(st, t0 + 20u, kHalfStick, kAt21, 0, 0, 0, 1);                                         // the 2nd by hand
	engineAt(st, t0 + 40u, kHalfStick, kAt21);
	const EngineIo stopped = engineAt(st, t0 + 500u, 0, 0);
	TEST_ASSERT_EQUAL_INT32(1, stopped.gear);
	TEST_ASSERT_EQUAL_INT32(1, stopped.ctrl);                                                       // still by hand, in the first
	s_now = t0 + 600u;
}


void test_the_engine_block_in_a_sub_gear_the_arrows_are_not_for_the_gears(void)
{
	EngineState st {};

	engineAt(st, s_now, kHalfStick, kAt21, 0, 0, 0, 0, 1);
	TEST_ASSERT_EQUAL_INT32(0, engineAt(st, s_now + 20u, kHalfStick, kAt21, 0, 0, 0, 1, 1).ctrl);  // down, in a sub-gear: the automatic stays
	s_now += 100u;
}


// ----- the cruise control and the sub-gears alone -------------------------------

static const CruiseCfg kCruise {};
static constexpr int32_t kRunning = static_cast<int32_t>(RunLevel::RUNNING);


/** @brief One call of the cruise block. */

static int32_t cruise(CruiseState& st, int32_t toggle, int32_t stick, int32_t wheels, int32_t brake = 0, int32_t sub = 0,
                      int32_t level = kRunning, int32_t up = 0, int32_t down = 0)
{
	CruiseIo io { .toggle = toggle, .up = up, .down = down, .stick = stick, .wheels = wheels,
	              .brake = brake, .sub = sub, .level = level, .held = 0 };

	cruise_update(kCruise, st, io);

	return io.held;
}


void test_the_cruise_block_a_short_press_holds_the_speed_of_the_moment_off_or_on(void)
{
	CruiseState st {};

	TEST_ASSERT_EQUAL_INT32(0,     cruise(st, 0, 15000, 15000));
	TEST_ASSERT_EQUAL_INT32(15000, cruise(st, 1, 15000, 15000));               // pressed: held at once
	TEST_ASSERT_EQUAL_INT32(15000, cruise(st, 1, 0, 15000));                   // still down: no new press
	TEST_ASSERT_EQUAL_INT32(15000, cruise(st, 0, 0, 15000));                   // released stick: kept
	TEST_ASSERT_EQUAL_INT32(20000, cruise(st, 1, 20000, 20000));               // pressed again, faster: the speed of the moment
	TEST_ASSERT_EQUAL_INT32(20000, cruise(st, 0, 0, 20000));                   // a short press never lets go
}


void test_the_cruise_block_a_long_press_lets_go_after_3_s(void)
{
	const uint32_t t0 = s_now;
	CruiseState    st {};

	cruise(st, 0, 0, 15000);
	TEST_ASSERT_EQUAL_INT32(15000, cruise(st, 1, 15000, 15000));               // the press: held at once
	s_now = t0 + 2999u;
	TEST_ASSERT_EQUAL_INT32(15000, cruise(st, 1, 0, 15000));                   // held down, short of 3 s: still held
	s_now = t0 + 3000u;
	TEST_ASSERT_EQUAL_INT32(0,     cruise(st, 1, 0, 15000));                   // 3 s: off
	s_now = t0 + 4000u;
	TEST_ASSERT_EQUAL_INT32(0,     cruise(st, 1, 0, 15000));                   // still down: once, nothing comes back
	TEST_ASSERT_EQUAL_INT32(0,     cruise(st, 0, 0, 15000));                   // released: off
	s_now = t0 + 4100u;
}


void test_the_cruise_block_never_starts_on_a_standing_machine(void)
{
	CruiseState st {};

	TEST_ASSERT_EQUAL_INT32(0, cruise(st, 1, 0, 0));
}


void test_the_cruise_block_lets_go_at_the_brake_the_stick_against_it_and_out_of_running(void)
{
	CruiseState st {};

	cruise(st, 1, 15000, 15000);
	TEST_ASSERT_EQUAL_INT32(0, cruise(st, 0, 0, 15000, CbusMaxVal / 10));      // the brake
	cruise(st, 0, 0, 15000); cruise(st, 1, 15000, 15000);
	TEST_ASSERT_EQUAL_INT32(0, cruise(st, 0, -5000, 15000));                    // the stick pulled back
	cruise(st, 0, 0, 15000); cruise(st, 1, 15000, 15000);
	TEST_ASSERT_EQUAL_INT32(0, cruise(st, 0, 0, 15000, 0, 0, static_cast<int32_t>(RunLevel::IDLE)));   // not RUNNING
	TEST_ASSERT_EQUAL_INT32(0, cruise(st, 0, 0, 15000));                         // and never back by itself
}


void test_the_cruise_block_never_resumes_an_old_speed(void)
{
	CruiseState st {};

	cruise(st, 1, 15000, 15000);                                                    // held at 15000
	cruise(st, 0, 0, 15000, CbusMaxVal / 10);                                       // the brake lets go
	TEST_ASSERT_EQUAL_INT32(12000, cruise(st, 1, 0, 12000));                         // pressed again: the speed of the moment, not the old one
}


void test_the_cruise_block_up_and_down_move_the_speed_held_by_a_step_on_the_road(void)
{
	CruiseState   st {};
	const int32_t step = CbusSide * 20 / 1000;

	cruise(st, 1, 15000, 15000);
	TEST_ASSERT_EQUAL_INT32(15000 + step,     cruise(st, 0, 0, 15000, 0, 0, kRunning, 1));   // up
	TEST_ASSERT_EQUAL_INT32(15000 + step,     cruise(st, 0, 0, 15000, 0, 0, kRunning, 1));   // still down: once
	cruise(st, 0, 0, 15000);
	TEST_ASSERT_EQUAL_INT32(15000,            cruise(st, 0, 0, 15000, 0, 0, kRunning, 0, 1)); // down
	cruise(st, 0, 0, 15000);
	TEST_ASSERT_EQUAL_INT32(15000 - step,     cruise(st, 0, 0, 15000, 0, 0, kRunning, 0, 1)); // down again

	CruiseState top {};
	cruise(top, 1, 32500, 32500);
	TEST_ASSERT_EQUAL_INT32(CbusSide,         cruise(top, 0, 0, 32500, 0, 0, kRunning, 1));  // never beyond the top

	CruiseState back {};
	cruise(back, 1, -15000, -15000);
	TEST_ASSERT_EQUAL_INT32(-15000 - step,    cruise(back, 0, 0, -15000, 0, 0, kRunning, 1)); // backwards: up goes faster
}


void test_the_cruise_block_off_up_and_down_switch_it_on_a_step_away_from_the_speed_of_the_moment(void)
{
	const int32_t step = CbusSide * 20 / 1000;

	CruiseState up {};
	TEST_ASSERT_EQUAL_INT32(15000 + step, cruise(up, 0, 0, 15000, 0, 0, kRunning, 1));      // SET+

	CruiseState down {};
	TEST_ASSERT_EQUAL_INT32(15000 - step, cruise(down, 0, 0, 15000, 0, 0, kRunning, 0, 1)); // SET-: slows down without the stick

	CruiseState standing {};
	TEST_ASSERT_EQUAL_INT32(0,            cruise(standing, 0, 0, 0, 0, 0, kRunning, 1));    // a standing machine: nothing
}


void test_the_cruise_block_in_a_sub_gear_up_and_down_move_the_speed_held_under_the_ceiling(void)
{
	CruiseState   st {};
	const int32_t step  = CbusSide * 20 / 1000;
	const int32_t first = CbusSide * 200 / 1000;                                   // the ceiling of the first sub-gear

	cruise(st, 1, 0, 5000, 0, 1);                                                   // held by hand, in the first
	TEST_ASSERT_EQUAL_INT32(5000 - step, cruise(st, 0, 0, 5000, 0, 1, kRunning, 0, 1));   // down: a step slower
	cruise(st, 0, 0, 5000, 0, 1);
	TEST_ASSERT_EQUAL_INT32(5000,        cruise(st, 0, 0, 5000, 0, 1, kRunning, 1));      // up: back
	for (int i = 0; i < 4; ++i) {
		cruise(st, 0, 0, 5000, 0, 1);
		cruise(st, 0, 0, 5000, 0, 1, kRunning, 1);
	}
	TEST_ASSERT_EQUAL_INT32(first,       cruise(st, 0, 0, 5000, 0, 1));                      // never beyond the ceiling
}


void test_the_cruise_block_in_a_sub_gear_works_by_hand_never_of_itself(void)
{
	CruiseState st {};

	TEST_ASSERT_EQUAL_INT32(0,    cruise(st, 0, 10000, 3000, 0, 1));            // pushed then released: nothing held of itself
	TEST_ASSERT_EQUAL_INT32(0,    cruise(st, 0, 0, 3000, 0, 1));
	TEST_ASSERT_EQUAL_INT32(5000, cruise(st, 1, 0, 5000, 0, 1));                // on/off: held by hand
	TEST_ASSERT_EQUAL_INT32(0,    cruise(st, 0, 0, 0, 0, 1));                   // a stop lets go, in a sub-gear too
}


void test_the_cruise_block_a_lower_sub_gear_brings_the_speed_held_down_a_higher_one_never_raises_it(void)
{
	CruiseState   st {};
	const int32_t first = CbusSide * 200 / 1000;                                   // the ceiling of the first sub-gear

	cruise(st, 0, 0, 0, 0, 2);
	TEST_ASSERT_EQUAL_INT32(9000,  cruise(st, 1, 0, 9000, 0, 2));               // held in the second (its ceiling: 30 %, 9830)
	TEST_ASSERT_EQUAL_INT32(first, cruise(st, 0, 0, 9000, 0, 1));               // down to the first: brought under its ceiling
	TEST_ASSERT_EQUAL_INT32(first, cruise(st, 0, 0, first, 0, 2));              // back to the second: never raised by itself
}


/** @brief The sub-gear block config: the A60H profile. */

static const SubGearCfg kSubGear {};


/** @brief One call of the sub-gear block. */

static int32_t subGear(SubGearState& st, int32_t mode, int32_t up, int32_t down, int32_t direction = 0)
{
	SubGearIo io { .mode = mode, .up = up, .down = down, .direction = direction, .sub = 0 };

	subgear_update(kSubGear, st, io);

	return io.sub;
}


void test_the_sub_gear_block_switches_on_and_off_at_a_stop_only(void)
{
	SubGearState st {};

	TEST_ASSERT_EQUAL_INT32(0, subGear(st, 1, 0, 0, 1));                         // rolling: refused
	subGear(st, 0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(1, subGear(st, 1, 0, 0));                            // at a stop: the first sub-gear
	subGear(st, 0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(0, subGear(st, 1, 0, 0));                            // off again
}


void test_the_sub_gear_block_goes_up_and_down_within_its_count(void)
{
	SubGearState st {};

	subGear(st, 1, 0, 0); subGear(st, 0, 0, 0);
	TEST_ASSERT_EQUAL_INT32(2, subGear(st, 0, 1, 0, 1));                         // up, while rolling
	subGear(st, 0, 0, 0, 1);
	TEST_ASSERT_EQUAL_INT32(3, subGear(st, 0, 1, 0, 1));
	subGear(st, 0, 0, 0, 1);
	TEST_ASSERT_EQUAL_INT32(3, subGear(st, 0, 1, 0, 1));                         // no fourth
	subGear(st, 0, 0, 0, 1);
	TEST_ASSERT_EQUAL_INT32(2, subGear(st, 0, 0, 1, 1));
	SubGearState off {};
	TEST_ASSERT_EQUAL_INT32(0, subGear(off, 0, 1, 0));                            // out of the mode: up does nothing
}


// ----- the switch alone ---------------------------------------------------------

static const SimSwitchCfg kSwitchCfg {};


/** @brief One call of the block; the controls at zero unless told. */

static int32_t switchCall(SimSwitchState& st, int32_t button, int32_t throttle = 0, int32_t steering = 0,
                          int32_t dump = 0, int32_t pedal = 0, int32_t direction = 0)
{
	SimSwitchIo io { .button = button, .throttle = throttle, .steering = steering, .dump = dump,
	                 .pedal = pedal, .direction = direction, .level = 0 };

	sim_switch_update(kSwitchCfg, st, io);

	return io.level;
}


void test_the_switch_block_toggles_on_a_press_at_zero(void)
{
	SimSwitchState st {};

	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 0));
	TEST_ASSERT_EQUAL_INT32(1, switchCall(st, 1));          // a press
	TEST_ASSERT_EQUAL_INT32(1, switchCall(st, 1));          // held: one press
	TEST_ASSERT_EQUAL_INT32(1, switchCall(st, 0));
	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1));          // the next press: off
}


void test_the_switch_block_refuses_each_control_off_zero_and_a_moving_machine(void)
{
	SimSwitchState st {};
	switchCall(st, 0);

	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1, 20000));   // throttle
	switchCall(st, 0);
	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1, 0, -20000));   // steering
	switchCall(st, 0);
	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1, 0, 0, 20000)); // dump
	switchCall(st, 0);
	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1, 0, 0, 0, 20000));   // pedal
	switchCall(st, 0);
	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1, 0, 0, 0, 0, 1));    // the machine rolls
	switchCall(st, 0);
	TEST_ASSERT_EQUAL_INT32(1, switchCall(st, 1));                   // all at zero: taken
}


void test_the_switch_block_does_not_keep_a_refused_press(void)
{
	SimSwitchState st {};
	switchCall(st, 0);

	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1, 20000));   // refused
	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1));          // the button is still down, the controls at zero: not a new press
}


void test_the_switch_block_takes_a_small_deviation_as_zero(void)
{
	SimSwitchState st {};
	switchCall(st, 0);

	TEST_ASSERT_EQUAL_INT32(1, switchCall(st, 1, 600, -600, 600, 600));
}


void test_the_switch_block_a_button_already_down_at_the_start_is_not_a_press(void)
{
	SimSwitchState st {};

	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1));
	TEST_ASSERT_EQUAL_INT32(0, switchCall(st, 1));
}


void test_the_blocks_of_the_simulation_run_in_the_simulation_only(void)
{
	TEST_ASSERT_EQUAL_UINT8(6u, chains_active_block_count());      // the blocks of the body: the switch of the level, the key, the lights (switch, beacon, work lights, flasher)
	pressSimButton();
	TEST_ASSERT_EQUAL_UINT8(11u, chains_active_block_count());     // + the brake of a reversal, the traction, the engine, the cruise, the sub-gears

	pressSimButton();
	TEST_ASSERT_EQUAL_UINT8(6u, chains_active_block_count());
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
// 3 BIS. THE COMMANDS OF THE LIGHTS
// =============================================================================

/** @brief The commands of the switch: position, low beam, high beam, cab. */

static void assertLights(bool lights, bool low, bool high, bool cab)
{
	TEST_ASSERT_EQUAL_MESSAGE(lights, getD(DigitalComBusID::LIGHTS_BUS),    "LIGHTS_BUS");
	TEST_ASSERT_EQUAL_MESSAGE(low,    getD(DigitalComBusID::LOW_BEAM_BUS),  "LOW_BEAM_BUS");
	TEST_ASSERT_EQUAL_MESSAGE(high,   getD(DigitalComBusID::HIGH_BEAM_BUS), "HIGH_BEAM_BUS");
	TEST_ASSERT_EQUAL_MESSAGE(cab,    getD(DigitalComBusID::CAB_LIGHT_BUS), "CAB_LIGHT_BUS");
}


/** @brief Every light off, the switch back at the position level, the beacon and the work lights off. */

static void lightsAtRest(void)
{
	setRunLevel(RunLevel::RUNNING);
	loops(2u);
	if (!getD(DigitalComBusID::LIGHTS_BUS)) { press(DigitalComBusID::LIGHT_SWITCH_BTN); }
	press(DigitalComBusID::LIGHT_DOWN_BTN);
	press(DigitalComBusID::LIGHT_DOWN_BTN);
	press(DigitalComBusID::LIGHT_SWITCH_BTN);
	if (getD(DigitalComBusID::BEACON_BUS))      { press(DigitalComBusID::BEACON_BTN); }
	if (getD(DigitalComBusID::WORK_LIGHTS_BUS)) { press(DigitalComBusID::WORK_LIGHTS_BTN); }
	assertLights(false, false, false, false);
	TEST_ASSERT_FALSE(getD(DigitalComBusID::BEACON_BUS));
	TEST_ASSERT_FALSE(getD(DigitalComBusID::WORK_LIGHTS_BUS));
}


void test_lights_the_switch_and_the_levels_add_up(void)
{
	lightsAtRest();

		// On: the position lights and the cab
	press(DigitalComBusID::LIGHT_SWITCH_BTN);
	assertLights(true, false, false, true);

		// Up: the low beam, then the high beam, stopped at the end
	press(DigitalComBusID::LIGHT_UP_BTN);
	assertLights(true, true, false, true);
	press(DigitalComBusID::LIGHT_UP_BTN);
	assertLights(true, true, true, true);
	press(DigitalComBusID::LIGHT_UP_BTN);
	assertLights(true, true, true, true);

		// Down: back to the low beam, then the position, never "off"
	press(DigitalComBusID::LIGHT_DOWN_BTN);
	assertLights(true, true, false, true);
	press(DigitalComBusID::LIGHT_DOWN_BTN);
	press(DigitalComBusID::LIGHT_DOWN_BTN);
	assertLights(true, false, false, true);
}


void test_lights_off_they_keep_their_level_and_ignore_the_arrows(void)
{
	lightsAtRest();
	press(DigitalComBusID::LIGHT_SWITCH_BTN);
	press(DigitalComBusID::LIGHT_UP_BTN);                      // the low beam

		// Off: everything off; the arrows do nothing
	press(DigitalComBusID::LIGHT_SWITCH_BTN);
	assertLights(false, false, false, false);
	press(DigitalComBusID::LIGHT_UP_BTN);
	assertLights(false, false, false, false);

		// On again: at the level left, not one higher
	press(DigitalComBusID::LIGHT_SWITCH_BTN);
	assertLights(true, true, false, true);
}


void test_lights_the_run_level_switches_the_commands_off(void)
{
	lightsAtRest();
	press(DigitalComBusID::LIGHT_SWITCH_BTN);
	press(DigitalComBusID::LIGHT_UP_BTN);
	press(DigitalComBusID::LIGHT_UP_BTN);                      // the high beam
	press(DigitalComBusID::BEACON_BTN);
	press(DigitalComBusID::WORK_LIGHTS_BTN);

		// SHUTDOWN is held by the run-level chain until a reset: the blocks are checked in it
		// directly (test_lights_the_switch_block_..., test_lights_the_toggle_block_...)
	const RunLevel litLevels[] = { RunLevel::STARTING, RunLevel::RUNNING, RunLevel::TURNING_OFF };
	const RunLevel offLevels[] = { RunLevel::IDLE, RunLevel::SLEEPING };

		// Lit: STARTING, RUNNING, TURNING_OFF (the inputs at rest: STARTING is not sent back to IDLE)
	setD(DigitalComBusID::INPUTS_SAFE_INIT, true);
	for (RunLevel level : litLevels) {
		setRunLevel(level);
		loops(2u);
		assertLights(true, true, true, true);
		TEST_ASSERT_TRUE(getD(DigitalComBusID::BEACON_BUS));
		TEST_ASSERT_TRUE(getD(DigitalComBusID::WORK_LIGHTS_BUS));
	}

		// Off elsewhere, without a keepInIdle: IDLE, SLEEPING
	for (RunLevel level : offLevels) {
		setRunLevel(level);
		loops(2u);
		assertLights(false, false, false, false);
		TEST_ASSERT_FALSE(getD(DigitalComBusID::BEACON_BUS));
		TEST_ASSERT_FALSE(getD(DigitalComBusID::WORK_LIGHTS_BUS));
	}

		// Back to RUNNING: as they were left
	setRunLevel(RunLevel::RUNNING);
	loops(2u);
	assertLights(true, true, true, true);
	TEST_ASSERT_TRUE(getD(DigitalComBusID::BEACON_BUS));
	TEST_ASSERT_TRUE(getD(DigitalComBusID::WORK_LIGHTS_BUS));
}


void test_lights_the_beacon_and_the_work_lights_toggle_apart(void)
{
	lightsAtRest();

	press(DigitalComBusID::BEACON_BTN);
	TEST_ASSERT_TRUE(getD(DigitalComBusID::BEACON_BUS));
	TEST_ASSERT_FALSE(getD(DigitalComBusID::WORK_LIGHTS_BUS));
	assertLights(false, false, false, false);

	press(DigitalComBusID::WORK_LIGHTS_BTN);
	TEST_ASSERT_TRUE(getD(DigitalComBusID::WORK_LIGHTS_BUS));

	press(DigitalComBusID::BEACON_BTN);
	TEST_ASSERT_FALSE(getD(DigitalComBusID::BEACON_BUS));
	TEST_ASSERT_TRUE(getD(DigitalComBusID::WORK_LIGHTS_BUS));
}


void test_lights_the_beacon_asks_its_mode_while_on(void)
{
	lightsAtRest();
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BEACON_MODE));

		// On: the first mode; off: 0
	press(DigitalComBusID::BEACON_BTN);
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(1u, getA(AnalogComBusID::BEACON_MODE), "the beacon on asks no mode");
	press(DigitalComBusID::BEACON_BTN);
	TEST_ASSERT_EQUAL_UINT16(0u, getA(AnalogComBusID::BEACON_MODE));

		// On, then out of the levels of the drive: 0, as the command
	press(DigitalComBusID::BEACON_BTN);
	setRunLevel(RunLevel::IDLE);
	loops(2u);
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(0u, getA(AnalogComBusID::BEACON_MODE), "a mode asked with the beacon off");
	setRunLevel(RunLevel::RUNNING);
	loops(2u);
	TEST_ASSERT_EQUAL_UINT16(1u, getA(AnalogComBusID::BEACON_MODE));
	press(DigitalComBusID::BEACON_BTN);

		// The block: another mode by its configuration
	const LightBeaconCfg third { .mode = 3u };
	LightBeaconState     st {};
	LightBeaconIo        io {};
	io.level = static_cast<int32_t>(RunLevel::RUNNING);
	light_beacon_update(third, st, io);
	io.button = 1;
	light_beacon_update(third, st, io);
	TEST_ASSERT_EQUAL_INT32(1, io.light);
	TEST_ASSERT_EQUAL_INT32(3, io.mode);
}


void test_lights_the_switch_block_keeps_the_position_lights_in_idle_on_demand(void)
{
	const LightSwitchCfg keep { .cabWithLights = true, .keepInIdle = true };
	LightSwitchState     st {};
	LightSwitchIo        io {};

	io.level = static_cast<int32_t>(RunLevel::RUNNING);
	light_switch_update(keep, st, io);                          // the first call: the buttons seen
	io.button = 1;
	light_switch_update(keep, st, io);                          // on
	io.button = 0;
	io.up     = 1;
	light_switch_update(keep, st, io);                          // the low beam
	TEST_ASSERT_EQUAL_INT32(1, io.low);

		// IDLE: the position lights only, without the beams nor the cab
	io.up    = 0;
	io.level = static_cast<int32_t>(RunLevel::IDLE);
	light_switch_update(keep, st, io);
	TEST_ASSERT_EQUAL_INT32(1, io.lights);
	TEST_ASSERT_EQUAL_INT32(0, io.low);
	TEST_ASSERT_EQUAL_INT32(0, io.high);
	TEST_ASSERT_EQUAL_INT32(0, io.cab);

		// SHUTDOWN, SLEEPING, an unknown level: off all the same
	const int32_t offLevels[] = { static_cast<int32_t>(RunLevel::SHUTDOWN), static_cast<int32_t>(RunLevel::SLEEPING),
	                              static_cast<int32_t>(RunLevel::COUNT), -1 };
	for (int32_t level : offLevels) {
		io.level = level;
		light_switch_update(keep, st, io);
		TEST_ASSERT_EQUAL_INT32_MESSAGE(0, io.lights, "a light on out of the run levels of the drive");
	}

		// Without the cab light
	const LightSwitchCfg noCab { .cabWithLights = false, .keepInIdle = false };
	io.level = static_cast<int32_t>(RunLevel::RUNNING);
	light_switch_update(noCab, st, io);
	TEST_ASSERT_EQUAL_INT32(1, io.lights);
	TEST_ASSERT_EQUAL_INT32(0, io.cab);
}


void test_lights_a_button_already_down_at_the_start_is_not_a_press(void)
{
	const LightSwitchCfg cfg {};
	LightSwitchState     st {};
	LightSwitchIo        io {};

	io.level  = static_cast<int32_t>(RunLevel::RUNNING);
	io.button = 1;
	light_switch_update(cfg, st, io);
	light_switch_update(cfg, st, io);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, io.lights, "a switch held at boot turned the lights on");

	const LightToggleCfg tcfg {};
	LightToggleState     tst {};
	LightToggleIo        tio {};

	tio.level  = static_cast<int32_t>(RunLevel::RUNNING);
	tio.button = 1;
	light_toggle_update(tcfg, tst, tio);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, tio.light, "a button held at boot turned the light on");

		// Released, then pressed: on
	tio.button = 0;
	light_toggle_update(tcfg, tst, tio);
	tio.button = 1;
	light_toggle_update(tcfg, tst, tio);
	TEST_ASSERT_EQUAL_INT32(1, tio.light);
}


void test_lights_the_toggle_block_keeps_its_light_in_idle_on_demand(void)
{
	const LightToggleCfg keep { .keepInIdle = true };
	LightToggleState     st {};
	LightToggleIo        io {};

	io.level = static_cast<int32_t>(RunLevel::RUNNING);
	light_toggle_update(keep, st, io);
	io.button = 1;
	light_toggle_update(keep, st, io);
	TEST_ASSERT_EQUAL_INT32(1, io.light);

	io.button = 0;
	io.level  = static_cast<int32_t>(RunLevel::IDLE);
	light_toggle_update(keep, st, io);
	TEST_ASSERT_EQUAL_INT32(1, io.light);

	io.level = static_cast<int32_t>(RunLevel::SHUTDOWN);
	light_toggle_update(keep, st, io);
	TEST_ASSERT_EQUAL_INT32(0, io.light);
}


/** @brief Over `n` loops, how often each indicator was lit. */

struct IndicatorCount { uint32_t left; uint32_t right; uint32_t both; uint32_t apart; };

static IndicatorCount countIndicators(uint32_t n)
{
	IndicatorCount c {};

	for (uint32_t i = 0u; i < n; ++i) {
		loops(1u);
		const bool l = getD(DigitalComBusID::INDICATOR_LEFT_BUS);
		const bool r = getD(DigitalComBusID::INDICATOR_RIGHT_BUS);
		c.left  += l ? 1u : 0u;
		c.right += r ? 1u : 0u;
		c.both  += (l && r) ? 1u : 0u;
		c.apart += (l != r) ? 1u : 0u;
	}
	return c;
}


void test_flasher_the_steering_held_blinks_its_side_and_the_centre_stops_it(void)
{
	setRunLevel(RunLevel::RUNNING);
	setA(AnalogComBusID::STEERING_STICK, kFull);                 // the positive side: the right
	loops(20u);                                                  // 400 ms: beyond the hold of 300 ms

		// 40 loops, 800 ms: more than a period of 667 ms, half lit
	const IndicatorCount c = countIndicators(40u);
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(0u, c.left, "the left indicator blinked for a right steering");
	TEST_ASSERT_TRUE_MESSAGE(c.right >= 15u && c.right <= 25u, "the right indicator is not half lit");
	TEST_ASSERT_FALSE(getD(DigitalComBusID::HAZARDS_BUS));

		// Back to the centre: off, and it stays off
	setA(AnalogComBusID::STEERING_STICK, kRest);
	loops(3u);
	const IndicatorCount off = countIndicators(40u);
	TEST_ASSERT_EQUAL_UINT32(0u, off.left + off.right);
}


void test_flasher_a_soft_fault_blinks_both_sides_in_step_in_idle(void)
{
	setA(AnalogComBusID::STEERING_STICK, kRest);
	setD(DigitalComBusID::FAILSAFE_SOFT, true);                  // the run-level chain sends the machine to IDLE
	loops(3u);

	const IndicatorCount c = countIndicators(40u);
	TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(RunLevel::IDLE), getA(AnalogComBusID::RUNLEVEL));
	TEST_ASSERT_TRUE(getD(DigitalComBusID::HAZARDS_BUS));
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(0u, c.apart, "the two sides of the hazards are not in step");
	TEST_ASSERT_TRUE_MESSAGE(c.both >= 15u && c.both <= 25u, "the hazards are not half lit");

		// The fault gone: off
	setD(DigitalComBusID::FAILSAFE_SOFT, false);
	setRunLevel(RunLevel::RUNNING);
	loops(3u);
	TEST_ASSERT_FALSE(getD(DigitalComBusID::HAZARDS_BUS));
	const IndicatorCount off = countIndicators(40u);
	TEST_ASSERT_EQUAL_UINT32(0u, off.left + off.right);
}


	/// The hours of a test of the block are counted from here: the clock never goes back.
static uint32_t s_flasherBase = 0u;

static void flasherStart(void) { s_flasherBase = s_now + 1000u; }


/** @brief One call of the flasher at the hour `at` of the test, the steering as a share of a side (permil). */

static LightFlasherIo flasherAt(const LightFlasherCfg& cfg, LightFlasherState& st, uint32_t at, int32_t steerPermil,
                                bool soft = false, RunLevel level = RunLevel::RUNNING)
{
	LightFlasherIo io {};

	s_now       = s_flasherBase + at;
	io.steering = static_cast<int32_t>(static_cast<int64_t>(CbusSide) * steerPermil / 1000);
	io.soft     = soft ? 1 : 0;
	io.level    = static_cast<int32_t>(level);
	light_flasher_update(cfg, st, io);
	return io;
}


void test_flasher_block_the_thresholds_the_hold_and_the_way_back(void)
{
	flasherStart();
	const LightFlasherCfg cfg {};
	LightFlasherState     st {};

		// Under 40 %: nothing, however long
	flasherAt(cfg, st, 1000u, 390);
	TEST_ASSERT_EQUAL_INT32(0, flasherAt(cfg, st, 2000u, 390).right);

		// Beyond 40 %: the side waits 300 ms
	flasherAt(cfg, st, 3000u, 410);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, flasherAt(cfg, st, 3290u, 410).right, "the indicator started before the hold");
	TEST_ASSERT_EQUAL_INT32(1, flasherAt(cfg, st, 3300u, 410).right);   // the first flash at once

		// Back to 21 %: it goes on; under 20 %: off
	TEST_ASSERT_EQUAL_INT32(1, flasherAt(cfg, st, 3310u, 210).right);
	TEST_ASSERT_EQUAL_INT32(0, flasherAt(cfg, st, 3320u, 190).right);
	TEST_ASSERT_EQUAL_INT32(0, flasherAt(cfg, st, 3500u, 300).right);   // beyond 20 %, under 40 %: stays off

		// A break in the hold starts it again
	flasherAt(cfg, st, 4000u, 410);
	flasherAt(cfg, st, 4200u, 300);
	flasherAt(cfg, st, 4250u, 410);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, flasherAt(cfg, st, 4500u, 410).right, "a break in the hold was not counted");
	TEST_ASSERT_EQUAL_INT32(1, flasherAt(cfg, st, 4550u, 410).right);

		// The left side, from the negative steering; inverted: the other way
	LightFlasherState left {};
	flasherAt(cfg, left, 5000u, -410);
	const LightFlasherIo l = flasherAt(cfg, left, 5300u, -410);
	TEST_ASSERT_EQUAL_INT32(1, l.left);
	TEST_ASSERT_EQUAL_INT32(0, l.right);

	const LightFlasherCfg inv { .inverted = true };
	LightFlasherState     ist {};
	flasherAt(inv, ist, 6000u, 410);
	const LightFlasherIo i = flasherAt(inv, ist, 6300u, 410);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(1, i.left, "inverted: the positive steering is the left side");
	TEST_ASSERT_EQUAL_INT32(0, i.right);
}


void test_flasher_block_the_rhythm_of_1_5_hz_half_lit(void)
{
	flasherStart();
	const LightFlasherCfg cfg {};
	LightFlasherState     st {};

	flasherAt(cfg, st, 1000u, 0, true);                                   // the hazards start: the first flash
	TEST_ASSERT_EQUAL_INT32(1, flasherAt(cfg, st, 1332u, 0, true).left);
	TEST_ASSERT_EQUAL_INT32(0, flasherAt(cfg, st, 1333u, 0, true).left);
	TEST_ASSERT_EQUAL_INT32(0, flasherAt(cfg, st, 1666u, 0, true).left);
	TEST_ASSERT_EQUAL_INT32(1, flasherAt(cfg, st, 1667u, 0, true).left);  // the next period
	TEST_ASSERT_EQUAL_INT32(1, flasherAt(cfg, st, 1667u, 0, true).right);

		// The flasher stopped, then started again: a flash at once, whatever the old phase
	flasherAt(cfg, st, 2000u, 0, false);
	TEST_ASSERT_EQUAL_INT32(1, flasherAt(cfg, st, 2100u, 0, true).left);
}


void test_flasher_block_the_hazards_by_run_level_and_over_the_indicator(void)
{
	flasherStart();
	const LightFlasherCfg cfg {};
	LightFlasherState     st {};

		// The right indicator on, then a soft fault: both sides, in step
	flasherAt(cfg, st, 1000u, 500);
	flasherAt(cfg, st, 1300u, 500);
	const LightFlasherIo h = flasherAt(cfg, st, 1310u, 500, true);
	TEST_ASSERT_EQUAL_INT32(1, h.hazards);
	TEST_ASSERT_EQUAL_INT32(h.right, h.left);

		// IDLE: the hazards; no automatic indicator
	TEST_ASSERT_EQUAL_INT32(1, flasherAt(cfg, st, 1320u, 500, true, RunLevel::IDLE).hazards);
	LightFlasherState idle {};
	flasherAt(cfg, idle, 2000u, 500, false, RunLevel::IDLE);
	const LightFlasherIo a = flasherAt(cfg, idle, 2400u, 500, false, RunLevel::IDLE);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, a.right, "an automatic indicator out of the levels of the drive");

		// SLEEPING, SHUTDOWN, an unknown level: nothing
	const RunLevel offLevels[] = { RunLevel::SLEEPING, RunLevel::SHUTDOWN, RunLevel::COUNT };
	for (RunLevel level : offLevels) {
		const LightFlasherIo o = flasherAt(cfg, st, 3000u, 500, true, level);
		TEST_ASSERT_EQUAL_INT32(0, o.hazards);
		TEST_ASSERT_EQUAL_INT32(0, o.left + o.right);
	}

		// runAtFailsafe false: no hazards, the automatic indicator still runs
	const LightFlasherCfg noHaz { .runAtFailsafe = false };
	LightFlasherState     nst {};
	TEST_ASSERT_EQUAL_INT32(0, flasherAt(noHaz, nst, 4000u, 0, true, RunLevel::IDLE).hazards);
	flasherAt(noHaz, nst, 5000u, 500, true);
	const LightFlasherIo n = flasherAt(noHaz, nst, 5300u, 500, true);
	TEST_ASSERT_EQUAL_INT32(0, n.hazards);
	TEST_ASSERT_EQUAL_INT32(1, n.right);
	TEST_ASSERT_EQUAL_INT32(0, n.left);
}


/** @brief One call of the flasher with the buttons by hand, at the hour `at` of the test. */

static LightFlasherIo manualAt(const LightFlasherCfg& cfg, LightFlasherState& st, uint32_t at, int32_t steerPermil,
                               bool left, bool right, RunLevel level = RunLevel::RUNNING)
{
	LightFlasherIo io {};

	s_now       = s_flasherBase + at;
	io.steering = static_cast<int32_t>(static_cast<int64_t>(CbusSide) * steerPermil / 1000);
	io.leftBtn  = left  ? 1 : 0;
	io.rightBtn = right ? 1 : 0;
	io.level    = static_cast<int32_t>(level);
	light_flasher_update(cfg, st, io);
	return io;
}


	/// A press of a side by hand, at `at` (down), then released 20 ms later; the io at the press.
static LightFlasherIo pressSide(const LightFlasherCfg& cfg, LightFlasherState& st, uint32_t at, bool left,
                                int32_t steerPermil = 0)
{
	const LightFlasherIo io = manualAt(cfg, st, at, steerPermil, left, !left);
	manualAt(cfg, st, at + 20u, steerPermil, false, false);
	return io;
}


void test_flasher_block_by_hand_on_off_and_the_other_side(void)
{
	flasherStart();
	const LightFlasherCfg cfg {};
	LightFlasherState     st {};

	manualAt(cfg, st, 0u, 0, false, false);                               // the first call: the buttons seen

		// Left on, at once; the same press off
	LightFlasherIo io = pressSide(cfg, st, 1000u, true);
	TEST_ASSERT_EQUAL_INT32(1, io.left);
	TEST_ASSERT_EQUAL_INT32(0, io.right);
	TEST_ASSERT_EQUAL_INT32(0, pressSide(cfg, st, 2000u, true).left);

		// Right on; left while right: it switches
	TEST_ASSERT_EQUAL_INT32(1, pressSide(cfg, st, 3000u, false).right);
	io = pressSide(cfg, st, 3667u, true);                                 // the rhythm goes on: a period after 3000
	TEST_ASSERT_EQUAL_INT32(1, io.left);
	TEST_ASSERT_EQUAL_INT32(0, io.right);

		// A button held: one press only (left on → off at the press, and it stays off while held)
	manualAt(cfg, st, 5000u, 0, true, false);
	TEST_ASSERT_EQUAL_INT32(kFlasherNone, st.manual);
	manualAt(cfg, st, 5100u, 0, true, false);
	manualAt(cfg, st, 5800u, 0, true, false);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(kFlasherNone, st.manual, "a held button toggled it again");

		// A button already down at the first call is not a press
	LightFlasherState held {};
	manualAt(cfg, held, 6000u, 0, true, false);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, manualAt(cfg, held, 6100u, 0, true, false).left,
	                                "a button held at boot turned the indicator on");
}


void test_flasher_block_by_hand_cancels_after_the_turn(void)
{
	flasherStart();
	const LightFlasherCfg cfg {};
	LightFlasherState     st {};

	manualAt(cfg, st, 0u, 0, false, false);
	pressSide(cfg, st, 1000u, false);                                     // right by hand

		// Not beyond 40 % towards its side: it stays
	manualAt(cfg, st, 1100u, 390, false, false);
	TEST_ASSERT_EQUAL_INT32(kFlasherRight, st.manual);
	manualAt(cfg, st, 1200u, 0, false, false);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(kFlasherRight, st.manual, "it cancelled without a turn");

		// The other way, far: it stays (a turn of the other side is no turn of its own)
	manualAt(cfg, st, 1300u, -800, false, false);
	manualAt(cfg, st, 1400u, 0, false, false);
	TEST_ASSERT_EQUAL_INT32(kFlasherRight, st.manual);

		// Beyond 40 % its way, back to 21 %: it stays; under 20 %: it cancels
	manualAt(cfg, st, 1500u, 410, false, false);
	manualAt(cfg, st, 1600u, 210, false, false);
	TEST_ASSERT_EQUAL_INT32(kFlasherRight, st.manual);
	const LightFlasherIo io = manualAt(cfg, st, 1700u, 190, false, false);
	TEST_ASSERT_EQUAL_INT32(kFlasherNone, st.manual);
	TEST_ASSERT_EQUAL_INT32(0, io.left + io.right);

		// The end of a turn to the right, the left asked meanwhile: back at the centre, the left stays
	pressSide(cfg, st, 1800u, false, 0);                                  // right by hand
	manualAt(cfg, st, 1900u, 500, false, false);                          // the turn to the right
	pressSide(cfg, st, 2000u, true, 500);                                 // the left asked, still turned right
	manualAt(cfg, st, 2100u, 0, false, false);                            // back at the centre
	TEST_ASSERT_EQUAL_INT32_MESSAGE(kFlasherLeft, st.manual, "the turn of the right cancelled the left asked after it");

		// inverted: its way is the other sign
	const LightFlasherCfg inv { .inverted = true };
	LightFlasherState     ist {};
	manualAt(inv, ist, 2000u, 0, false, false);
	pressSide(inv, ist, 2100u, false);                                    // right by hand
	manualAt(inv, ist, 2200u, -410, false, false);                        // inverted: the negative steering is the right
	manualAt(inv, ist, 2300u, 0, false, false);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(kFlasherNone, ist.manual, "inverted: the turn of its side was not seen");
}


void test_flasher_block_by_hand_over_the_automatic_under_the_hazards(void)
{
	flasherStart();
	const LightFlasherCfg cfg {};
	LightFlasherState     st {};

		// The automatic left on, then right by hand: the right only
	manualAt(cfg, st, 0u, -500, false, false);
	manualAt(cfg, st, 400u, -500, false, false);
	TEST_ASSERT_EQUAL_INT32(kFlasherLeft, st.side);
	LightFlasherIo io = pressSide(cfg, st, 500u, false, -500);
	TEST_ASSERT_EQUAL_INT32(0, io.left);

		// A soft fault: both sides
	LightFlasherIo h {};
	s_now      = s_flasherBase + 600u;
	h.steering = 0;
	h.soft     = 1;
	h.level    = static_cast<int32_t>(RunLevel::RUNNING);
	light_flasher_update(cfg, st, h);
	TEST_ASSERT_EQUAL_INT32(1, h.hazards);
	TEST_ASSERT_EQUAL_INT32(h.left, h.right);

		// MANUAL: the steering held starts nothing; by hand works
	const LightFlasherCfg handOnly { .indicators = FlasherMode::MANUAL };
	LightFlasherState     hst {};
	manualAt(handOnly, hst, 1000u, 500, false, false);
	io = manualAt(handOnly, hst, 1500u, 500, false, false);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, io.right, "MANUAL: an automatic indicator");
	TEST_ASSERT_EQUAL_INT32(1, pressSide(handOnly, hst, 2000u, true).left);

		// Out of the levels of the drive: forgotten, not back at RUNNING
	manualAt(handOnly, hst, 2100u, 0, false, false, RunLevel::IDLE);
	TEST_ASSERT_EQUAL_INT32(kFlasherNone, hst.manual);
	TEST_ASSERT_EQUAL_INT32(0, manualAt(handOnly, hst, 2200u, 0, false, false).left);

		// AUTO: a press does nothing; the steering held still starts its side
	const LightFlasherCfg autoOnly { .indicators = FlasherMode::AUTO };
	LightFlasherState     ast {};
	manualAt(autoOnly, ast, 3000u, 0, false, false);
	io = pressSide(autoOnly, ast, 3100u, true);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, io.left, "AUTO: a press turned an indicator on");
	TEST_ASSERT_EQUAL_INT32(kFlasherNone, ast.manual);
	manualAt(autoOnly, ast, 3200u, 500, false, false);
	TEST_ASSERT_EQUAL_INT32(1, manualAt(autoOnly, ast, 3500u, 500, false, false).right);
}


void test_flasher_a_button_by_hand_blinks_its_side(void)
{
	setRunLevel(RunLevel::RUNNING);
	setA(AnalogComBusID::STEERING_STICK, kRest);
	loops(2u);

	press(DigitalComBusID::INDICATOR_LEFT_BTN);
	const IndicatorCount c = countIndicators(40u);
	TEST_ASSERT_EQUAL_UINT32(0u, c.right);
	TEST_ASSERT_TRUE_MESSAGE(c.left >= 15u && c.left <= 25u, "the left indicator by hand is not half lit");

	press(DigitalComBusID::INDICATOR_LEFT_BTN);                           // the same press: off
	const IndicatorCount off = countIndicators(40u);
	TEST_ASSERT_EQUAL_UINT32(0u, off.left + off.right);
}


void test_the_flasher_is_found_with_its_setting(void)
{
	const CbBlock* flasher = chains_find_block("flasher");

	TEST_ASSERT_NOT_NULL_MESSAGE(flasher, "the chain flasher is a block");
	TEST_ASSERT_NOT_NULL(flasher->cfg);

	const LightFlasherCfg& cfg = *static_cast<const LightFlasherCfg*>(flasher->cfg);
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(667u, cfg.periodMs,         "its rhythm, as its chain sets it");
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(250u, cfg.linkJitterPermil, "its tolerance for the links");

	TEST_ASSERT_NULL_MESSAGE(chains_find_block("no_such_chain"), "an unknown name: none");
	TEST_ASSERT_NULL_MESSAGE(chains_find_block(nullptr),         "no name: none");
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
	RUN_TEST(test_sim_the_stick_covers_the_whole_range_and_the_gear_follows_the_speed);
	RUN_TEST(test_sim_a_shift_cuts_the_pull_the_wheels_hold_their_speed_and_the_gears_go_one_by_one);
	RUN_TEST(test_sim_the_engine_speed_never_falls_below_the_idle_nor_beyond_the_governor);
	RUN_TEST(test_sim_backwards_two_gears_pull_up_to_55_percent_of_the_top_speed);
	RUN_TEST(test_minimal_the_engine_speed_and_the_load_follow_the_stick);
	RUN_TEST(test_sim_the_cruise_control_holds_the_speed_by_hand_and_lets_go_at_the_brake);
	RUN_TEST(test_sim_the_cruise_control_on_square_up_goes_faster_by_steps_a_long_press_lets_go);
	RUN_TEST(test_sim_the_arrows_ask_a_gear_by_hand_and_a_long_press_gives_the_automatic_back);
	RUN_TEST(test_sim_a_sub_gear_spreads_the_stick_under_its_ceiling_and_slows_with_it);
	RUN_TEST(test_sim_the_direction_is_the_one_the_machine_goes);
	RUN_TEST(test_sim_a_reversal_brakes_then_waits_for_the_neutral);
	RUN_TEST(test_sim_at_the_speed_of_the_manoeuvres_a_reversal_goes_on_without_the_neutral);
	RUN_TEST(test_sim_at_the_speed_of_the_manoeuvres_an_emergency_brakes_hard_then_goes_the_other_way_without_the_neutral);
	RUN_TEST(test_sim_an_extreme_pull_is_an_emergency_brake_that_needs_the_neutral);
	RUN_TEST(test_sim_a_machine_stopped_for_long_goes_the_other_way_at_once);
	RUN_TEST(test_sim_the_pedal_stops_the_wheels);
	RUN_TEST(test_sim_the_pedal_and_the_reversal_do_not_add_up);
	RUN_TEST(test_sim_a_machine_that_is_not_running_forgets_the_way_it_came_from);
	RUN_TEST(test_the_button_is_lost_while_a_control_is_off_zero);
	RUN_TEST(test_the_button_is_lost_while_the_machine_rolls_and_taken_once_stopped);
	RUN_TEST(test_the_switch_block_toggles_on_a_press_at_zero);
	RUN_TEST(test_the_switch_block_refuses_each_control_off_zero_and_a_moving_machine);
	RUN_TEST(test_the_switch_block_does_not_keep_a_refused_press);
	RUN_TEST(test_the_switch_block_takes_a_small_deviation_as_zero);
	RUN_TEST(test_the_switch_block_a_button_already_down_at_the_start_is_not_a_press);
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
	RUN_TEST(test_the_traction_block_a_low_gear_pulls_harder);
	RUN_TEST(test_the_traction_block_pulls_less_with_less_torque);
	RUN_TEST(test_the_traction_block_a_part_of_the_demand_pulls_less_never_below_a_quarter);
	RUN_TEST(test_the_traction_block_no_pull_during_a_shift);
	RUN_TEST(test_the_traction_block_the_engine_brakes_harder_in_a_low_gear);
	RUN_TEST(test_the_traction_block_follows_the_cruise_speed_and_the_stick_beyond_it);
	RUN_TEST(test_the_traction_block_a_sub_gear_caps_the_speed_and_eases_the_pull);
	RUN_TEST(test_the_drivetrain_engine_speed_is_the_wheels_over_the_share_of_the_gear);
	RUN_TEST(test_the_drivetrain_torque_follows_the_curve_of_the_d16);
	RUN_TEST(test_the_drivetrain_converter_multiplies_at_a_stall_and_couples);
	RUN_TEST(test_the_drivetrain_wants_the_first_at_a_stop_and_the_sixth_at_the_top);
	RUN_TEST(test_the_drivetrain_policy_picks_among_the_playable_gears);
	RUN_TEST(test_the_drivetrain_backwards_has_two_gears_of_its_own_up_to_55_percent);
	RUN_TEST(test_the_engine_block_idles_in_the_first_at_a_stop);
	RUN_TEST(test_the_engine_block_revs_against_the_converter_at_a_stall);
	RUN_TEST(test_the_engine_block_speed_has_an_inertia_of_its_own);
	RUN_TEST(test_the_engine_block_shifts_up_one_gear_at_a_time_with_the_pull_cut);
	RUN_TEST(test_the_engine_block_goes_no_further_than_the_second_backwards);
	RUN_TEST(test_the_engine_block_waits_the_guard_before_a_choice_of_the_policy);
	RUN_TEST(test_the_engine_block_braking_asks_nothing_of_the_engine);
	RUN_TEST(test_the_engine_block_a_steady_speed_is_a_share_of_the_load);
	RUN_TEST(test_the_engine_block_by_hand_keeps_the_gear_asked_refuses_one_out_of_its_window_and_protects_the_engine);
	RUN_TEST(test_the_engine_block_by_hand_a_gear_down_the_policy_would_refuse_is_accepted_and_held);
	RUN_TEST(test_the_engine_block_an_arrow_held_3_s_goes_back_to_the_automatic);
	RUN_TEST(test_the_engine_block_the_manual_mode_lasts_through_a_stop_in_the_first);
	RUN_TEST(test_the_engine_block_in_a_sub_gear_the_arrows_are_not_for_the_gears);
	RUN_TEST(test_the_cruise_block_a_short_press_holds_the_speed_of_the_moment_off_or_on);
	RUN_TEST(test_the_cruise_block_a_long_press_lets_go_after_3_s);
	RUN_TEST(test_the_cruise_block_never_starts_on_a_standing_machine);
	RUN_TEST(test_the_cruise_block_lets_go_at_the_brake_the_stick_against_it_and_out_of_running);
	RUN_TEST(test_the_cruise_block_never_resumes_an_old_speed);
	RUN_TEST(test_the_cruise_block_up_and_down_move_the_speed_held_by_a_step_on_the_road);
	RUN_TEST(test_the_cruise_block_off_up_and_down_switch_it_on_a_step_away_from_the_speed_of_the_moment);
	RUN_TEST(test_the_cruise_block_in_a_sub_gear_up_and_down_move_the_speed_held_under_the_ceiling);
	RUN_TEST(test_the_cruise_block_in_a_sub_gear_works_by_hand_never_of_itself);
	RUN_TEST(test_the_cruise_block_a_lower_sub_gear_brings_the_speed_held_down_a_higher_one_never_raises_it);
	RUN_TEST(test_the_sub_gear_block_switches_on_and_off_at_a_stop_only);
	RUN_TEST(test_the_sub_gear_block_goes_up_and_down_within_its_count);
	RUN_TEST(test_the_blocks_of_the_simulation_run_in_the_simulation_only);
	RUN_TEST(test_back_to_minimal_the_steering_is_immediate_again);
	RUN_TEST(test_sim_a_machine_that_is_not_running_keeps_no_simulation_state);
	RUN_TEST(test_minimal_a_machine_that_is_not_running_still_follows_the_sticks);

	RUN_TEST(test_lights_the_switch_and_the_levels_add_up);
	RUN_TEST(test_lights_off_they_keep_their_level_and_ignore_the_arrows);
	RUN_TEST(test_lights_the_run_level_switches_the_commands_off);
	RUN_TEST(test_lights_the_beacon_and_the_work_lights_toggle_apart);
	RUN_TEST(test_lights_the_beacon_asks_its_mode_while_on);
	RUN_TEST(test_the_flasher_is_found_with_its_setting);
	RUN_TEST(test_lights_the_switch_block_keeps_the_position_lights_in_idle_on_demand);
	RUN_TEST(test_lights_a_button_already_down_at_the_start_is_not_a_press);
	RUN_TEST(test_lights_the_toggle_block_keeps_its_light_in_idle_on_demand);
	RUN_TEST(test_flasher_the_steering_held_blinks_its_side_and_the_centre_stops_it);
	RUN_TEST(test_flasher_a_soft_fault_blinks_both_sides_in_step_in_idle);
	RUN_TEST(test_flasher_block_the_thresholds_the_hold_and_the_way_back);
	RUN_TEST(test_flasher_block_the_rhythm_of_1_5_hz_half_lit);
	RUN_TEST(test_flasher_block_the_hazards_by_run_level_and_over_the_indicator);
	RUN_TEST(test_flasher_block_by_hand_on_off_and_the_other_side);
	RUN_TEST(test_flasher_block_by_hand_cancels_after_the_turn);
	RUN_TEST(test_flasher_block_by_hand_over_the_automatic_under_the_hazards);
	RUN_TEST(test_flasher_a_button_by_hand_blinks_its_side);

	UNITY_END();
}


void loop() {}

// EOF test_chains_volvo.cpp
