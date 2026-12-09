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
 *   of the traction (ramp, brake, cruise), which write in each other's configuration.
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
#include <core/system/combus/processors/motion/cb_brake.h>
#include <core/system/combus/processors/motion/cb_cruise.h>
#include <core/system/combus/processors/motion/cb_dir.h>
#include <core/system/combus/processors/motion/cb_ramp.h>
#include <core/system/combus/combus_res.h>   // CbusNeutral


// =============================================================================
// 1. FIXTURE
// =============================================================================

/** @brief What a call of a processor leaves behind. */

struct Out {
	uint16_t value;      ///< Pipeline value after the call.
	bool     claimed;    ///< True when the processor claimed the chain.
	uint16_t outValue;   ///< Side output (`CbProc::outValue`), as the runner would commit it.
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

static Out call(CbProc& p, uint32_t nowMs, uint16_t inValue, uint16_t value)
{
	bool claimed = false;

		// Set the hour and the secondary input, then call
	s_now      = nowMs;
	p.inValue  = inValue;
	p.fn(&p, value, claimed);

	return { value, claimed, p.outValue };
}


/** @brief Check one call against what is pinned. */

static void expect(const Out& got, uint16_t value, bool claimed, uint16_t outValue)
{
	TEST_ASSERT_EQUAL_UINT16(value, got.value);
	TEST_ASSERT_EQUAL(claimed, got.claimed);
	TEST_ASSERT_EQUAL_UINT16(outValue, got.outValue);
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

	expect(call(p, 0u, 0u, 100u),    100u,   false, 1u);
	expect(call(p, 0u, 0u, 0u),      0u,     false, 1u);
	expect(call(p, 0u, 0u, 0xFFFFu), 1u,     false, 0u);   // -1
	expect(call(p, 0u, 0u, 0x8000u), 0x8000u, false, 0u);  // -32768 stays as it is
}


void test_center_subtracts_the_neutral_in_16_bits_signed(void)
{
	CbCenterCfg cfg { .neutral = 32767u };
	CbProc      p   { .fn = cb_center_fn, .cfg = &cfg };

	expect(call(p, 0u, 0u, 32767u), 0u,      false, 0u);
	expect(call(p, 0u, 0u, 0u),     32769u,  false, 0u);   // -32767
	expect(call(p, 0u, 0u, 32768u), 1u,      false, 0u);   // wraps through the signed range
	expect(call(p, 0u, 0u, 0xFFFFu), 32768u, false, 0u);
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
	CbBypassCfg cfg { .forceValue = 500u };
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

	expect(call(p, 1000u, 0u, 40000u), 32767u, false, 0u);   // first call: starts at neutral, no tick yet
	expect(call(p, 1019u, 0u, 40000u), 32767u, false, 0u);   // 19 ms: no tick
	expect(call(p, 1020u, 0u, 40000u), 32867u, false, 0u);   // tick: +100
	expect(call(p, 1040u, 0u, 40000u), 32967u, false, 0u);
	expect(call(p, 1060u, 0u, 32767u), 32917u, false, 0u);   // toward neutral: -50
	expect(call(p, 1080u, 0u, 32767u), 32867u, false, 0u);
}


void test_ramp_sym_stops_on_its_target(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 1000u, 0u, 32800u), 32767u, false, 0u);
	expect(call(p, 1020u, 0u, 32800u), 32800u, false, 0u);   // 33 units left, less than a step
	expect(call(p, 1040u, 0u, 32800u), 32800u, false, 0u);
}


void test_ramp_sym_neutral_band_snaps_the_target_to_neutral(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

	cfg.neutralBand = 1000u;
	expect(call(p, 1000u, 0u, 33000u), 32767u, false, 0u);
	expect(call(p, 1020u, 0u, 33000u), 32767u, false, 0u);   // 233 above neutral: inside the band
	expect(call(p, 1040u, 0u, 34000u), 32867u, false, 0u);   // 1233 above: outside, it climbs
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
	call(pA, 1000u, 0u, 25000u);
	call(pB, 1000u, 0u, 25000u);
	expect(call(pA, 1020u, 0u, 25000u), 32667u, false, 0u);   // no down step: the acceleration step, 100
	expect(call(pB, 1020u, 0u, 25000u), 32467u, false, 0u);   // down step: 300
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
	call(pA, 1000u, 0u, 40000u);
	call(pA, 1020u, 0u, 40000u);
	call(pA, 1040u, 0u, 40000u);
	cfgA.extBrakeSteps = 60;
	expect(call(pA, 1060u, 0u, 32767u), 32857u, false, 0u);

		// B: an acceleration modifier of -1000 gives a negative step: floored to 1
	cfgB.extAccelSteps = -1000;
	call(pB, 1000u, 0u, 40000u);
	expect(call(pB, 1020u, 0u, 40000u), 32768u, false, 0u);
}


