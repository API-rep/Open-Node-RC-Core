/******************************************************************************
 * @file  test_processors.cpp
 * @brief The processors one by one: what each one does with a fixed input is pinned.
 *
 * @details The net under the uniformisation of the processors (WIP ComBus
 *   processors, section 5).  Each processor is called directly, as the runner
 *   does, with its own configuration and a fixed input: what it writes (the
 *   pipeline value, the claim, the side output) is compared with what the
 *   code gave when the net was made.  A change of behaviour fails here.
 *
 *   The hour is a hand-made clock (`cb_time_set_source()`), so that a timed
 *   processor is played at any hour, the wrap-around of `millis()` to zero
 *   (49.7 days) included.
 *
 *   Two parts: the processors with no link to another one, then the processors
 *   of the traction (ramp, brake, cruise, and the gearbox module), which write in each other's configuration.
 *
 *   No jumper needed.  Run: pio test -e test_processors
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>

#include <core/system/combus/processors/cb_time.h>
#include <core/system/combus/processors/base/cb_bypass.h>
#include <core/system/combus/processors/base/cb_io.h>
#include <core/system/combus/processors/base/cb_reset.h>
#include <core/system/combus/processors/base/cb_runlevel.h>
#include <core/system/combus/processors/input/cb_btn.h>
#include <core/system/combus/processors/logic/cb_delay.h>
#include <core/system/combus/processors/logic/cb_or.h>
#include <core/system/combus/processors/math/cb_abs.h>
#include <core/system/combus/processors/math/cb_center.h>
#include <core/system/combus/processors/math/cb_scale.h>
#include <core/system/combus/processors/math/cb_max_of_two.h>
#include <core/system/combus/processors/math/cb_sign.h>
#include <core/system/combus/processors/modules/gear/cb_gear.h>
#include <core/system/combus/processors/modules/gear/gear_fsm.h>
#include <core/system/combus/processors/blocks/cb_rev_stick_brake.h>
#include <core/system/combus/processors/blocks/cb_two_speed.h>
#include <core/system/combus/processors/motion/cb_brake.h>
#include <core/system/combus/processors/motion/cb_cruise.h>
#include <core/system/combus/processors/motion/cb_dir.h>
#include <core/system/combus/processors/motion/cb_ramp.h>
#include <core/system/combus/combus_res.h>   // CbusNeutral
#include <struct/simulation_struct.h>        // DriveStateBus, DriveState


// =============================================================================
// 1. FIXTURE
// =============================================================================

/** @brief What a call of a processor leaves behind. */

struct Out {
	int32_t  value;      ///< Pipeline value after the call.
	bool     claimed;    ///< True when the processor claimed the chain.
	int32_t  outValue;   ///< Side output (`CbProc::outValue`), as the runner would commit it.
};


static uint32_t s_now = 0u;


/** @brief The hand-made clock. */

static uint32_t fakeNow(void)
{
	return s_now;
}


/**
 * @brief One call of a processor, as the runner does it.
 *
 * @param p        Processor (its `cfg` and `state` are set by the caller).
 * @param nowMs    Hour of the call.
 * @param inValue  Secondary input, as the runner injects it.
 * @param value    Pipeline value going in.
 */

static Out call(CbProc& p, uint32_t nowMs, int32_t inValue, int32_t value)
{
	bool claimed = false;

		// Set the hour and the secondary input, then call
	s_now      = nowMs;
	p.inValue  = inValue;
	p.fn(&p, value, claimed);

	return { value, claimed, p.outValue };
}


/** @brief Check one call against what is pinned. */

static void expect(const Out& got, int32_t value, bool claimed, int32_t outValue)
{
	TEST_ASSERT_EQUAL_INT32(value, got.value);
	TEST_ASSERT_EQUAL(claimed, got.claimed);
	TEST_ASSERT_EQUAL_INT32(outValue, got.outValue);
}


void setUp(void)
{
	cb_time_set_source(fakeNow);
	s_now = 0u;
}


void tearDown(void)
{
	cb_time_set_source(nullptr);
}


// =============================================================================
// 2. CB_BTN
// =============================================================================

static const CbBtnCfg kPushNow  { .bound = 7u, .holdMs = 0u,    .trigger = CbBtnTrigger::ON_PRESS   };
static const CbBtnCfg kPushHold { .bound = 7u, .holdMs = 3000u, .trigger = CbBtnTrigger::ON_PRESS   };
static const CbBtnCfg kRelNow   { .bound = 7u, .holdMs = 0u,    .trigger = CbBtnTrigger::ON_RELEASE };
static const CbBtnCfg kRelHold  { .bound = 7u, .holdMs = 1000u, .trigger = CbBtnTrigger::ON_RELEASE };


void test_btn_push_fires_once_per_press(void)
{
	CbBtnState st {};
	CbProc     p  { .fn = cb_btn_push_fn, .cfg = &kPushNow, .state = &st };

	expect(call(p, 0u,  0u, 5u), 5u, false, 0u);
	expect(call(p, 10u, 1u, 5u), 7u, true,  0u);   // press: fires
	expect(call(p, 20u, 1u, 5u), 5u, false, 0u);   // held: the repeat guard
	expect(call(p, 30u, 0u, 5u), 5u, false, 0u);   // release
	expect(call(p, 40u, 1u, 5u), 7u, true,  0u);   // press again: fires again
}


void test_btn_push_with_a_hold_fires_when_the_hold_is_reached(void)
{
	CbBtnState st {};
	CbProc     p  { .fn = cb_btn_push_fn, .cfg = &kPushHold, .state = &st };

	expect(call(p, 100u,  1u, 5u), 5u, false, 0u);
	expect(call(p, 3099u, 1u, 5u), 5u, false, 0u);   // 2999 ms: not yet
	expect(call(p, 3100u, 1u, 5u), 7u, true,  0u);   // 3000 ms: fires
	expect(call(p, 3200u, 1u, 5u), 5u, false, 0u);   // held: once
}


void test_btn_push_hold_across_the_wrap_of_millis(void)
{
	CbBtnState st {};
	CbProc     p  { .fn = cb_btn_push_fn, .cfg = &kPushHold, .state = &st };

		// Pressed 256 ms before the counter goes back to 0
	expect(call(p, 0xFFFFFF00u, 1u, 5u), 5u, false, 0u);
	expect(call(p, 2743u,       1u, 5u), 5u, false, 0u);   // 2999 ms later
	expect(call(p, 2744u,       1u, 5u), 7u, true,  0u);   // 3000 ms later
}


void test_btn_release_fires_on_the_falling_edge(void)
{
	CbBtnState st {};
	CbProc     p  { .fn = cb_btn_push_fn, .cfg = &kRelNow, .state = &st };

	expect(call(p, 0u,  1u, 5u), 5u, false, 0u);   // pressed: nothing
	expect(call(p, 50u, 0u, 5u), 7u, true,  0u);   // released: fires
	expect(call(p, 60u, 0u, 5u), 5u, false, 0u);   // nothing on a long release
}


void test_btn_release_with_a_hold_needs_a_long_press(void)
{
	CbBtnState st {};
	CbProc     p  { .fn = cb_btn_push_fn, .cfg = &kRelHold, .state = &st };

	expect(call(p, 0u,    1u, 5u), 5u, false, 0u);
	expect(call(p, 500u,  0u, 5u), 5u, false, 0u);   // 500 ms: too short
	expect(call(p, 600u,  1u, 5u), 5u, false, 0u);
	expect(call(p, 1700u, 0u, 5u), 7u, true,  0u);   // 1100 ms: fires
}


void test_btn_inc_stops_at_its_bound(void)
{
	CbBtnState st {};
	CbBtnCfg   cfg { .bound = 3u, .holdMs = 0u, .trigger = CbBtnTrigger::ON_PRESS };
	CbProc     p   { .fn = cb_btn_inc_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u,  1u, 2u), 3u, true, 0u);    // 2 -> 3
	expect(call(p, 10u, 0u, 3u), 3u, false, 0u);
	expect(call(p, 20u, 1u, 3u), 3u, true, 0u);    // at the bound: stays, claims
}


void test_btn_dec_stops_at_its_bound(void)
{
	CbBtnState st {};
	CbBtnCfg   cfg { .bound = 1u, .holdMs = 0u, .trigger = CbBtnTrigger::ON_PRESS };
	CbProc     p   { .fn = cb_btn_dec_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u,  1u, 2u), 1u, true, 0u);    // 2 -> 1
	expect(call(p, 10u, 0u, 1u), 1u, false, 0u);
	expect(call(p, 20u, 1u, 1u), 1u, true, 0u);    // at the bound: stays, claims
}


void test_btn_toggle_flips_between_zero_and_its_bound(void)
{
	CbBtnState st {};
	CbBtnCfg   cfg { .bound = 1u, .holdMs = 0u, .trigger = CbBtnTrigger::ON_PRESS };
	CbProc     p   { .fn = cb_btn_toggle_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u,  1u, 0u), 1u, true,  0u);   // off -> on
	expect(call(p, 10u, 0u, 1u), 1u, false, 0u);
	expect(call(p, 20u, 1u, 1u), 0u, true,  0u);   // on -> off
	expect(call(p, 30u, 0u, 0u), 0u, false, 0u);
	expect(call(p, 40u, 1u, 5u), 0u, true,  0u);   // any non-zero value goes off
}


