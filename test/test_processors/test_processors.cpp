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
#include <core/system/combus/processors/base/cb_timeout.h>
#include <core/system/combus/processors/input/cb_btn.h>
#include <core/system/combus/processors/logic/cb_delay.h>
#include <core/system/combus/processors/logic/cb_or.h>
#include <core/system/combus/processors/math/cb_abs.h>
#include <core/system/combus/processors/math/cb_scale.h>
#include <core/system/combus/processors/math/cb_expo.h>
#include <core/system/combus/processors/math/cb_max_of_two.h>
#include <core/system/combus/processors/math/cb_sign.h>
#include <core/system/combus/processors/blocks/cb_rev_stick_brake.h>
#include <core/system/combus/processors/motion/cb_ramp.h>
#include <core/system/combus/combus_res.h>   // CbusNeutral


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


void test_scale_keeps_the_sign_of_a_signed_value(void)
{
	CbScaleCfg cfg { .inMax = 32767u, .outMax = 1000u, .outMin = 0u };
	CbProc     p   { .fn = cb_scale_fn, .cfg = &cfg };

	expect(call(p, 0u, 0, -16384), -500,  false, 0);   // a stick pulled back: a signed output
	expect(call(p, 0u, 0, -32767), -1000, false, 0);
}


void test_scale_never_overflows_on_the_full_ranges(void)
{
	CbScaleCfg cfg { .inMax = 65535u, .outMax = 65535u, .outMin = 0u };
	CbProc     p   { .fn = cb_scale_fn, .cfg = &cfg };

	expect(call(p, 0u, 0, 65535), 65535, false, 0);    // 65535 x 65535 does not fit 32 bits: computed on 64
}


void test_expo_at_zero_is_linear(void)
{
	CbExpoCfg cfg { .expoPermil = 0u };
	CbProc    p   { .fn = cb_expo_fn, .cfg = &cfg };

	expect(call(p, 0u, 0, 12345),  12345,  false, 0);
	expect(call(p, 0u, 0, -12345), -12345, false, 0);
}


void test_expo_in_full_is_quadratic_and_keeps_the_ends(void)
{
	CbExpoCfg cfg { .expoPermil = 1000u };
	CbProc    p   { .fn = cb_expo_fn, .cfg = &cfg };

	expect(call(p, 0u, 0, 0),     0,     false, 0);
	expect(call(p, 0u, 0, 16384),    8192,     false, 0);    // half the travel: a quarter
	expect(call(p, 0u, 0, CbusSide), CbusSide, false, 0);    // the end stays in place
}


void test_expo_softens_the_start_and_keeps_the_end(void)
{
	CbExpoCfg cfg { .expoPermil = 700u };
	CbProc    p   { .fn = cb_expo_fn, .cfg = &cfg };

	expect(call(p, 0u, 0, 3277),     1212,     false, 0);    // 10 % of the travel: under 4 %
	expect(call(p, 0u, 0, CbusSide), CbusSide, false, 0);
}


void test_expo_is_the_same_on_both_sides(void)
{
	CbExpoCfg cfg { .expoPermil = 1000u };
	CbProc    p   { .fn = cb_expo_fn, .cfg = &cfg };

	const int32_t side = static_cast<int32_t>(CbusSide);

	expect(call(p, 0u, 0, -16384), -8192, false, 0);   // a stick pulled back: the same curve, signed
	expect(call(p, 0u, 0, -side),  -side, false, 0);
}


void test_expo_bounds_its_share_and_follows_its_range(void)
{
	CbExpoCfg over  { .expoPermil = 2000u };
	CbProc    p     { .fn = cb_expo_fn, .cfg = &over };

	expect(call(p, 0u, 0, 16384), 8192, false, 0);     // above 1000 ‰: taken as 1000

	CbExpoCfg small { .expoPermil = 1000u, .range = 1000u };
	CbProc    q     { .fn = cb_expo_fn, .cfg = &small };

	expect(call(q, 0u, 0, 500),  250,  false, 0);      // its own range: half of it gives a quarter
	expect(call(q, 0u, 0, 1000), 1000, false, 0);
}