void test_ramp_sym_dyncfg_takes_the_place_of_cfg(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbRampCfg   dyn = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .dynCfg = &dyn, .state = &st };

	dyn.accelSteps = 500u;
	call(p, 1000u, 0u, 40000u);
	expect(call(p, 1020u, 0u, 40000u), 33267u, false, 0u);   // the step of dyn, 500
}


void test_ramp_sym_reset_request_restarts_the_timer_and_clears_itself(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbRampCfg   dyn = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .dynCfg = &dyn, .state = &st };

	call(p, 1000u, 0u, 40000u);
	dyn.resetRamp = true;
	expect(call(p, 1020u, 0u, 40000u), 32767u, false, 0u);   // the tick of 1020 is postponed
	TEST_ASSERT_FALSE(dyn.resetRamp);
	expect(call(p, 1040u, 0u, 40000u), 32867u, false, 0u);
}


void test_ramp_sym_across_the_wrap_of_millis(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

	call(p, 0xFFFFFFF0u, 0u, 40000u);
	expect(call(p, 3u, 0u, 40000u), 32767u, false, 0u);   // 19 ms later
	expect(call(p, 4u, 0u, 40000u), 32867u, false, 0u);   // 20 ms later: the tick
}


void test_ramp_sym_a_tick_on_zero_keeps_the_position(void)
{
	CbRampState st {};
	CbRampCfg   cfg = rampCfg();
	CbProc      p   { .fn = cb_sym_ramp_fn, .cfg = &cfg, .state = &st };

		// A 16 ms ramp: the tick falls exactly when millis() is 0
	cfg.rampTimeMs = 16u;
	call(p, 0xFFFFFFF0u, 0u, 40000u);
	expect(call(p, 0u,  0u, 40000u), 32867u, false, 0u);   // tick on zero
	expect(call(p, 16u, 0u, 40000u), 32967u, false, 0u);   // the position goes on, it is not reset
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
	expect(call(p, 1000u, 20000u, 40000u), 40000u, false, 12767u);
	TEST_ASSERT_EQUAL_INT16(77, ramp.extBrakeSteps);

		// Going in reverse, the stick pushed to 45000
	expect(call(p, 1010u, 45000u, 20000u), 20000u, false, 12233u);
}


void test_brake_is_capped_at_its_maximum_and_scaled(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 1000u, 0u, 40000u), 40000u, false, 20000u);   // full stick: capped
	TEST_ASSERT_EQUAL_INT16(122, ramp.extBrakeSteps);

	cfg.revBrakeScalePct = 150u;
	expect(call(p, 1010u, 20000u, 40000u), 40000u, false, 19150u);   // 12767 x 1.5
}


void test_brake_input_merges_by_the_greater(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	cfg.brakeScalePct = 50u;
	st.brakeVal       = 10000u;
	expect(call(p, 1000u, 32767u, 32767u), 32767u, false, 5000u);   // the pedal alone, half: 5000
	TEST_ASSERT_EQUAL_INT16(30, ramp.extBrakeSteps);
}


void test_brake_without_a_linked_ramp_still_gives_its_output(void)
{
	CbBrakeCfg   cfg = brakeCfg(nullptr);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 1000u, 20000u, 40000u), 40000u, false, 12767u);
}


void test_brake_holds_after_a_reverse_brake_for_its_hold_time(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	call(p, 1000u, 20000u, 40000u);                                  // reverse brake engaged
	expect(call(p, 1100u, 32767u, 40000u), 40000u, false, 20000u);   // released: the hold starts
	expect(call(p, 1499u, 32767u, 40000u), 40000u, false, 20000u);   // 399 ms: still held
	expect(call(p, 1500u, 32767u, 40000u), 40000u, false, 0u);       // 400 ms: over
	TEST_ASSERT_EQUAL_INT16(0, ramp.extBrakeSteps);
}


void test_brake_hold_that_straddles_the_wrap_of_millis_still_holds(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

	call(p, 0xFFFFFE00u, 20000u, 40000u);                                  // reverse brake engaged
	expect(call(p, 0xFFFFFF00u, 32767u, 40000u), 40000u, false, 20000u);   // released: the hold starts
	expect(call(p, 100u,        32767u, 40000u), 40000u, false, 20000u);   // 356 ms later: still held
	expect(call(p, 144u,        32767u, 40000u), 40000u, false, 0u);       // 400 ms later: over
}