// =============================================================================
// 3. CB_DELAY
// =============================================================================

void test_delay_holds_the_chain_until_the_input_has_been_true_long_enough(void)
{
	CbDelayState st {};
	CbDelayCfg   cfg { .delayMs = 500u, .whileZeroOnly = false };
	CbProc       p   { .fn = cb_delay_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u,   0u, 1u), 1u, true,  0u);    // input false: held
	expect(call(p, 10u,  1u, 1u), 1u, true,  0u);    // rising edge: the delay starts
	expect(call(p, 509u, 1u, 1u), 1u, true,  0u);    // 499 ms: still held
	expect(call(p, 510u, 1u, 1u), 1u, false, 0u);    // 500 ms: open
	expect(call(p, 600u, 0u, 1u), 1u, true,  0u);    // input false again: held
}


void test_delay_starts_again_after_a_bounce(void)
{
	CbDelayState st {};
	CbDelayCfg   cfg { .delayMs = 500u, .whileZeroOnly = false };
	CbProc       p   { .fn = cb_delay_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u,   1u, 1u), 1u, true,  0u);
	expect(call(p, 400u, 0u, 1u), 1u, true,  0u);    // opens for a moment
	expect(call(p, 450u, 1u, 1u), 1u, true,  0u);    // rises again: the delay starts again
	expect(call(p, 900u, 1u, 1u), 1u, true,  0u);    // 450 ms since the second rise
	expect(call(p, 950u, 1u, 1u), 1u, false, 0u);    // 500 ms: open
}


void test_delay_while_zero_only_never_holds_a_release(void)
{
	CbDelayState st {};
	CbDelayCfg   cfg { .delayMs = 500u, .whileZeroOnly = true };
	CbProc       p   { .fn = cb_delay_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u,  0u, 1u), 1u, false, 0u);     // value non-zero: a release, not held
	expect(call(p, 10u, 1u, 0u), 0u, true,  0u);     // value 0: an engagement, held
}


void test_delay_across_the_wrap_of_millis(void)
{
	CbDelayState st {};
	CbDelayCfg   cfg { .delayMs = 500u, .whileZeroOnly = false };
	CbProc       p   { .fn = cb_delay_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0xFFFFFF00u, 1u, 1u), 1u, true,  0u);   // the delay starts 256 ms before 0
	expect(call(p, 243u,        1u, 1u), 1u, true,  0u);   // 499 ms later
	expect(call(p, 244u,        1u, 1u), 1u, false, 0u);   // 500 ms later
}


// =============================================================================
// 4. LOGIC, MATH AND DIRECTION
// =============================================================================

void test_or_latches_a_fault_and_rearms_its_side_output(void)
{
	CbProc p { .fn = cb_or_fn };

	expect(call(p, 0u, 0u, 0u), 0u, false, 1u);
	expect(call(p, 0u, 1u, 0u), 1u, false, 1u);
	expect(call(p, 0u, 1u, 1u), 1u, false, 1u);
}


void test_abs_gives_the_magnitude_and_the_sign(void)
{
	CbProc p { .fn = cb_abs_fn };

	expect(call(p, 0u, 0, 100),    100,   false, 1);
	expect(call(p, 0u, 0, 0),      0,     false, 1);
	expect(call(p, 0u, 0, -1),     1,     false, 0);
	expect(call(p, 0u, 0, -32767), 32767, false, 0);
	expect(call(p, 0u, 0, 32768),  32768, false, 1);   // the full travel forward keeps its sign
}


void test_center_subtracts_its_neutral(void)
{
	CbCenterCfg cfg { .neutral = 32767u };
	CbProc      p   { .fn = cb_center_fn, .cfg = &cfg };

	expect(call(p, 0u, 0, 32767), 0,      false, 0);
	expect(call(p, 0u, 0, 0),     -32767, false, 0);
	expect(call(p, 0u, 0, 32768), 1,      false, 0);
	expect(call(p, 0u, 0, 65535), 32768,  false, 0);
}


void test_scale_maps_the_input_range_on_the_output_range(void)
{
	CbScaleCfg cfg { .inMax = 32767u, .outMax = 1000u, .outMin = 0u };
	CbProc     p   { .fn = cb_scale_fn, .cfg = &cfg };

	expect(call(p, 0u, 0u, 0u),     0u,    false, 0u);
	expect(call(p, 0u, 0u, 16384u), 500u,  false, 0u);
	expect(call(p, 0u, 0u, 32767u), 1000u, false, 0u);
}


void test_scale_with_an_output_floor(void)
{
	CbScaleCfg cfg { .inMax = 32767u, .outMax = 1000u, .outMin = 200u };
	CbProc     p   { .fn = cb_scale_fn, .cfg = &cfg };

	expect(call(p, 0u, 0u, 0u),     200u,  false, 0u);
	expect(call(p, 0u, 0u, 16384u), 600u,  false, 0u);
	expect(call(p, 0u, 0u, 32767u), 1000u, false, 0u);
}


void test_dir_encodes_the_direction_of_travel(void)
{
	CbDirCfg cfg { .neutral = 32767u };
	CbProc   p   { .fn = cb_dir_fn, .cfg = &cfg };

	expect(call(p, 0u, 0u, 40000u), 40000u, false, 3u);   // forward
	expect(call(p, 0u, 0u, 20000u), 20000u, false, 1u);   // reverse
	expect(call(p, 0u, 0u, 32767u), 32767u, false, 0u);   // standing
}


// =============================================================================
// 5. BASE
// =============================================================================

void test_bypass_claims_while_its_condition_holds(void)
{
	CbProc p { .fn = cb_bypass_fn, .cfg = nullptr };

	expect(call(p, 0u, 0u, 9u), 9u, false, 0u);
	expect(call(p, 0u, 1u, 9u), 9u, true,  0u);   // no force value: the value passes
}


void test_bypass_forces_its_value_on_the_claim(void)
{
	CbBypassCfg cfg { .forceValue = 500u, .offsetOnClaim = 0 };
	CbProc      p   { .fn = cb_bypass_fn, .cfg = &cfg };

	expect(call(p, 0u, 0u, 9u), 9u,   false, 0u);
	expect(call(p, 0u, 1u, 9u), 500u, true,  0u);
}


void test_reset_gives_zero(void)
{
	CbProc p { .fn = cb_reset_fn };

	expect(call(p, 0u, 0u, 1234u), 0u, false, 0u);
}


void test_in_takes_the_secondary_input_and_out_gives_the_value(void)
{
	CbProc in  { .fn = cb_in_fn };
	CbProc out { .fn = cb_out_fn };

	expect(call(in,  0u, 77u, 5u), 77u, false, 0u);
	expect(call(out, 0u, 0u,  88u), 88u, false, 88u);
}


void test_the_pipeline_carries_32_bits(void)
{
	CbProc in  { .fn = cb_in_fn };
	CbProc out { .fn = cb_out_fn };

		// A negative value and a value beyond 16 bits pass as they are
	expect(call(in,  0u, -32768, 0), -32768, false, 0);
	expect(call(in,  0u, 100000, 0), 100000, false, 0);
	expect(call(out, 0u, 0,     -5), -5,     false, -5);
}


void test_runlevel_continuous_pins_the_level_while_the_lever_holds(void)
{
	CbRunlevelCfg cfg { .high = RunLevel::STARTING, .low = std::nullopt, .claim = true };
	CbProc        p   { .fn = cb_runlevel_fn, .cfg = &cfg };
	const uint16_t idle     = static_cast<uint16_t>(RunLevel::IDLE);
	const uint16_t starting = static_cast<uint16_t>(RunLevel::STARTING);

	expect(call(p, 0u, 1u, idle), starting, true,  0u);   // lever on: writes and claims
	expect(call(p, 0u, 0u, idle), idle,     false, 0u);   // lever off, no `low`: nothing
}


void test_runlevel_bound_to_a_level_acts_only_there(void)
{
	CbRunlevelCfg cfg { .high = RunLevel::STARTING, .low = std::nullopt, .claim = false, .from = RunLevel::IDLE };
	CbProc        p   { .fn = cb_runlevel_fn, .cfg = &cfg };
	const uint16_t idle     = static_cast<uint16_t>(RunLevel::IDLE);
	const uint16_t running  = static_cast<uint16_t>(RunLevel::RUNNING);
	const uint16_t starting = static_cast<uint16_t>(RunLevel::STARTING);

	expect(call(p, 0u, 1u, idle),    starting, false, 0u);   // from IDLE: writes, no claim
	expect(call(p, 0u, 1u, running), running,  false, 0u);   // another level: nothing
}


void test_runlevel_once_acts_on_a_change_of_the_lever_only(void)
{
	CbRunlevelOnceState st {};
	CbRunlevelCfg       cfg { .high = RunLevel::STARTING, .low = RunLevel::IDLE, .claim = true };
	CbProc              p   { .fn = cb_runlevel_once_fn, .cfg = &cfg, .state = &st };
	const uint16_t idle     = static_cast<uint16_t>(RunLevel::IDLE);
	const uint16_t running  = static_cast<uint16_t>(RunLevel::RUNNING);
	const uint16_t starting = static_cast<uint16_t>(RunLevel::STARTING);

	expect(call(p, 0u, 1u, idle),    starting, true,  0u);   // 0 -> 1: acts
	expect(call(p, 0u, 1u, running), running,  false, 0u);   // held: nothing
	expect(call(p, 0u, 0u, running), idle,     true,  0u);   // 1 -> 0: `low`
}