void test_expo_never_overflows_on_the_full_range(void)
{
	CbExpoCfg cfg { .expoPermil = 500u, .range = 65535u };
	CbProc    p   { .fn = cb_expo_fn, .cfg = &cfg };

	expect(call(p, 0u, 0, 65535), 65535, false, 0);    // 65535 x 65535 does not fit 32 bits: computed on 64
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


void test_bypass_forces_a_negative_logical_value(void)
{
	CbBypassCfg cfg { .forceValue = -1000, .offsetOnClaim = 0 };
	CbProc      p   { .fn = cb_bypass_fn, .cfg = &cfg };

	expect(call(p, 0u, 1, 9), -1000, true, 0);         // a centred channel held below its neutral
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


void test_runlevel_flag_is_raised_only_in_its_run_level(void)
{
	CbRunlevelFlagCfg cfg { .level = RunLevel::SHUTDOWN };
	CbProc            p   { .fn = cb_runlevel_flag_fn, .cfg = &cfg };
	const int32_t shutdown = static_cast<int32_t>(RunLevel::SHUTDOWN);
	const int32_t running  = static_cast<int32_t>(RunLevel::RUNNING);
	const int32_t idle     = static_cast<int32_t>(RunLevel::IDLE);

	expect(call(p, 0u, 0, running),  running,  false, 0);
	expect(call(p, 0u, 0, shutdown), shutdown, false, 1);         // the flag, the value untouched
	expect(call(p, 0u, 0, idle),     idle,     false, 0);         // and down again
}


void test_runlevel_hold_claims_on_the_held_level(void)
{
	CbRunlevelHoldCfg cfg { .hold = RunLevel::SHUTDOWN };
	CbProc            p   { .fn = cb_runlevel_hold_fn, .cfg = &cfg };
	const uint16_t halt    = static_cast<uint16_t>(RunLevel::SHUTDOWN);
	const uint16_t running = static_cast<uint16_t>(RunLevel::RUNNING);

	expect(call(p, 0u, 0u, running), running, false, 0u);
	expect(call(p, 0u, 0u, halt),    halt,    true,  0u);
}


// =============================================================================
// 5 bis. CB_TIMEOUT
// =============================================================================

static const CbTimeoutCfg kIdleCfg { .timeoutMs = 1000u, .to = static_cast<int32_t>(RunLevel::IDLE), .from = static_cast<int32_t>(RunLevel::RUNNING) };

static constexpr int32_t kRlRunning  = static_cast<int32_t>(RunLevel::RUNNING);
static constexpr int32_t kRlIdle     = static_cast<int32_t>(RunLevel::IDLE);
static constexpr int32_t kRlStarting = static_cast<int32_t>(RunLevel::STARTING);


void test_timeout_writes_the_target_when_the_time_is_over(void)
{
	CbTimeoutState st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &kIdleCfg, .state = &st };

	expect(call(p, 0u,    1, kRlRunning), kRlRunning, false, 0);        // the window opens
	expect(call(p, 999u,  1, kRlRunning), kRlRunning, false, 0);        // 999 ms: not yet
	expect(call(p, 1000u, 1, kRlRunning), kRlIdle,    false, 0);        // 1000 ms: over, and the chain is not claimed
}


void test_timeout_restarts_when_the_lever_falls(void)
{
	CbTimeoutState st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &kIdleCfg, .state = &st };

	call(p, 0u, 1, kRlRunning);
	call(p, 900u, 0, kRlRunning);                                        // an input moved
	call(p, 1000u, 1, kRlRunning);                                       // at rest again: a full time from here
	expect(call(p, 1999u, 1, kRlRunning), kRlRunning, false, 0);
	expect(call(p, 2000u, 1, kRlRunning), kRlIdle,    false, 0);
}