void test_brake_a_finished_hold_never_comes_back_after_the_wrap_of_millis(void)
{
	CbRampCfg    ramp = rampCfg();
	CbBrakeCfg   cfg  = brakeCfg(&ramp);
	CbBrakeState st {};
	CbProc       p { .fn = cb_rev_brake_fn, .cfg = &cfg, .state = &st };

		// A hold near the end of the counter, finished long before the wrap
	call(p, 4000000000u, 20000u, 40000u);
	call(p, 4000000100u, 32767u, 40000u);
	expect(call(p, 4000000600u, 32767u, 40000u), 40000u, false, 0u);

		// The counter went round: nobody asks for a brake
	expect(call(p, 1000u, 32767u, 40000u), 40000u, false, 0u);
}


// =============================================================================
// 8. CB_CRUISE
// =============================================================================

void test_cruise_normal_holds_a_floor_and_follows_a_higher_speed(void)
{
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = false, .dynRampCfg = nullptr, .rampState = nullptr };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u, 0u, 40000u), 40000u, false, 0u);   // not active: passes
	st.active = true;
	expect(call(p, 0u, 0u, 40000u), 40000u, false, 0u);   // rising edge: latches 40000
	expect(call(p, 0u, 0u, 45000u), 45000u, false, 0u);   // faster: the floor follows
	expect(call(p, 0u, 0u, 41000u), 45000u, false, 0u);   // slower: held at the floor
}


void test_cruise_normal_in_reverse_a_higher_speed_is_a_lower_value(void)
{
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = false, .dynRampCfg = nullptr, .rampState = nullptr };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	st.active = true;
	expect(call(p, 0u, 0u, 25000u), 25000u, false, 0u);
	expect(call(p, 0u, 0u, 20000u), 20000u, false, 0u);   // faster in reverse
	expect(call(p, 0u, 0u, 28000u), 20000u, false, 0u);   // slower: held
	expect(call(p, 0u, 0u, 40000u), 20000u, false, 0u);   // the other direction: held too
}


void test_cruise_normal_deactivates_on_braking_and_syncs_the_ramp(void)
{
	CbRampCfg     ramp = rampCfg();
	CbRampState   rs {};
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = false, .dynRampCfg = &ramp, .rampState = &rs };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	st.active = true;
	call(p, 0u, 0u, 45000u);
	ramp.extBrakeSteps = 10;                                // the brake processor is acting
	expect(call(p, 0u, 0u, 41000u), 41000u, false, 0u);     // passes through this cycle
	TEST_ASSERT_FALSE(st.active);
	TEST_ASSERT_EQUAL_UINT16(45000u, rs.currentPos);        // the ramp resumes from the held value
}


void test_cruise_hold_speed_follows_down_when_braking_and_holds_the_floor_otherwise(void)
{
	CbRampCfg     ramp = rampCfg();
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = true, .dynRampCfg = &ramp, .rampState = nullptr };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u, 1u, 40000u), 40000u, false, 0u);   // activated by its input: latches 40000
	expect(call(p, 0u, 1u, 35000u), 40000u, false, 0u);   // slower: floor
	ramp.extBrakeSteps = 10;
	expect(call(p, 0u, 1u, 35000u), 35000u, false, 0u);   // braking: follows down
	ramp.extBrakeSteps = 0;
	expect(call(p, 0u, 1u, 30000u), 35000u, false, 0u);   // the new floor
}


void test_cruise_hold_speed_syncs_the_ramp_when_its_input_falls(void)
{
	CbRampState   rs {};
	CbCruiseState st {};
	CbCruiseCfg   cfg { .holdSpeed = true, .dynRampCfg = nullptr, .rampState = &rs };
	CbProc        p   { .fn = cb_cruise_fn, .cfg = &cfg, .state = &st };

	call(p, 0u, 1u, 40000u);
	expect(call(p, 0u, 0u, 38000u), 38000u, false, 0u);   // input off: passes
	TEST_ASSERT_EQUAL_UINT16(40000u, rs.currentPos);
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
	call(p, 0u, 0u, 45000u);
	st.updateReq = true;
	expect(call(p, 0u, 0u, 41000u), 41000u, false, 0u);   // the floor goes down to the current value
	TEST_ASSERT_FALSE(st.updateReq);
	expect(call(p, 0u, 0u, 39000u), 41000u, false, 0u);
}


// =============================================================================
// 9. RUNNER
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
	RUN_TEST(test_center_subtracts_the_neutral_in_16_bits_signed);
	RUN_TEST(test_scale_maps_the_input_range_on_the_output_range);
	RUN_TEST(test_scale_with_an_output_floor);
	RUN_TEST(test_dir_encodes_the_direction_of_travel);

	RUN_TEST(test_bypass_claims_while_its_condition_holds);
	RUN_TEST(test_bypass_forces_its_value_on_the_claim);
	RUN_TEST(test_reset_gives_zero);
	RUN_TEST(test_in_takes_the_secondary_input_and_out_gives_the_value);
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

	UNITY_END();
}


void loop() {}

// EOF test_processors.cpp