void test_runlevel_hold_claims_on_the_held_level(void)
{
	CbRunlevelHoldCfg cfg { .hold = RunLevel::HALT };
	CbProc            p   { .fn = cb_runlevel_hold_fn, .cfg = &cfg };
	const uint16_t halt    = static_cast<uint16_t>(RunLevel::HALT);
	const uint16_t running = static_cast<uint16_t>(RunLevel::RUNNING);

	expect(call(p, 0u, 0u, running), running, false, 0u);
	expect(call(p, 0u, 0u, halt),    halt,    true,  0u);
}


// =============================================================================
// 6. CB_RAMP
// =============================================================================

	/// A symmetric ramp: a tick every 20 ms, 100 units away from neutral, 50 toward it.
static CbRampCfg rampCfg(void)
{
	return { .rampTimeMs = 20u, .accelSteps = 100u, .accelDownSteps = 0u, .extAccelSteps = 0, .brakeSteps = 50u,
	         .extBrakeSteps = 0, .neutralBand = 0u, .resetRamp = false };
}


void test_ramp_sym_climbs_by_its_acceleration_step_and_comes_back_by_its_brake_step(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 1000u, 0u, 7233), 0, false, 0u);   // first call: starts at neutral, no tick yet
	expect(call(p, 1019u, 0u, 7233), 0, false, 0u);   // 19 ms: no tick
	expect(call(p, 1020u, 0u, 7233), 100, false, 0u);   // tick: +100
	expect(call(p, 1040u, 0u, 7233), 200, false, 0u);
	expect(call(p, 1060u, 0u, 0), 150, false, 0u);   // toward neutral: -50
	expect(call(p, 1080u, 0u, 0), 100, false, 0u);
}


void test_ramp_sym_stops_on_its_target(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 1000u, 0u, 33), 0, false, 0u);
	expect(call(p, 1020u, 0u, 33), 33, false, 0u);   // 33 units left, less than a step
	expect(call(p, 1040u, 0u, 33), 33, false, 0u);
}


void test_ramp_sym_neutral_band_snaps_the_target_to_neutral(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

	cfg.neutralBand = 1000u;
	expect(call(p, 1000u, 0u, 233), 0, false, 0u);
	expect(call(p, 1020u, 0u, 233), 0, false, 0u);   // 233 above neutral: inside the band
	expect(call(p, 1040u, 0u, 1233), 100, false, 0u);   // 1233 above: outside, it climbs
}


void test_ramp_sym_negative_direction_uses_the_down_step_when_there_is_one(void)
{
	CbRampState stA {};
	CbRampState stB {};
	CbRampCfg   cfgA = rampCfg();
	CbRampCfg   cfgB = rampCfg();
	CbProc      pA   { .fn = cb_sym_ramp_fn, .cfg = &cfgA, .state = &stA };
	CbProc      pB   { .fn = cb_sym_ramp_fn, .cfg = &cfgB, .state = &stB };

	cfgB.accelDownSteps = 300u;
	call(pA, 1000u, 0u, -7767);
	call(pB, 1000u, 0u, -7767);
	expect(call(pA, 1020u, 0u, -7767), -100, false, 0u);   // no down step: the acceleration step, 100
	expect(call(pB, 1020u, 0u, -7767), -300, false, 0u);   // down step: 300
}


void test_ramp_sym_live_modifiers_change_the_steps_and_never_below_one(void)
{
	CbRampState stA {};
	CbRampState stB {};
	CbRampCfg   cfgA = rampCfg();
	CbRampCfg   cfgB = rampCfg();
	CbProc      pA   { .fn = cb_sym_ramp_fn, .cfg = &cfgA, .state = &stA };
	CbProc      pB   { .fn = cb_sym_ramp_fn, .cfg = &cfgB, .state = &stB };

		// A: climb to 32967, then come back with a brake modifier of +60 (50 + 60 = 110)
	call(pA, 1000u, 0u, 7233);
	call(pA, 1020u, 0u, 7233);
	call(pA, 1040u, 0u, 7233);
	cfgA.extBrakeSteps = 60;
	expect(call(pA, 1060u, 0u, 0), 90, false, 0u);

		// B: an acceleration modifier of -1000 gives a negative step: floored to 1
	cfgB.extAccelSteps = -1000;
	call(pB, 1000u, 0u, 7233);
	expect(call(pB, 1020u, 0u, 7233), 1, false, 0u);
}


void test_ramp_sym_dyncfg_takes_the_place_of_cfg(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbRampCfg   dyn = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .dynCfg = &dyn, .state = &st };

	dyn.accelSteps = 500u;
	call(p, 1000u, 0u, 7233);
	expect(call(p, 1020u, 0u, 7233), 500, false, 0u);   // the step of dyn, 500
}


void test_ramp_sym_reset_request_restarts_the_timer_and_clears_itself(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbRampCfg   dyn = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .dynCfg = &dyn, .state = &st };

	call(p, 1000u, 0u, 7233);
	dyn.resetRamp = true;
	expect(call(p, 1020u, 0u, 7233), 0, false, 0u);   // the tick of 1020 is postponed
	TEST_ASSERT_FALSE(dyn.resetRamp);
	expect(call(p, 1040u, 0u, 7233), 100, false, 0u);
}


void test_ramp_sym_across_the_wrap_of_millis(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

	call(p, 0xFFFFFFF0u, 0u, 7233);
	expect(call(p, 3u, 0u, 7233), 0, false, 0u);   // 19 ms later
	expect(call(p, 4u, 0u, 7233), 100, false, 0u);   // 20 ms later: the tick
}


void test_ramp_sym_a_tick_on_zero_keeps_the_position(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

		// A 16 ms ramp: the tick falls exactly when millis() is 0
	cfg.rampTimeMs = 16u;
	call(p, 0xFFFFFFF0u, 0u, 7233);
	expect(call(p, 0u,  0u, 7233), 100, false, 0u);   // tick on zero
	expect(call(p, 16u, 0u, 7233), 200, false, 0u);   // the position goes on, it is not reset
}


void test_ramp_uni_starts_at_zero_and_snaps_to_zero_in_its_band(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_uni_ramp_fn, .cfg = &cfg, .state = &st };

	cfg.neutralBand = 30u;
	expect(call(p, 1000u, 0u, 1000u), 0u,   false, 0u);
	expect(call(p, 1020u, 0u, 1000u), 100u, false, 0u);   // away from 0: +100
	expect(call(p, 1040u, 0u, 1000u), 200u, false, 0u);
	expect(call(p, 1060u, 0u, 20u),   150u, false, 0u);   // target in the band: 0, the brake step -50
	expect(call(p, 1080u, 0u, 0u),    100u, false, 0u);
}


// =============================================================================
// 7. CB_BRAKE
// =============================================================================

	/// A brake: at most 20000, a hold of 400 ms after a reverse brake, 200 ramp steps at full brake.
static CbBrakeCfg brakeCfg(CbRampCfg* ramp)
{
	return { .maxBrake = 20000u, .reverseHoldMs = 400u, .dynRampCfg = ramp, .maxBrakeStep = 200u, .brakeScalePct = 100u,
	         .revBrakeScalePct = 100u, .revBrakeDeadBand = 0u };
}


void test_brake_input_follows_a_square_curve(void)
{
	CbBrakeState st {};
	CbProc       p { .fn = cb_brake_fn, .state = &st };

	call(p, 0u, 0u, 0u);
	TEST_ASSERT_EQUAL_UINT16(0u, st.brakeVal);
	call(p, 0u, 32768u, 0u);
	TEST_ASSERT_EQUAL_UINT16(8192u, st.brakeVal);
	call(p, 0u, 65535u, 0u);
	TEST_ASSERT_EQUAL_UINT16(32767u, st.brakeVal);
}


void test_brake_reverse_brake_follows_the_opposite_stick(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

		// Going forward (ramp above neutral), the stick pulled back to 20000
	expect(call(p, 1000u, -12767, 7233), 7233, false, 12767u);
	TEST_ASSERT_EQUAL_INT16(77, ramp.extBrakeSteps);

		// Going in reverse, the stick pushed to 45000
	expect(call(p, 1010u, 12233, -12767), -12767, false, 12233u);
}


void test_brake_is_capped_at_its_maximum_and_scaled(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 1000u, -32767, 7233), 7233, false, 20000u);   // full stick: capped
	TEST_ASSERT_EQUAL_INT16(122, ramp.extBrakeSteps);

	cfg.revBrakeScalePct = 150u;
	expect(call(p, 1010u, -12767, 7233), 7233, false, 19150u);   // 12767 x 1.5
}


void test_brake_input_merges_by_the_greater(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	cfg.brakeScalePct = 50u;
	st.brakeVal       = 10000u;
	expect(call(p, 1000u, 0, 0), 0, false, 5000u);   // the pedal alone, half: 5000
	TEST_ASSERT_EQUAL_INT16(30, ramp.extBrakeSteps);
}


void test_brake_without_a_linked_ramp_still_gives_its_output(void)
{
	CbBrakeCfg   cfg = brakeCfg(nullptr);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 1000u, -12767, 7233), 7233, false, 12767u);
}