void test_timeout_never_counts_in_another_run_level(void)
{
	CbTimeoutState st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &kIdleCfg, .state = &st };

	call(p, 0u, 1, kRlIdle);
	expect(call(p, 5000u, 1, kRlIdle), kRlIdle, false, 0);               // long at rest in IDLE: nothing
	call(p, 5001u, 1, kRlRunning);                                       // it reaches RUNNING: the time starts here
	expect(call(p, 6000u, 1, kRlRunning), kRlRunning, false, 0);         // a start does not fall back at once
	expect(call(p, 6001u, 1, kRlRunning), kRlIdle,    false, 0);
}


void test_timeout_restarts_when_the_run_level_changes(void)
{
	CbTimeoutState st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &kIdleCfg, .state = &st };

	call(p, 0u, 1, kRlRunning);
	call(p, 500u, 1, kRlStarting);                                       // another level in between
	call(p, 600u, 1, kRlRunning);
	expect(call(p, 1599u, 1, kRlRunning), kRlRunning, false, 0);
	expect(call(p, 1600u, 1, kRlRunning), kRlIdle,    false, 0);
}


void test_timeout_leaves_a_value_that_is_not_its_level_alone(void)
{
	CbTimeoutState st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &kIdleCfg, .state = &st };

	expect(call(p, 0u,     1, kRlStarting), kRlStarting, false, 0);
	expect(call(p, 99999u, 1, kRlStarting), kRlStarting, false, 0);
}


void test_timeout_without_a_lever_channel_counts_as_always_true(void)
{
	CbTimeoutState st {};
	CbProc p { .fn = cb_timeout_fn, .cfg = &kIdleCfg, .state = &st };           // no inCh: no lever to read

	call(p, 0u, 0, kRlRunning);                                                         // whatever the secondary value is
	expect(call(p, 999u,  0, kRlRunning), kRlRunning, false, 0);
	expect(call(p, 1000u, 0, kRlRunning), kRlIdle,    false, 0);
}


void test_timeout_without_a_from_counts_in_any_run_level(void)
{
	const CbTimeoutCfg cfg { .timeoutMs = 1000u, .to = static_cast<int32_t>(RunLevel::IDLE) };      // no `from`: any level
	CbTimeoutState     st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &cfg, .state = &st };

	call(p, 0u, 1, kRlStarting);
	expect(call(p, 999u,  1, kRlStarting), kRlStarting, false, 0);
	expect(call(p, 1000u, 1, kRlStarting), kRlIdle,     false, 0);                   // counted in STARTING

	call(p, 2000u, 1, kRlRunning);
	expect(call(p, 3000u, 1, kRlRunning), kRlIdle, false, 0);                        // and in RUNNING
}


void test_timeout_does_not_count_when_the_value_is_already_the_target(void)
{
	const CbTimeoutCfg cfg { .timeoutMs = 1000u, .to = static_cast<int32_t>(RunLevel::IDLE) };
	CbTimeoutState     st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &cfg, .state = &st };

	call(p, 0u, 1, kRlIdle);
	TEST_ASSERT_FALSE(st.counting);                                                  // already there: no window opens
	expect(call(p, 5000u, 1, kRlIdle), kRlIdle, false, 0);
	TEST_ASSERT_FALSE(st.counting);
}


void test_timeout_across_the_wrap_of_millis(void)
{
	CbTimeoutState st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &kIdleCfg, .state = &st };
	const uint32_t t0 = 0xFFFFFF00u;

	call(p, t0, 1, kRlRunning);
	expect(call(p, static_cast<uint32_t>(t0 + 999u),  1, kRlRunning), kRlRunning, false, 0);   // the clock has wrapped
	expect(call(p, static_cast<uint32_t>(t0 + 1000u), 1, kRlRunning), kRlIdle,    false, 0);
}