void test_brake_holds_after_a_reverse_brake_for_its_hold_time(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	call(p, 1000u, -12767, 7233);                                  // reverse brake engaged
	expect(call(p, 1100u, 0, 7233), 7233, false, 20000u);   // released: the hold starts
	expect(call(p, 1499u, 0, 7233), 7233, false, 20000u);   // 399 ms: still held
	expect(call(p, 1500u, 0, 7233), 7233, false, 0u);       // 400 ms: over
	TEST_ASSERT_EQUAL_INT16(0, ramp.extBrakeSteps);
}


void test_brake_hold_that_straddles_the_wrap_of_millis_still_holds(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	call(p, 0xFFFFFE00u, -12767, 7233);                                  // reverse brake engaged
	expect(call(p, 0xFFFFFF00u, 0, 7233), 7233, false, 20000u);   // released: the hold starts
	expect(call(p, 100u,        0, 7233), 7233, false, 20000u);   // 356 ms later: still held
	expect(call(p, 144u,        0, 7233), 7233, false, 0u);       // 400 ms later: over
}


void test_brake_a_finished_hold_never_comes_back_after_the_wrap_of_millis(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

		// A hold near the end of the counter, finished long before the wrap
	call(p, 4000000000u, -12767, 7233);
	call(p, 4000000100u, 0, 7233);
	expect(call(p, 4000000600u, 0, 7233), 7233, false, 0u);

		// The counter went round: nobody asks for a brake
	expect(call(p, 1000u, 0, 7233), 7233, false, 0u);
}


// =============================================================================
// 8. CB_CRUISE
// =============================================================================

void test_cruise_normal_holds_a_floor_and_follows_a_higher_speed(void)
{
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = false, .dynRampCfg = nullptr, .rampState = nullptr };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u, 0u, 7233), 7233, false, 0u);   // not active: passes
	st.active = true;
	expect(call(p, 0u, 0u, 7233), 7233, false, 0u);   // rising edge: latches 40000
	expect(call(p, 0u, 0u, 12233), 12233, false, 0u);   // faster: the floor follows
	expect(call(p, 0u, 0u, 8233), 12233, false, 0u);   // slower: held at the floor
}


void test_cruise_normal_in_reverse_a_higher_speed_is_a_lower_value(void)
{
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = false, .dynRampCfg = nullptr, .rampState = nullptr };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	st.active = true;
	expect(call(p, 0u, 0u, -7767), -7767, false, 0u);
	expect(call(p, 0u, 0u, -12767), -12767, false, 0u);   // faster in reverse
	expect(call(p, 0u, 0u, -4767), -12767, false, 0u);   // slower: held
	expect(call(p, 0u, 0u, 7233), -12767, false, 0u);   // the other direction: held too
}


void test_cruise_normal_deactivates_on_braking_and_syncs_the_ramp(void)
{
	CbRampCfg     ramp = rampCfg();
	CbRampState   rs {};
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = false, .dynRampCfg = &ramp, .rampState = &rs };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	st.active = true;
	call(p, 0u, 0u, 12233);
	ramp.extBrakeSteps = 10;                                // the brake processor is acting
	expect(call(p, 0u, 0u, 8233), 8233, false, 0u);     // passes through this cycle
	TEST_ASSERT_FALSE(st.active);
	TEST_ASSERT_EQUAL_INT32(12233, rs.currentPos);        // the ramp resumes from the held value
}


void test_cruise_hold_speed_follows_down_when_braking_and_holds_the_floor_otherwise(void)
{
	CbRampCfg     ramp = rampCfg();
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = true, .dynRampCfg = &ramp, .rampState = nullptr };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u, 1u, 7233), 7233, false, 0u);   // activated by its input: latches 40000
	expect(call(p, 0u, 1u, 2233), 7233, false, 0u);   // slower: floor
	ramp.extBrakeSteps = 10;
	expect(call(p, 0u, 1u, 2233), 2233, false, 0u);   // braking: follows down
	ramp.extBrakeSteps = 0;
	expect(call(p, 0u, 1u, -2767), 2233, false, 0u);   // the new floor
}


void test_cruise_hold_speed_syncs_the_ramp_when_its_input_falls(void)
{
	CbRampState   rs {};
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = true, .dynRampCfg = nullptr, .rampState = &rs };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	call(p, 0u, 1u, 7233);
	expect(call(p, 0u, 0u, 5233), 5233, false, 0u);   // input off: passes
	TEST_ASSERT_EQUAL_INT32(7233, rs.currentPos);
}


void test_cruise_helpers_copy_the_channels_into_the_state(void)
{
	CbCruiseState st {};
	CbProc        sync { .fn = cb_cruise_sync_fn, .state = &st };
	CbProc        upd  { .fn = cb_cruise_upd_fn,  .state = &st };

	call(sync, 0u, 1u, 0u);
	TEST_ASSERT_TRUE(st.active);
	call(sync, 0u, 0u, 0u);
	TEST_ASSERT_FALSE(st.active);

	call(upd, 0u, 0u, 0u);
	TEST_ASSERT_FALSE(st.updateReq);
	call(upd, 0u, 1u, 0u);
	TEST_ASSERT_TRUE(st.updateReq);
}


void test_cruise_update_request_latches_the_current_value(void)
{
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = false, .dynRampCfg = nullptr, .rampState = nullptr };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	st.active = true;
	call(p, 0u, 0u, 12233);
	st.updateReq = true;
	expect(call(p, 0u, 0u, 8233), 8233, false, 0u);   // the floor goes down to the current value
	TEST_ASSERT_FALSE(st.updateReq);
	expect(call(p, 0u, 0u, 6233), 8233, false, 0u);
}


// =============================================================================
// 9. GEAR MODULE
// =============================================================================

	/// A three-speed gearbox: shift thresholds, ramp times, ratios; two sub-gears; a 500 ms damp on upshift.
static const GearStepCfg kGears[3] = {
	{ .upShift = 1000, .downShift = 0,    .downShiftBraking = 0,    .rampTime = 100u, .gearRatio = 3000u },
	{ .upShift = 2000, .downShift = 800,  .downShiftBraking = 900,  .rampTime = 60u,  .gearRatio = 2000u },
	{ .upShift = 3000, .downShift = 1700, .downShiftBraking = 1800, .rampTime = 20u,  .gearRatio = 1000u },
};

static const SubGearStepCfg kSubGears[2] = {
	{ .rampTime = 200u, .maxSpeedPct = 30u },
	{ .rampTime = 150u, .maxSpeedPct = 60u },
};

static const GearShiftProfile kProfile = {
	.gearCount = 3u, .gear = kGears, .shiftGuardMs = 100u, .subGearCount = 2u, .subGear = kSubGears, .upshiftDampMs = 500u,
};

static const GearStepCfg kZeroRatioGears[1] = {
	{ .upShift = 1000, .downShift = 0, .downShiftBraking = 0, .rampTime = 100u, .gearRatio = 0u },
};

static const GearShiftProfile kZeroRatioProfile = {
	.gearCount = 1u, .gear = kZeroRatioGears, .shiftGuardMs = 0u, .subGearCount = 0u, .subGear = nullptr, .upshiftDampMs = 500u,
};

static const GearShiftProfile kNoSubGearProfile = {
	.gearCount = 3u, .gear = kGears, .shiftGuardMs = 100u, .subGearCount = 0u, .subGear = nullptr, .upshiftDampMs = 500u,
};

static const GearProcCfg kGearCfg       { .profile = &kProfile };
static const GearProcCfg kZeroRatioCfg  { .profile = &kZeroRatioProfile };
static const GearProcCfg kNoSubGearCfg  { .profile = &kNoSubGearProfile };

static const uint16_t kStanding = DriveStateBus::encode(DriveState::kStanding);
static const uint16_t kForward  = DriveStateBus::encode(DriveState::kDriveFwd);
static const uint16_t kReverse  = DriveStateBus::encode(DriveState::kDriveRev);


void test_gear_fsm_primitive_starts_in_gear_one_and_stays_there_at_standstill(void)
{
	GearFsmState st {};

	gear_fsm_init(&st);
	s_now = 1000u;
	TEST_ASSERT_EQUAL_INT8(1, st.gear);
	TEST_ASSERT_EQUAL_INT8(1, gear_fsm_update(&st, kProfile, 0));
	TEST_ASSERT_EQUAL_INT8(1, gear_fsm_update(&st, kProfile, -50));
}


void test_gear_fsm_primitive_upshifts_with_rising_rpm_and_respects_the_guard(void)
{
	GearFsmState st {};

	gear_fsm_init(&st);
	s_now = 1000u;
	TEST_ASSERT_EQUAL_INT8(2, gear_fsm_update(&st, kProfile, 1100));   // above 1000, rising
	s_now = 1050u;
	TEST_ASSERT_EQUAL_INT8(2, gear_fsm_update(&st, kProfile, 2100));   // above 2000 but 50 ms after a shift
	s_now = 1200u;
	TEST_ASSERT_EQUAL_INT8(3, gear_fsm_update(&st, kProfile, 2100));   // guard over
	s_now = 1400u;
	TEST_ASSERT_EQUAL_INT8(3, gear_fsm_update(&st, kProfile, 9000));   // top gear: no more
}


void test_gear_fsm_primitive_does_not_upshift_on_falling_rpm(void)
{
	GearFsmState st {};

	gear_fsm_init(&st);
	st.prevRpm = 1500;
	s_now      = 1000u;
	TEST_ASSERT_EQUAL_INT8(1, gear_fsm_update(&st, kProfile, 1100));   // above 1000 but falling
}


void test_gear_fsm_primitive_downshifts_by_the_coasting_or_the_braking_threshold(void)
{
	GearFsmState coast {};
	GearFsmState brake {};

	gear_fsm_init(&coast);
	gear_fsm_init(&brake);
	coast.gear = 3;   coast.prevRpm = 1500;   // rising slightly: coasting thresholds
	brake.gear = 3;   brake.prevRpm = 2500;   // falling: braking thresholds
	s_now = 1000u;
	TEST_ASSERT_EQUAL_INT8(2, gear_fsm_update(&coast, kProfile, 1600));   // below 1700 (gear 3 coasting)
	TEST_ASSERT_EQUAL_INT8(2, gear_fsm_update(&brake, kProfile, 1600));   // below 1800 (gear 3 braking), not 900
}


void test_gear_fsm_primitive_downshifts_several_gears_in_one_call(void)
{
	GearFsmState st {};

	gear_fsm_init(&st);
	st.gear    = 3;
	st.prevRpm = 2500;
	s_now      = 1000u;
	TEST_ASSERT_EQUAL_INT8(1, gear_fsm_update(&st, kProfile, 100));
}


void test_gear_fsm_proc_gives_neutral_at_standstill_and_the_gear_otherwise(void)
{
	GearFsmState st {};
	CbProc       p { .fn = gear_fsm_fn, .cfg = &kGearCfg, .state = &st };

	expect(call(p, 1000u, kStanding, 1500u), 0u, false, 0u);   // standing: gear 0, the FSM keeps gear 1
	TEST_ASSERT_EQUAL_INT8(1, st.gear);
	expect(call(p, 1100u, kForward, 1500u), 2u, false, 0u);    // forward, 1500 rpm: upshift
	expect(call(p, 1200u, kReverse, 5000u), 1u, false, 0u);    // reverse: rpm 0, gear 1
}


void test_gear_ratio_inv_turns_wheel_speed_into_engine_rpm(void)
{
	GearFsmState st {};
	CbProc       p { .fn = gear_ratio_inv_fn, .cfg = &kGearCfg, .state = &st };

	expect(call(p, 0u, 0u, 1000u), 1000u, false, 1000u);   // gear 0: not started, passthrough
	st.gear = 2;
	expect(call(p, 0u, 0u, 1000u), 500u, false, 500u);     // 1000 x 1000 / 2000
}


void test_gear_ratio_inv_passes_through_a_zero_ratio(void)
{
	GearFsmState st {};
	CbProc       p { .fn = gear_ratio_inv_fn, .cfg = &kZeroRatioCfg, .state = &st };

	st.gear = 1;
	expect(call(p, 0u, 0u, 1000u), 1000u, false, 1000u);
}


void test_gear_ratio_scales_by_the_ratio_of_the_gear(void)
{
	CbProc p { .fn = gear_ratio_fn, .cfg = &kGearCfg };

	expect(call(p, 0u, 0u, 1000u),  1000u,   false, 0u);   // gear 0: passthrough
	expect(call(p, 0u, 2u, 1000u),  2000u,   false, 0u);   // 1000 x 2000 / 1000
	expect(call(p, 0u, 1u, 40000u), 0xFFFFu, false, 0u);   // 120000: clamped
	expect(call(p, 0u, 9u, 1000u),  1000u,   false, 0u);   // a gear out of range: the top one
}


void test_gear_subgear_cap_limits_the_speed_of_the_active_sub_gear(void)
{
	CbProc p { .fn = gear_subgear_cap_fn, .cfg = &kGearCfg };

	expect(call(p, 0u, 0u, 2000u), 2000u, false, 0u);   // no sub-gear: passthrough
	expect(call(p, 0u, 1u, 2000u), 900u,  false, 0u);   // 3000 x 30 %
	expect(call(p, 0u, 1u, 500u),  500u,  false, 0u);
	expect(call(p, 0u, 2u, 2000u), 1800u, false, 0u);   // 3000 x 60 %
	expect(call(p, 0u, 9u, 2000u), 1800u, false, 0u);   // out of range: the last sub-gear
}


void test_gear_subgear_cap_without_sub_gears_stops_the_wheels(void)
{
	CbProc p { .fn = gear_subgear_cap_fn, .cfg = &kNoSubGearCfg };

	expect(call(p, 0u, 1u, 2000u), 0u, false, 0u);
}


void test_gear_dir_applies_the_direction_on_the_bipolar_scale(void)
{
	CbProc p { .fn = gear_dir_fn, .cfg = &kGearCfg };

	expect(call(p, 0u, kForward,  0u),    0, false, 0u);   // no speed: neutral
	expect(call(p, 0u, kForward,  1500u), 16383, false, 0u);   // half of the top rpm
	expect(call(p, 0u, kReverse,  1500u), -16383, false, 0u);
	expect(call(p, 0u, kStanding, 1500u), 0, false, 0u);
	expect(call(p, 0u, kForward,  3000u), 32767, false, 0u);   // the top rpm
}


void test_gear_dyn_ramp_gives_the_ramp_the_time_of_the_gear(void)
{
	CbRampCfg dyn = rampCfg();
	CbProc    p   { .fn = gear_dyn_ramp_fn, .cfg = &kGearCfg, .dynCfg = &dyn };

	expect(call(p, 0u, 0u, 2u), 2u, false, 0u);
	TEST_ASSERT_EQUAL_UINT16(60u, dyn.rampTimeMs);
	TEST_ASSERT_TRUE(dyn.resetRamp);

	dyn.resetRamp = false;
	expect(call(p, 0u, 0u, 2u), 2u, false, 0u);   // same gear: nothing written
	TEST_ASSERT_FALSE(dyn.resetRamp);

	expect(call(p, 0u, 0u, 0u), 0u, false, 0u);   // gear 0 takes the time of gear 1
	TEST_ASSERT_EQUAL_UINT16(100u, dyn.rampTimeMs);
}


void test_gear_dyn_ramp_without_a_linked_ramp_passes_through(void)
{
	CbProc p { .fn = gear_dyn_ramp_fn, .cfg = &kGearCfg, .dynCfg = nullptr };

	expect(call(p, 0u, 0u, 2u), 2u, false, 0u);
}


void test_gear_upshift_damp_freezes_the_acceleration_for_the_damp_time(void)
{
	CbRampCfg     ramp = rampCfg();
	GearDampState st {};
	CbProc        p { .fn = gear_upshift_damp_fn, .cfg = &kGearCfg, .dynCfg = &ramp, .state = &st };

	expect(call(p, 1000u, 0u, 1u), 1u, false, 0u);          // first gear seen: no shift
	TEST_ASSERT_EQUAL_INT16(0, ramp.extAccelSteps);
	expect(call(p, 1010u, 0u, 2u), 2u, false, 1u);          // upshift: the window opens
	TEST_ASSERT_EQUAL_INT16(INT16_MIN, ramp.extAccelSteps);
	expect(call(p, 1509u, 0u, 2u), 2u, false, 1u);          // 499 ms: still frozen
	TEST_ASSERT_EQUAL_INT16(INT16_MIN, ramp.extAccelSteps);
	expect(call(p, 1510u, 0u, 2u), 2u, false, 0u);          // 500 ms: over
	TEST_ASSERT_EQUAL_INT16(0, ramp.extAccelSteps);
}


void test_gear_upshift_damp_ignores_a_downshift(void)
{
	CbRampCfg     ramp = rampCfg();
	GearDampState st {};
	CbProc        p { .fn = gear_upshift_damp_fn, .cfg = &kGearCfg, .dynCfg = &ramp, .state = &st };

	call(p, 1000u, 0u, 3u);
	expect(call(p, 1010u, 0u, 2u), 2u, false, 0u);
	TEST_ASSERT_EQUAL_INT16(0, ramp.extAccelSteps);
}


void test_gear_upshift_damp_window_that_straddles_the_wrap_of_millis_stays_open(void)
{
	CbRampCfg     ramp = rampCfg();
	GearDampState st {};
	CbProc        p { .fn = gear_upshift_damp_fn, .cfg = &kGearCfg, .dynCfg = &ramp, .state = &st };

	call(p, 0xFFFFFE00u, 0u, 1u);
	expect(call(p, 0xFFFFFF00u, 0u, 2u), 2u, false, 1u);    // upshift 256 ms before 0
	TEST_ASSERT_EQUAL_INT16(INT16_MIN, ramp.extAccelSteps);
	expect(call(p, 200u, 0u, 2u), 2u, false, 1u);           // 456 ms later: still frozen
	TEST_ASSERT_EQUAL_INT16(INT16_MIN, ramp.extAccelSteps);
	expect(call(p, 244u, 0u, 2u), 2u, false, 0u);           // 500 ms later: over
	TEST_ASSERT_EQUAL_INT16(0, ramp.extAccelSteps);
}