void test_timeout_lowers_a_lever_that_is_not_a_run_level(void)
{
	const CbTimeoutCfg cfg { .timeoutMs = 1000u, .to = 0 };           // a lever (the key): 1 → 0, no `from`
	CbTimeoutState     st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u,    1, 1), 1, false, 0);                        // the window opens
	expect(call(p, 999u,  1, 1), 1, false, 0);
	expect(call(p, 1000u, 1, 1), 0, false, 0);                        // the time is over: the lever falls
	expect(call(p, 2000u, 1, 0), 0, false, 0);                        // already 0: nothing counts
}


void test_timeout_takes_its_time_and_its_target_from_the_config(void)
{
	const CbTimeoutCfg cfg { .timeoutMs = 50u, .to = static_cast<int32_t>(RunLevel::SLEEPING), .from = static_cast<int32_t>(RunLevel::IDLE) };
	CbTimeoutState     st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &cfg, .state = &st };

	call(p, 0u, 1, kRlIdle);
	expect(call(p, 49u, 1, kRlIdle), kRlIdle, false, 0);
	expect(call(p, 50u, 1, kRlIdle), static_cast<int32_t>(RunLevel::SLEEPING), false, 0);
}


void test_timeout_at_zero_never_fires(void)
{
	const CbTimeoutCfg cfg { .timeoutMs = 0u, .to = static_cast<int32_t>(RunLevel::SLEEPING), .from = static_cast<int32_t>(RunLevel::IDLE) };
	CbTimeoutState     st {};
	CbProc p { .inCh = DigitalComBusID{}, .fn = cb_timeout_fn, .cfg = &cfg, .state = &st };

	expect(call(p, 0u,          1, kRlIdle), kRlIdle, false, 0);        // 0 is off, not "at once"
	expect(call(p, 3600000u,    1, kRlIdle), kRlIdle, false, 0);        // an hour later: still nothing
	expect(call(p, 4000000000u, 1, kRlIdle), kRlIdle, false, 0);
}


// =============================================================================
// 5 ter. CB_RUNLEVEL_RELEASE
// =============================================================================

static constexpr uint16_t levelBit(RunLevel rl) { return static_cast<uint16_t>(1u << static_cast<uint8_t>(rl)); }

static const CbRunlevelReleaseCfg kReleaseCfg { .levels = static_cast<uint16_t>(levelBit(RunLevel::IDLE) | levelBit(RunLevel::SLEEPING) | levelBit(RunLevel::SHUTDOWN)) };


void test_runlevel_release_puts_the_lever_back_to_zero_in_the_levels_of_the_set(void)
{
	CbProc p { .inCh = AnalogComBusID{}, .fn = cb_runlevel_release_fn, .cfg = &kReleaseCfg };

	expect(call(p, 0u, static_cast<int32_t>(RunLevel::IDLE),     1), 0, false, 0);
	expect(call(p, 0u, static_cast<int32_t>(RunLevel::SLEEPING), 1), 0, false, 0);
	expect(call(p, 0u, static_cast<int32_t>(RunLevel::SHUTDOWN),     1), 0, false, 0);        // and it never claims the chain
}


void test_runlevel_release_leaves_the_lever_alone_in_the_other_levels(void)
{
	CbProc p { .inCh = AnalogComBusID{}, .fn = cb_runlevel_release_fn, .cfg = &kReleaseCfg };

	expect(call(p, 0u, static_cast<int32_t>(RunLevel::STARTING),    1), 1, false, 0);
	expect(call(p, 0u, static_cast<int32_t>(RunLevel::RUNNING),     1), 1, false, 0);
	expect(call(p, 0u, static_cast<int32_t>(RunLevel::TURNING_OFF), 1), 1, false, 0);
	expect(call(p, 0u, static_cast<int32_t>(RunLevel::IDLE),        0), 0, false, 0);    // a lever already at 0 stays there
}