void test_gear_upshift_damp_window_that_ends_exactly_on_zero_stays_open(void)
{
	CbRampCfg     ramp = rampCfg();
	GearDampState st {};
	CbProc        p { .fn = gear_upshift_damp_fn, .cfg = &kGearCfg, .dynCfg = &ramp, .state = &st };

	call(p, 0xFFFFFE00u, 0u, 1u);
	expect(call(p, 0xFFFFFE0Cu, 0u, 2u), 2u, false, 1u);    // 500 ms before 0 exactly
	TEST_ASSERT_EQUAL_INT16(INT16_MIN, ramp.extAccelSteps);
	expect(call(p, 0xFFFFFE10u, 0u, 2u), 2u, false, 1u);    // 4 ms later: still frozen
	TEST_ASSERT_EQUAL_INT16(INT16_MIN, ramp.extAccelSteps);
}


void test_gear_upshift_rpm_fade_interpolates_during_the_window(void)
{
	CbRampCfg     ramp = rampCfg();
	GearDampState st {};
	CbProc        damp { .fn = gear_upshift_damp_fn,     .cfg = &kGearCfg, .dynCfg = &ramp, .state = &st };
	CbProc        fade { .fn = gear_upshift_rpm_fade_fn, .cfg = &kGearCfg, .state = &st };

	call(damp, 1000u, 0u, 1u);
	call(fade, 1000u, 0u, 777u);                            // the natural rpm just before the shift
	call(damp, 1010u, 0u, 2u);                              // upshift: the window opens, rpmAtShift = 777

	expect(call(fade, 1260u, 0u, 1277u), 1277u, false, 1027u);   // 250 / 500: 777 + 500 x 250 / 500
	TEST_ASSERT_EQUAL_UINT16(1277u, st.lastRpm);
	expect(call(fade, 1510u, 0u, 1277u), 1277u, false, 1277u);   // elapsed 500: the natural rpm
}


void test_gear_upshift_rpm_fade_outside_a_window_gives_the_natural_rpm(void)
{
	GearDampState st {};
	CbProc        fade { .fn = gear_upshift_rpm_fade_fn, .cfg = &kGearCfg, .state = &st };

	expect(call(fade, 1000u, 0u, 1500u), 1500u, false, 1500u);
}


void test_gear_upshift_rpm_fade_across_the_wrap_of_millis(void)
{
	CbRampCfg     ramp = rampCfg();
	GearDampState st {};
	CbProc        damp { .fn = gear_upshift_damp_fn,     .cfg = &kGearCfg, .dynCfg = &ramp, .state = &st };
	CbProc        fade { .fn = gear_upshift_rpm_fade_fn, .cfg = &kGearCfg, .state = &st };

	call(damp, 0xFFFFFE00u, 0u, 1u);
	call(fade, 0xFFFFFE00u, 0u, 777u);
	call(damp, 0xFFFFFF00u, 0u, 2u);                        // upshift 256 ms before 0

	expect(call(fade, 100u, 0u, 1277u), 1277u, false, 1133u);   // 356 / 500: 777 + 500 x 356 / 500
}


// =============================================================================
// 10. SIGNED VALUES
// =============================================================================

void test_bypass_crosses_between_a_centred_and_an_uncentred_channel(void)
{
	CbBypassCfg toRaw     { .forceValue = std::nullopt, .offsetOnClaim = 32767 };
	CbBypassCfg toCentred { .forceValue = std::nullopt, .offsetOnClaim = -32767 };
	CbProc      a { .fn = cb_bypass_fn, .cfg = &toRaw };
	CbProc      b { .fn = cb_bypass_fn, .cfg = &toCentred };

	expect(call(a, 0u, 1, -32767), 0,     true,  0);
	expect(call(a, 0u, 1, 32768),  65535, true,  0);
	expect(call(b, 0u, 1, 0),      -32767, true, 0);
	expect(call(a, 0u, 0, -5),     -5,    false, 0);   // not claimed: nothing is added
}


void test_the_magnitude_processors_take_a_negative_value_as_zero(void)
{
	CbRampState  rampSt {};
	CbRampCfg    ramp = rampCfg();
	CbProc       uni  { .fn = cb_uni_ramp_fn, .cfg = &ramp, .state = &rampSt };
	CbProc       ratio { .fn = gear_ratio_fn, .cfg = &kGearCfg };
	GearFsmState fsm {};
	CbProc       inv  { .fn = gear_ratio_inv_fn, .cfg = &kGearCfg, .state = &fsm };
	CbBrakeState brake {};
	CbProc       pedal { .fn = cb_brake_fn, .state = &brake };

	call(uni, 1000u, 0, -500);
	expect(call(uni, 1020u, 0, -500), 0, false, 0);
	expect(call(ratio, 0u, 2, -500),  0, false, 0);
	fsm.gear = 2;
	expect(call(inv, 0u, 0, -500),    0, false, 0);
	call(pedal, 0u, -500, 0);
	TEST_ASSERT_EQUAL_UINT16(0u, brake.brakeVal);
}


void test_sign_gives_the_direction_on_its_side_output(void)
{
	CbProc p { .fn = cb_sign_fn };

	expect(call(p, 0u, 0, 12000),  12000,  false, 1);    // the value passes through
	expect(call(p, 0u, 0, 0),      0,      false, 0);
	expect(call(p, 0u, 0, -32767), -32767, false, -1);
}


void test_max_of_two_gives_the_greater_of_the_two(void)
{
	CbProc p { .fn = cb_max_of_two_fn };

	expect(call(p, 0u, 300, 200), 300, false, 0);        // the input is greater
	expect(call(p, 0u, 200, 500), 500, false, 0);        // the value is greater
	expect(call(p, 0u, 400, 400), 400, false, 0);
	expect(call(p, 0u, -5, -9),   -5,  false, 0);        // signed
}


// =============================================================================
// 10 bis. CB_REV_STICK_BRAKE  (a block)
// =============================================================================

static const CbRevStickBrakeCfg kRevBrake    {};                         // the default: emergency from 90 % of the stick
static const CbRevStickBrakeCfg kRevBrakeNoHybrid { .hybrid = false };               // the neutral in every gear
static const CbRevStickBrakeCfg kRevBrakeLow { .emergencyAt = 10000u };  // a stick that is harder at the end of its travel

static constexpr int32_t kStickFwd  =  20000;
static constexpr int32_t kStickBack = -20000;


/**
 * @brief One call of the block, as the runner does it.
 *
 * @return The brake bus it sets.
 */

static int32_t revBrakeWith(const CbRevStickBrakeCfg& cfg, CbRevStickBrakeState& st, int32_t stick, int32_t direction, int32_t pedal, int32_t gear = 2)
{
	CbRevStickBrakeIo io { .stick = stick, .direction = direction, .pedal = pedal, .gear = gear, .brake = 0 };

	cb_rev_stick_brake_update(cfg, st, io);

	return io.brake;
}


static int32_t revBrake(CbRevStickBrakeState& st, int32_t stick, int32_t direction, int32_t pedal)
{
	return revBrakeWith(kRevBrake, st, stick, direction, pedal);
}


	/// The same, in the first gear: the manoeuvres.
static int32_t revBrakeFree(CbRevStickBrakeState& st, int32_t stick, int32_t direction, int32_t pedal)
{
	return revBrakeWith(kRevBrake, st, stick, direction, pedal, 1);
}


/** The size of a stick, over the range of the brake bus. */

static int32_t busOf(int32_t stick)
{
	return static_cast<int32_t>(static_cast<int64_t>(stick < 0 ? -stick : stick) * CbusMaxVal / CbusSide);
}


void test_rev_stick_brake_leaves_the_pedal_alone_when_nothing_goes_against_the_machine(void)
{
	CbRevStickBrakeState st {};

	TEST_ASSERT_EQUAL_INT32(0,    revBrake(st, kStickFwd, 0, 0));        // standing, a stick asks: no brake
	TEST_ASSERT_EQUAL_INT32(0,    revBrake(st, kStickFwd, 1, 0));        // going the way of the stick
	TEST_ASSERT_EQUAL_INT32(5000, revBrake(st, kStickFwd, 1, 5000));     // the pedal alone
	TEST_ASSERT_EQUAL_INT32(0,    revBrake(st, 0, 1, 0));                // stick released
}


void test_rev_stick_brake_brakes_as_much_as_the_stick_against_a_moving_machine(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);                                       // the machine goes forward
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrake(st, kStickBack, 1, 0));
	TEST_ASSERT_EQUAL_INT32(busOf(-25000),     revBrake(st, -25000, 1, 0));    // it follows the stick
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrake(st, -32768, 1, 0));           // never beyond the bus
}


void test_rev_stick_brake_and_the_pedal_never_add_up(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);
	TEST_ASSERT_EQUAL_INT32(60000, revBrake(st, kStickBack, 1, 60000));        // the pedal is greater
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrake(st, kStickBack, 1, 100));   // the reversal is greater
}


void test_rev_stick_brake_holds_everything_once_stopped_as_long_as_the_stick_is_not_at_neutral(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);
	revBrake(st, kStickBack, 1, 0);                                            // pulled back: braking
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrake(st, kStickBack, 0, 0));       // stopped: everything is held
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrake(st, kStickBack, 0, 0));       // no timer lets it go
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrake(st, -3000, 0, 0));            // eased off, not at neutral: held
}


void test_rev_stick_brake_lets_go_at_neutral_and_the_other_way_is_free(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);
	revBrake(st, kStickBack, 1, 0);
	revBrake(st, kStickBack, 0, 0);                                            // stopped, held
	TEST_ASSERT_EQUAL_INT32(0, revBrake(st, 0, 0, 0));                         // neutral: released
	TEST_ASSERT_EQUAL_INT32(0, revBrake(st, kStickBack, 0, 0));                // the other way at once
	TEST_ASSERT_EQUAL_INT32(0, revBrake(st, kStickBack, -1, 0));               // going back: nothing against it
	TEST_ASSERT_EQUAL_INT32(busOf(kStickFwd), revBrake(st, kStickFwd, -1, 0)); // and forward again: brakes
}