void test_runlevel_release_ignores_a_value_that_is_not_a_run_level(void)
{
	CbProc p { .inCh = AnalogComBusID{}, .fn = cb_runlevel_release_fn, .cfg = &kReleaseCfg };

	expect(call(p, 0u, 16,    1), 1, false, 0);
	expect(call(p, 0u, 32767, 1), 1, false, 0);
	expect(call(p, 0u, -1,    1), 1, false, 0);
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

	call(uni, 1000u, 0, -500);
	expect(call(uni, 1020u, 0, -500), 0, false, 0);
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
static const CbRevStickBrakeCfg kRevBrakeNoHybrid { .hybrid = false };               // the neutral at every speed
static const CbRevStickBrakeCfg kRevBrakeLow { .emergencyAt = 10000u };  // a stick that is harder at the end of its travel

static constexpr int32_t kStickFwd  =  20000;
static constexpr int32_t kStickBack = -20000;
static constexpr int32_t kRoad      = CbusSide * 3 / 4;   // above the speed of the manoeuvres
static constexpr int32_t kManoeuvre = CbusSide / 4;       // within it


/**
 * @brief One call of the block, as the runner does it.
 *
 * @return The brake bus it sets.
 */

static int32_t revBrakeWith(const CbRevStickBrakeCfg& cfg, CbRevStickBrakeState& st, int32_t stick, int32_t direction, int32_t pedal, int32_t speed = kRoad)
{
	CbRevStickBrakeIo io { .stick = stick, .direction = direction, .pedal = pedal, .speed = speed, .brake = 0 };

	cb_rev_stick_brake_update(cfg, st, io);

	return io.brake;
}


static int32_t revBrake(CbRevStickBrakeState& st, int32_t stick, int32_t direction, int32_t pedal)
{
	return revBrakeWith(kRevBrake, st, stick, direction, pedal);
}


	/// The same, at the speed of the manoeuvres.
static int32_t revBrakeFree(CbRevStickBrakeState& st, int32_t stick, int32_t direction, int32_t pedal)
{
	return revBrakeWith(kRevBrake, st, stick, direction, pedal, kManoeuvre);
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


void test_rev_stick_brake_at_the_speed_of_the_manoeuvres_a_normal_pull_brakes_then_goes_the_other_way_at_once(void)
{
	CbRevStickBrakeState st {};

	revBrakeFree(st, kStickFwd, 1, 0);
	TEST_ASSERT_EQUAL_INT32(busOf(kStickBack), revBrakeFree(st, kStickBack, 1, 0));   // it brakes while it rolls
	TEST_ASSERT_EQUAL_INT32(0, revBrakeFree(st, kStickBack, 0, 0));                   // stopped: the stick goes the other way
	TEST_ASSERT_EQUAL_INT32(0, revBrakeFree(st, kStickBack, -1, 0));                  // and it goes
}


void test_rev_stick_brake_without_the_hybrid_rule_the_manoeuvres_need_the_neutral_too(void)
{
	CbRevStickBrakeState st {};

	revBrakeWith(kRevBrakeNoHybrid, st, kStickFwd, 1, 0, kManoeuvre);
	revBrakeWith(kRevBrakeNoHybrid, st, kStickBack, 1, 0, kManoeuvre);
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrakeWith(kRevBrakeNoHybrid, st, kStickBack, 0, 0, 0));   // stopped, the manoeuvres: held
	TEST_ASSERT_EQUAL_INT32(0, revBrakeWith(kRevBrakeNoHybrid, st, 0, 0, 0, 0));                      // neutral: released
}


void test_rev_stick_brake_the_speed_that_counts_is_the_one_the_pull_started_at(void)
{
	CbRevStickBrakeState st {};

	revBrake(st, kStickFwd, 1, 0);                                                    // on the road
	revBrake(st, kStickBack, 1, 0);                                                   // pulled on the road: held
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrakeWith(kRevBrake, st, kStickBack, 0, 0, 0));   // the speed fell to a stop while braking: still held
	TEST_ASSERT_EQUAL_INT32(0, revBrakeWith(kRevBrake, st, 0, 0, 0, 0));
}


void test_rev_stick_brake_at_the_speed_of_the_manoeuvres_the_emergency_brakes_hard_but_never_asks_for_the_neutral(void)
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
	TEST_ASSERT_EQUAL_INT32(CbusMaxVal, revBrakeFree(st, kStickBack, 0, 0));          // the speed of the manoeuvres comes: still held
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
	RUN_TEST(test_scale_maps_the_input_range_on_the_output_range);
	RUN_TEST(test_scale_with_an_output_floor);
	RUN_TEST(test_scale_keeps_the_sign_of_a_signed_value);
	RUN_TEST(test_scale_never_overflows_on_the_full_ranges);
	RUN_TEST(test_expo_at_zero_is_linear);
	RUN_TEST(test_expo_in_full_is_quadratic_and_keeps_the_ends);
	RUN_TEST(test_expo_softens_the_start_and_keeps_the_end);
	RUN_TEST(test_expo_is_the_same_on_both_sides);
	RUN_TEST(test_expo_bounds_its_share_and_follows_its_range);
	RUN_TEST(test_expo_never_overflows_on_the_full_range);

	RUN_TEST(test_bypass_claims_while_its_condition_holds);
	RUN_TEST(test_bypass_forces_its_value_on_the_claim);
	RUN_TEST(test_bypass_forces_a_negative_logical_value);
	RUN_TEST(test_reset_gives_zero);
	RUN_TEST(test_in_takes_the_secondary_input_and_out_gives_the_value);
	RUN_TEST(test_the_pipeline_carries_32_bits);
	RUN_TEST(test_runlevel_continuous_pins_the_level_while_the_lever_holds);
	RUN_TEST(test_runlevel_bound_to_a_level_acts_only_there);
	RUN_TEST(test_runlevel_once_acts_on_a_change_of_the_lever_only);
	RUN_TEST(test_runlevel_hold_claims_on_the_held_level);
	RUN_TEST(test_runlevel_flag_is_raised_only_in_its_run_level);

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
	RUN_TEST(test_rev_stick_brake_at_the_speed_of_the_manoeuvres_a_normal_pull_brakes_then_goes_the_other_way_at_once);
	RUN_TEST(test_rev_stick_brake_without_the_hybrid_rule_the_manoeuvres_need_the_neutral_too);
	RUN_TEST(test_rev_stick_brake_the_speed_that_counts_is_the_one_the_pull_started_at);
	RUN_TEST(test_rev_stick_brake_at_the_speed_of_the_manoeuvres_the_emergency_brakes_hard_but_never_asks_for_the_neutral);
	RUN_TEST(test_rev_stick_brake_the_mode_switched_on_while_held_changes_nothing_until_neutral);
	RUN_TEST(test_rev_stick_brake_an_emergency_needs_a_moving_machine_against_the_stick);
	RUN_TEST(test_timeout_writes_the_target_when_the_time_is_over);
	RUN_TEST(test_timeout_restarts_when_the_lever_falls);
	RUN_TEST(test_timeout_never_counts_in_another_run_level);
	RUN_TEST(test_timeout_restarts_when_the_run_level_changes);
	RUN_TEST(test_timeout_leaves_a_value_that_is_not_its_level_alone);
	RUN_TEST(test_timeout_without_a_lever_channel_counts_as_always_true);
	RUN_TEST(test_timeout_without_a_from_counts_in_any_run_level);
	RUN_TEST(test_runlevel_release_puts_the_lever_back_to_zero_in_the_levels_of_the_set);
	RUN_TEST(test_runlevel_release_leaves_the_lever_alone_in_the_other_levels);
	RUN_TEST(test_runlevel_release_ignores_a_value_that_is_not_a_run_level);
	RUN_TEST(test_timeout_does_not_count_when_the_value_is_already_the_target);
	RUN_TEST(test_timeout_across_the_wrap_of_millis);
	RUN_TEST(test_timeout_lowers_a_lever_that_is_not_a_run_level);
	RUN_TEST(test_timeout_takes_its_time_and_its_target_from_the_config);
	RUN_TEST(test_timeout_at_zero_never_fires);

	UNITY_END();
}


void loop() {}

// EOF test_processors.cpp