void test_rev_stick_brake_does_not_hold_a_machine_that_was_at_rest_when_the_stick_asks(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);
	revBrake(st, 0, 0, 0);                                                     // released, stopped
	TEST_ASSERT_EQUAL_INT32(0, revBrake(st, kStickBack, 0, 0));                // the other way at once
}


void test_rev_stick_brake_neutral_before_the_stop_frees_the_wheels_and_a_new_pull_brakes_again(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrake(st, kStickBack, 1, 0));
	TEST_ASSERT_EQUAL_INT32(0, revBrake(st, 0, 1, 0));                         // neutral while rolling: free wheel
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrake(st, kStickBack, 1, 0));   // pulled again: brakes again
}


void test_rev_stick_brake_a_machine_that_rolls_again_while_held_is_braked_by_the_stick(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);
	revBrake(st, kStickBack, 1, 0);
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrake(st, kStickBack, 0, 0));       // stopped: held in full
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrake(st, kStickBack, 1, 0));   // it rolled: the size of the stick again
}


void test_rev_stick_brake_reads_the_sign_of_the_direction_not_its_value(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 3, 0);                                             // a value beyond 1: still forward
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrake(st, kStickBack, 3, 0));
}


void test_rev_stick_brake_an_extreme_pull_is_a_full_emergency_brake(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrake(st, kStickBack, 1, 0));   // a normal pull: its size
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrake(st, -30000, 1, 0));              // beyond 90 %: everything
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrake(st, kStickBack, 1, 0));          // eased off: still everything
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrake(st, kStickBack, 0, 0));          // stopped: held
	TEST_ASSERT_EQUAL_INT32(0, revBrake(st, 0, 0, 0));                            // neutral: released
}


void test_rev_stick_brake_the_default_emergency_starts_at_90_percent_of_the_stick(void)
{
	CbRevStickBrakeState below {};
	CbRevStickBrakeState at    {};

	revBrake(below, kStickFwd, 1, 0);
	revBrake(at,    kStickFwd, 1, 0);

	TEST_ASSERT_EQUAL_INT32(busOf(-29490), revBrake(below, -29490, 1, 0));     // just below: the size of the stick
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal,    revBrake(at,    -29491, 1, 0));     // 90 %: the emergency
}


void test_rev_stick_brake_the_emergency_threshold_can_be_configured(void)
{
	CbRevStickBrakeState st {};

	revBrakeWith(kRevBrakeLow, st, kStickFwd, 1, 0);
	TEST_ASSERT_EQUAL_INT32(busOf(-9000),      revBrakeWith(kRevBrakeLow, st, -9000, 1, 0));
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal,        revBrakeWith(kRevBrakeLow, st, -15000, 1, 0));   // beyond the configured 10000
}


void test_rev_stick_brake_in_the_first_gear_a_normal_pull_brakes_then_goes_the_other_way_at_once(void)
{
	CbRevStickBrakeState st {};

	revBrakeFree(st, kStickFwd, 1, 0);
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrakeFree(st, kStickBack, 1, 0));   // it brakes while it rolls
	TEST_ASSERT_EQUAL_INT32(0, revBrakeFree(st, kStickBack, 0, 0));                   // stopped: the stick goes the other way
	TEST_ASSERT_EQUAL_INT32(0, revBrakeFree(st, kStickBack, -1, 0));                  // and it goes
}


void test_rev_stick_brake_without_the_hybrid_rule_the_first_gear_needs_the_neutral_too(void)
{
	CbRevStickBrakeState st {};

	revBrakeWith(kRevBrakeNoHybrid, st, kStickFwd, 1, 0, 1);
	revBrakeWith(kRevBrakeNoHybrid, st, kStickBack, 1, 0, 1);
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrakeWith(kRevBrakeNoHybrid, st, kStickBack, 0, 0, 1));   // stopped, first gear: held
	TEST_ASSERT_EQUAL_INT32(0, revBrakeWith(kRevBrakeNoHybrid, st, 0, 0, 0, 1));                      // neutral: released
}


void test_rev_stick_brake_the_gear_that_counts_is_the_one_the_pull_started_in(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);                                                    // on the road: high
	revBrake(st, kStickBack, 1, 0);                                                   // pulled in high: held
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrakeWith(kRevBrake, st, kStickBack, 0, 0, 1));   // the gear fell to the first while braking: still held
	TEST_ASSERT_EQUAL_INT32(0, revBrakeWith(kRevBrake, st, 0, 0, 0, 1));
}


void test_rev_stick_brake_in_the_first_gear_the_emergency_brakes_hard_but_never_asks_for_the_neutral(void)
{
	CbRevStickBrakeState st {};

	revBrakeFree(st, kStickFwd, 1, 0);
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrakeFree(st, -32000, 1, 0));              // extreme: the whole brake while it rolls
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrakeFree(st, kStickBack, 1, 0));   // eased off, still rolling: the size of the stick
	TEST_ASSERT_EQUAL_INT32(0, revBrakeFree(st, -32000, 0, 0));                       // stopped: nothing held, the other way at once
	TEST_ASSERT_EQUAL_INT32(0, revBrakeFree(st, -32000, -1, 0));                      // and it goes
}


void test_rev_stick_brake_the_mode_switched_on_while_held_changes_nothing_until_neutral(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);
	revBrake(st, kStickBack, 1, 0);                                                   // held with the neutral needed
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrakeFree(st, kStickBack, 0, 0));          // the first gear comes: still held
	TEST_ASSERT_EQUAL_INT32(0, revBrakeFree(st, 0, 0, 0));
}


void test_rev_stick_brake_an_emergency_needs_a_moving_machine_against_the_stick(void)
{
	CbRevStickBrakeState st {};

	TEST_ASSERT_EQUAL_INT32(0, revBrake(st, -32000, 0, 0));                    // standing, extreme stick: just goes
	revBrake(st, kStickFwd, 1, 0);
	TEST_ASSERT_EQUAL_INT32(0, revBrake(st, 32000, 1, 0));                     // extreme, but the same way
}


// =============================================================================
// 10 ter. CB_TWO_SPEED
// =============================================================================

static const CbTwoSpeedCfg kTwoSpeed {};     // the defaults: low up to 20 %, a hysteresis of 2 %


/** One call of the block: the wheels at `speed`. */

static int32_t twoSpeed(CbTwoSpeedState& st, int32_t speed, const CbTwoSpeedCfg& cfg = kTwoSpeed)
{
	CbTwoSpeedIo io { .speed = speed, .gear = 0 };

	cb_two_speed_update(cfg, st, io);

	return io.gear;
}


void test_two_speed_starts_in_low_at_rest(void)
{
	CbTwoSpeedState st {};

	TEST_ASSERT_EQUAL_INT32(1, twoSpeed(st, 0));
}


void test_two_speed_goes_high_above_20_percent_and_back_below_the_hysteresis(void)
{
	CbTwoSpeedState st {};

	twoSpeed(st, 0);
	TEST_ASSERT_EQUAL_INT32(1, twoSpeed(st, 6500));         // 198 per thousand: below 200
	TEST_ASSERT_EQUAL_INT32(2, twoSpeed(st, 6700));         // 204: above, high
	TEST_ASSERT_EQUAL_INT32(2, twoSpeed(st, 6500));         // back under 200 but within the hysteresis: stays
	TEST_ASSERT_EQUAL_INT32(2, twoSpeed(st, 5900));         // 180, the edge of the hysteresis
	TEST_ASSERT_EQUAL_INT32(1, twoSpeed(st, 5800));         // 177: under 200 - 20, low
}


void test_two_speed_reads_the_size_of_the_speed_not_its_sign(void)
{
	CbTwoSpeedState st {};

	twoSpeed(st, 0);
	TEST_ASSERT_EQUAL_INT32(2, twoSpeed(st, -20000));       // backwards at 61 %: high
}


void test_two_speed_starts_in_high_when_the_wheels_already_go_fast(void)
{
	CbTwoSpeedState st {};

	TEST_ASSERT_EQUAL_INT32(2, twoSpeed(st, 30000));
}


void test_two_speed_the_limit_comes_from_the_configuration(void)
{
	CbTwoSpeedState     st {};
	const CbTwoSpeedCfg cfg { .lowUpTo = 500u, .hysteresis = 0u };

	twoSpeed(st, 0, cfg);
	TEST_ASSERT_EQUAL_INT32(1, twoSpeed(st, 16000, cfg));   // 488 per thousand
	TEST_ASSERT_EQUAL_INT32(2, twoSpeed(st, 17000, cfg));   // 519
	TEST_ASSERT_EQUAL_INT32(1, twoSpeed(st, 16000, cfg));   // no hysteresis: back at once
}


// =============================================================================
// 11. RUNNER
// =============================================================================

void setup()
{
	delay(2000u);
	UNITY_BEGIN();

	RUN_TEST(test_btn_push_fires_once_per_press);
	RUN_TEST(test_btn_push_with_a_hold_fires_when_the_hold_is_reached);
	RUN_TEST(test_btn_push_hold_across_the_wrap_of_millis);
	RUN_TEST(test_btn_release_fires_on_the_falling_edge);
	RUN_TEST(test_btn_release_with_a_hold_needs_a_long_press);
	RUN_TEST(test_btn_inc_stops_at_its_bound);
	RUN_TEST(test_btn_dec_stops_at_its_bound);
	RUN_TEST(test_btn_toggle_flips_between_zero_and_its_bound);

	RUN_TEST(test_delay_holds_the_chain_until_the_input_has_been_true_long_enough);
	RUN_TEST(test_delay_starts_again_after_a_bounce);
	RUN_TEST(test_delay_while_zero_only_never_holds_a_release);
	RUN_TEST(test_delay_across_the_wrap_of_millis);

	RUN_TEST(test_or_latches_a_fault_and_rearms_its_side_output);
	RUN_TEST(test_abs_gives_the_magnitude_and_the_sign);
	RUN_TEST(test_center_subtracts_its_neutral);
	RUN_TEST(test_scale_maps_the_input_range_on_the_output_range);
	RUN_TEST(test_scale_with_an_output_floor);
	RUN_TEST(test_dir_encodes_the_direction_of_travel);

	RUN_TEST(test_bypass_claims_while_its_condition_holds);
	RUN_TEST(test_bypass_forces_its_value_on_the_claim);
	RUN_TEST(test_reset_gives_zero);
	RUN_TEST(test_in_takes_the_secondary_input_and_out_gives_the_value);
	RUN_TEST(test_the_pipeline_carries_32_bits);
	RUN_TEST(test_runlevel_continuous_pins_the_level_while_the_lever_holds);
	RUN_TEST(test_runlevel_bound_to_a_level_acts_only_there);
	RUN_TEST(test_runlevel_once_acts_on_a_change_of_the_lever_only);
	RUN_TEST(test_runlevel_hold_claims_on_the_held_level);

	RUN_TEST(test_ramp_sym_climbs_by_its_acceleration_step_and_comes_back_by_its_brake_step);
	RUN_TEST(test_ramp_sym_stops_on_its_target);
	RUN_TEST(test_ramp_sym_neutral_band_snaps_the_target_to_neutral);
	RUN_TEST(test_ramp_sym_negative_direction_uses_the_down_step_when_there_is_one);
	RUN_TEST(test_ramp_sym_live_modifiers_change_the_steps_and_never_below_one);
	RUN_TEST(test_ramp_sym_dyncfg_takes_the_place_of_cfg);
	RUN_TEST(test_ramp_sym_reset_request_restarts_the_timer_and_clears_itself);
	RUN_TEST(test_ramp_sym_across_the_wrap_of_millis);
	RUN_TEST(test_ramp_sym_a_tick_on_zero_keeps_the_position);
	RUN_TEST(test_ramp_uni_starts_at_zero_and_snaps_to_zero_in_its_band);

	RUN_TEST(test_brake_input_follows_a_square_curve);
	RUN_TEST(test_brake_reverse_brake_follows_the_opposite_stick);
	RUN_TEST(test_brake_is_capped_at_its_maximum_and_scaled);
	RUN_TEST(test_brake_input_merges_by_the_greater);
	RUN_TEST(test_brake_without_a_linked_ramp_still_gives_its_output);
	RUN_TEST(test_brake_holds_after_a_reverse_brake_for_its_hold_time);
	RUN_TEST(test_brake_hold_that_straddles_the_wrap_of_millis_still_holds);
	RUN_TEST(test_brake_a_finished_hold_never_comes_back_after_the_wrap_of_millis);

	RUN_TEST(test_cruise_normal_holds_a_floor_and_follows_a_higher_speed);
	RUN_TEST(test_cruise_normal_in_reverse_a_higher_speed_is_a_lower_value);
	RUN_TEST(test_cruise_normal_deactivates_on_braking_and_syncs_the_ramp);
	RUN_TEST(test_cruise_hold_speed_follows_down_when_braking_and_holds_the_floor_otherwise);
	RUN_TEST(test_cruise_hold_speed_syncs_the_ramp_when_its_input_falls);
	RUN_TEST(test_cruise_helpers_copy_the_channels_into_the_state);
	RUN_TEST(test_cruise_update_request_latches_the_current_value);

	RUN_TEST(test_gear_fsm_primitive_starts_in_gear_one_and_stays_there_at_standstill);
	RUN_TEST(test_gear_fsm_primitive_upshifts_with_rising_rpm_and_respects_the_guard);
	RUN_TEST(test_gear_fsm_primitive_does_not_upshift_on_falling_rpm);
	RUN_TEST(test_gear_fsm_primitive_downshifts_by_the_coasting_or_the_braking_threshold);
	RUN_TEST(test_gear_fsm_primitive_downshifts_several_gears_in_one_call);
	RUN_TEST(test_gear_fsm_proc_gives_neutral_at_standstill_and_the_gear_otherwise);
	RUN_TEST(test_gear_ratio_inv_turns_wheel_speed_into_engine_rpm);
	RUN_TEST(test_gear_ratio_inv_passes_through_a_zero_ratio);
	RUN_TEST(test_gear_ratio_scales_by_the_ratio_of_the_gear);
	RUN_TEST(test_gear_subgear_cap_limits_the_speed_of_the_active_sub_gear);
	RUN_TEST(test_gear_subgear_cap_without_sub_gears_stops_the_wheels);
	RUN_TEST(test_gear_dir_applies_the_direction_on_the_bipolar_scale);
	RUN_TEST(test_gear_dyn_ramp_gives_the_ramp_the_time_of_the_gear);
	RUN_TEST(test_gear_dyn_ramp_without_a_linked_ramp_passes_through);
	RUN_TEST(test_gear_upshift_damp_freezes_the_acceleration_for_the_damp_time);
	RUN_TEST(test_gear_upshift_damp_ignores_a_downshift);
	RUN_TEST(test_gear_upshift_damp_window_that_straddles_the_wrap_of_millis_stays_open);
	RUN_TEST(test_gear_upshift_damp_window_that_ends_exactly_on_zero_stays_open);
	RUN_TEST(test_gear_upshift_rpm_fade_interpolates_during_the_window);
	RUN_TEST(test_gear_upshift_rpm_fade_outside_a_window_gives_the_natural_rpm);
	RUN_TEST(test_gear_upshift_rpm_fade_across_the_wrap_of_millis);

	RUN_TEST(test_bypass_crosses_between_a_centred_and_an_uncentred_channel);
	RUN_TEST(test_the_magnitude_processors_take_a_negative_value_as_zero);
	RUN_TEST(test_sign_gives_the_direction_on_its_side_output);
	RUN_TEST(test_max_of_two_gives_the_greater_of_the_two);
	RUN_TEST(test_rev_stick_brake_leaves_the_pedal_alone_when_nothing_goes_against_the_machine);
	RUN_TEST(test_rev_stick_brake_brakes_as_much_as_the_stick_against_a_moving_machine);
	RUN_TEST(test_rev_stick_brake_and_the_pedal_never_add_up);
	RUN_TEST(test_rev_stick_brake_holds_everything_once_stopped_as_long_as_the_stick_is_not_at_neutral);
	RUN_TEST(test_rev_stick_brake_lets_go_at_neutral_and_the_other_way_is_free);
	RUN_TEST(test_rev_stick_brake_does_not_hold_a_machine_that_was_at_rest_when_the_stick_asks);
	RUN_TEST(test_rev_stick_brake_neutral_before_the_stop_frees_the_wheels_and_a_new_pull_brakes_again);
	RUN_TEST(test_rev_stick_brake_a_machine_that_rolls_again_while_held_is_braked_by_the_stick);
	RUN_TEST(test_rev_stick_brake_reads_the_sign_of_the_direction_not_its_value);
	RUN_TEST(test_rev_stick_brake_an_extreme_pull_is_a_full_emergency_brake);
	RUN_TEST(test_rev_stick_brake_the_default_emergency_starts_at_90_percent_of_the_stick);
	RUN_TEST(test_rev_stick_brake_the_emergency_threshold_can_be_configured);
	RUN_TEST(test_rev_stick_brake_in_the_first_gear_a_normal_pull_brakes_then_goes_the_other_way_at_once);
	RUN_TEST(test_rev_stick_brake_without_the_hybrid_rule_the_first_gear_needs_the_neutral_too);
	RUN_TEST(test_rev_stick_brake_the_gear_that_counts_is_the_one_the_pull_started_in);
	RUN_TEST(test_rev_stick_brake_in_the_first_gear_the_emergency_brakes_hard_but_never_asks_for_the_neutral);
	RUN_TEST(test_rev_stick_brake_the_mode_switched_on_while_held_changes_nothing_until_neutral);
	RUN_TEST(test_rev_stick_brake_an_emergency_needs_a_moving_machine_against_the_stick);
	RUN_TEST(test_two_speed_starts_in_low_at_rest);
	RUN_TEST(test_two_speed_goes_high_above_20_percent_and_back_below_the_hysteresis);
	RUN_TEST(test_two_speed_reads_the_size_of_the_speed_not_its_sign);
	RUN_TEST(test_two_speed_starts_in_high_when_the_wheels_already_go_fast);
	RUN_TEST(test_two_speed_the_limit_comes_from_the_configuration);

	UNITY_END();
}


void loop() {}

// EOF test_processors.cpp
