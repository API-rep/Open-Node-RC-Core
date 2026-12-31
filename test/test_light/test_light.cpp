/******************************************************************************
 * @file test_light.cpp
 * @brief The render of the lights (light_render): the table of the lamps, a level per lamp.
 *
 * @details The lamps write their level on the fictitious outputs TEST_LAMP_0..3
 *   (core/system/modules/light/test_lamps.cb, only with TEST_LIGHT_LAMPS).  The hour is
 *   played by hand (cb_time_set_source).  Pinned here:
 *   - the check of the table at boot;
 *   - each role on its own channel, the strongest role, the stop threshold, the reverse;
 *   - the run level: every role in the drive, the commands only in IDLE, off elsewhere;
 *   - the effects: the fade, the xenon start, never on an indicator, across the wrap of millis();
 *   - the channels a type may lack (combus::opt): an absent one reads off, a present one its value;
 *   - the enable and the state: LIGHT_OFF turns every role off, LIGHT_FAULT follows the health;
 *   - the junction: a lamp read by its DcDevice through hw_update gives its percent.
 *
 *   No jumper needed.  Run: pio test -e test_light
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>

#include "combus.h"
#include "combus_opt.h"                                // combus::opt: the channels a type may lack
#include <core/system/combus/combus_access.h>
#include <core/system/combus/combus_res.h>           // CbusMaxVal, CbusNeutral
#include <core/system/combus/processors/cb_time.h>  // cb_time_set_source()
#include <core/system/modules/light/light_render.h>
#include <core/system/hw/hw_update.h>
#include <core/system/hw/dev/dc_backend.h>
#include <core/system/modules/light/light_flasher_links.h>
#include <core/system/combus/protocol/link/combus_peer_link_defs.h>   // ComPeerLink
#include <core/system/combus/protocol/link/combus_link_setup.h>       // combus_link_tx_period_ms()



// =============================================================================
// FIXTURE
// =============================================================================

	/// The hour of the test.
static uint32_t s_now = 0u;
static uint32_t testNow(void) { return s_now; }

	/// A percent of the full scale, as the render computes it.
static int32_t pct(uint32_t p) { return static_cast<int32_t>(static_cast<int64_t>(CbusMaxVal) * p / 100); }

static int32_t lamp(AnalogComBusID ch) { return combus_get_analog(comBus, ch); }

static void setLevel(RunLevel level) { combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, static_cast<int32_t>(level)); }

	/// One loop, `ms` after the previous one.
static void loopAfter(uint32_t ms) { s_now += ms; light_update(comBus); }

	/// The commands of the norm.
static const DigitalComBusID kCommands[] = {
	DigitalComBusID::LIGHTS_BUS,     DigitalComBusID::LOW_BEAM_BUS,       DigitalComBusID::HIGH_BEAM_BUS,
	DigitalComBusID::INDICATOR_LEFT_BUS, DigitalComBusID::INDICATOR_RIGHT_BUS, DigitalComBusID::FOG_REAR_BUS,
	DigitalComBusID::BEACON_BUS,     DigitalComBusID::WORK_LIGHTS_BUS,    DigitalComBusID::CAB_LIGHT_BUS,
};


	/// The rear left light: position 30 %, stop 100 %, left indicator 100 % (it never fades).
static const LightRoleLevel kRearLeft[] = {
	{ LightRole::POSITION, 30u }, { LightRole::STOP, 100u }, { LightRole::INDICATOR_LEFT, 100u },
};
	/// A tail light: position 30 %, stop 100 %, with no effect.
static const LightRoleLevel kTail[]     = { { LightRole::POSITION, 30u }, { LightRole::STOP, 100u } };
static const LightRoleLevel kReverse[]  = { { LightRole::REVERSE, 100u } };
static const LightRoleLevel kBeam[]     = { { LightRole::LOW_BEAM, 60u }, { LightRole::HIGH_BEAM, 100u } };

static const LightDev kLamps[] = {
	{ .infoName = "rear left", .roles = kRearLeft, .roleCount = 3u, .effect = LightEffect::FADE, .out = AnalogComBusID::TEST_LAMP_0 },
	{ .infoName = "tail",      .roles = kTail,     .roleCount = 2u, .effect = LightEffect::NONE, .out = AnalogComBusID::TEST_LAMP_1 },
	{ .infoName = "reverse",   .roles = kReverse,  .roleCount = 1u, .effect = LightEffect::NONE, .out = AnalogComBusID::TEST_LAMP_2 },
	{ .infoName = "beam",      .roles = kBeam,     .roleCount = 2u, .effect = LightEffect::FADE, .out = AnalogComBusID::TEST_LAMP_3 },
};

static const LightCfg kBoard = { .dev = kLamps, .count = 4u };


void setUp(void)
{
	cb_time_set_source(testNow);
	s_now = 1000u;

	for (DigitalComBusID ch : kCommands) { combus_set_digital(comBus, ch, false); }
	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, 0);
	combus_set_analog(comBus, AnalogComBusID::DIRECTION_BUS, 0);
	combus_set_analog(comBus, AnalogComBusID::BEACON_MODE, 0);
	combus_set_digital(comBus, DigitalComBusID::LIGHT_OFF, false);
	combus_set_analog(comBus, AnalogComBusID::TEST_LAMP_0, 0);
	combus_set_analog(comBus, AnalogComBusID::TEST_LAMP_1, 0);
	combus_set_analog(comBus, AnalogComBusID::TEST_LAMP_2, 0);
	combus_set_analog(comBus, AnalogComBusID::TEST_LAMP_3, 0);
	setLevel(RunLevel::RUNNING);

	TEST_ASSERT_NULL(light_update_init(&kBoard));
	light_update(comBus);                        // the first loop: the hour starts
}

void tearDown(void) { cb_time_set_source(nullptr); }



// =============================================================================
// THE TABLE, AT BOOT
// =============================================================================

void test_no_table_renders_nothing(void)
{
	TEST_ASSERT_NULL(light_update_init(nullptr));

	combus_set_analog(comBus, AnalogComBusID::TEST_LAMP_1, 123);
	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, true);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(123, lamp(AnalogComBusID::TEST_LAMP_1), "no table: the output is never written");
}


void test_the_check_refuses_a_wrong_table(void)
{
	static const LightRoleLevel tooHigh[] = { { LightRole::POSITION, 101u } };
	static const LightDev       high[]    = { { .infoName = "high", .roles = tooHigh, .roleCount = 1u, .out = AnalogComBusID::TEST_LAMP_0 } };
	static const LightDev       twice[]   = {
		{ .infoName = "a", .roles = kTail, .roleCount = 2u, .out = AnalogComBusID::TEST_LAMP_0 },
		{ .infoName = "b", .roles = kTail, .roleCount = 2u, .out = AnalogComBusID::TEST_LAMP_0 },
	};
	static const LightDev       noRoles[] = { { .infoName = "none", .roles = nullptr, .roleCount = 1u, .out = AnalogComBusID::TEST_LAMP_0 } };

	const LightCfg noDev   = { .dev = nullptr, .count = 1u };
	const LightCfg bHigh   = { .dev = high, .count = 1u };
	const LightCfg bTwice  = { .dev = twice, .count = 2u };
	const LightCfg bNone   = { .dev = noRoles, .count = 1u };

	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&noDev),   "no lamps");
	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&bNone),   "a lamp without its roles");
	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&bHigh),   "a level above 100 %");
	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&bTwice),  "two lamps on one output");   // last: valid roles, rendered it would light

	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, true);
	loopAfter(10u);
	loopAfter(100u);                             // the first loop after a boot starts the hour: a fade moves at the second
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_0), "a refused table is not rendered");
}



// =============================================================================
// THE ROLES
// =============================================================================

void test_each_command_lights_its_own_role(void)
{
	const struct { LightRole role; DigitalComBusID ch; } rows[] = {
		{ LightRole::POSITION,        DigitalComBusID::LIGHTS_BUS },
		{ LightRole::LOW_BEAM,        DigitalComBusID::LOW_BEAM_BUS },
		{ LightRole::HIGH_BEAM,       DigitalComBusID::HIGH_BEAM_BUS },
		{ LightRole::INDICATOR_LEFT,  DigitalComBusID::INDICATOR_LEFT_BUS },
		{ LightRole::INDICATOR_RIGHT, DigitalComBusID::INDICATOR_RIGHT_BUS },
		{ LightRole::FOG_REAR,        DigitalComBusID::FOG_REAR_BUS },
		{ LightRole::BEACON,          DigitalComBusID::BEACON_BUS },
		{ LightRole::WORK,            DigitalComBusID::WORK_LIGHTS_BUS },
		{ LightRole::CAB,             DigitalComBusID::CAB_LIGHT_BUS },
	};

	for (const auto& row : rows) {
		const LightRoleLevel one[]  = { { row.role, 100u } };
		const LightDev       dev[]  = { { .infoName = "one", .roles = one, .roleCount = 1u, .effect = LightEffect::NONE, .out = AnalogComBusID::TEST_LAMP_0 } };
		const LightCfg     board  = { .dev = dev, .count = 1u };

		TEST_ASSERT_NULL(light_update_init(&board));

			// Every other command on: the lamp stays off
		for (DigitalComBusID ch : kCommands) { combus_set_digital(comBus, ch, ch != row.ch); }
		loopAfter(10u);
		TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_0), "the other commands: off");

			// Its own command only: on
		for (DigitalComBusID ch : kCommands) { combus_set_digital(comBus, ch, ch == row.ch); }
		loopAfter(10u);
		TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_0), "its own command: on");
	}
}


void test_the_strongest_role_wins(void)
{
	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, true);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(30u), lamp(AnalogComBusID::TEST_LAMP_1), "the position: 30 %");

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, pct(50u));
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_1), "the position and the stop: 100 %");

	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, false);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_1), "the stop alone: 100 %");
}


void test_the_strongest_role_wins_wherever_it_is_in_the_line(void)
{
	static const LightRoleLevel strongFirst[] = { { LightRole::STOP, 100u }, { LightRole::POSITION, 30u } };
	static const LightDev       dev[]         = { { .infoName = "first", .roles = strongFirst, .roleCount = 2u, .effect = LightEffect::NONE, .out = AnalogComBusID::TEST_LAMP_0 } };
	const LightCfg            board         = { .dev = dev, .count = 1u };

	TEST_ASSERT_NULL(light_update_init(&board));

	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, true);
	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, pct(50u));
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_0), "the stop first in the line, the position last: 100 %");
}


void test_the_stop_lights_beyond_its_threshold(void)
{
	const int32_t threshold = static_cast<int32_t>(static_cast<int64_t>(CbusMaxVal) * 50 / 1000);

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, threshold);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_1), "at 5 %: off");

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, threshold + 1);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_1), "beyond 5 %: on");
}


void test_the_reverse_lights_on_a_negative_direction(void)
{
	combus_set_analog(comBus, AnalogComBusID::DIRECTION_BUS, 1);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_2), "forwards: off");

	combus_set_analog(comBus, AnalogComBusID::DIRECTION_BUS, 0);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_2), "standing: off");

	combus_set_analog(comBus, AnalogComBusID::DIRECTION_BUS, -1);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_2), "backwards: on");
}



// =============================================================================
// THE RUN LEVEL
// =============================================================================

void test_every_role_in_the_levels_of_the_drive(void)
{
	const RunLevel drive[] = { RunLevel::STARTING, RunLevel::RUNNING, RunLevel::TURNING_OFF };

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, pct(50u));
	combus_set_analog(comBus, AnalogComBusID::DIRECTION_BUS, -1);

	for (RunLevel level : drive) {
		setLevel(level);
		loopAfter(10u);
		TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_1), "the stop");
		TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_2), "the reverse");
	}
}


void test_idle_shows_the_commands_without_stop_nor_reverse(void)
{
	setLevel(RunLevel::IDLE);
	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, pct(50u));
	combus_set_analog(comBus, AnalogComBusID::DIRECTION_BUS, -1);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_1), "IDLE: no stop");
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_2), "IDLE: no reverse");

	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, true);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(30u), lamp(AnalogComBusID::TEST_LAMP_1), "IDLE: the position the chains kept");
}


void test_sleeping_shutdown_and_an_unknown_level_light_nothing(void)
{
	const int32_t levels[] = { static_cast<int32_t>(RunLevel::SLEEPING), static_cast<int32_t>(RunLevel::SHUTDOWN), 42 };

	for (DigitalComBusID ch : kCommands) { combus_set_digital(comBus, ch, true); }
	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, pct(50u));
	combus_set_analog(comBus, AnalogComBusID::DIRECTION_BUS, -1);

	for (int32_t level : levels) {
		combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, level);
		loopAfter(10u);
		TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_1), "off");
		TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_2), "off");
	}
}



// =============================================================================
// THE EFFECTS
// =============================================================================

void test_the_fade_ramps_on_and_off(void)
{
	combus_set_digital(comBus, DigitalComBusID::HIGH_BEAM_BUS, true);
	loopAfter(30u);
	TEST_ASSERT_INT32_WITHIN_MESSAGE(2, pct(50u), lamp(AnalogComBusID::TEST_LAMP_3), "half the fade: half the scale");

	loopAfter(20u);
	TEST_ASSERT_INT32_WITHIN_MESSAGE(2, static_cast<int32_t>(CbusMaxVal) * 50 / 60, lamp(AnalogComBusID::TEST_LAMP_3), "50 of 60 ms");

	loopAfter(20u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_3), "the end of the fade: the level");

	combus_set_digital(comBus, DigitalComBusID::HIGH_BEAM_BUS, false);
	loopAfter(30u);
	TEST_ASSERT_INT32_WITHIN_MESSAGE(2, pct(50u), lamp(AnalogComBusID::TEST_LAMP_3), "off: the same ramp");

	loopAfter(40u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_3), "off");
}


void test_the_fade_ramps_between_two_levels(void)
{
	combus_set_digital(comBus, DigitalComBusID::LOW_BEAM_BUS, true);
	loopAfter(100u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(60u), lamp(AnalogComBusID::TEST_LAMP_3), "the low beam");

	combus_set_digital(comBus, DigitalComBusID::HIGH_BEAM_BUS, true);
	loopAfter(12u);
	TEST_ASSERT_INT32_WITHIN_MESSAGE(2, pct(80u), lamp(AnalogComBusID::TEST_LAMP_3), "towards the high beam: 20 % in 12 ms");
}


void test_a_lamp_of_an_indicator_never_fades(void)
{
	combus_set_digital(comBus, DigitalComBusID::INDICATOR_LEFT_BUS, true);
	loopAfter(1u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_0), "the flash at once");

	combus_set_digital(comBus, DigitalComBusID::INDICATOR_LEFT_BUS, false);
	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, true);
	loopAfter(1u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(30u), lamp(AnalogComBusID::TEST_LAMP_0), "back to the position at once, its FADE aside");
}


void test_the_fade_crosses_the_wrap_of_millis(void)
{
	s_now = 0xFFFFFFF0u;
	light_update(comBus);

	combus_set_digital(comBus, DigitalComBusID::HIGH_BEAM_BUS, true);
	loopAfter(30u);                               // the hour passes zero
	TEST_ASSERT_INT32_WITHIN_MESSAGE(2, pct(50u), lamp(AnalogComBusID::TEST_LAMP_3), "across zero: the same ramp");
}


void test_the_xenon_flashes_then_rises_with_a_flicker(void)
{
	static const LightRoleLevel beam[] = { { LightRole::LOW_BEAM, 80u } };
	static const LightDev       dev[]  = { { .infoName = "xenon", .roles = beam, .roleCount = 1u, .effect = LightEffect::XENON, .out = AnalogComBusID::TEST_LAMP_0 } };
	const LightCfg            board  = { .dev = dev, .count = 1u };

	TEST_ASSERT_NULL(light_update_init(&board));
	light_update(comBus);

	combus_set_digital(comBus, DigitalComBusID::LOW_BEAM_BUS, true);
	loopAfter(10u);                                       // the start: elapsed 0
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(100u), lamp(AnalogComBusID::TEST_LAMP_0), "the flash");

	loopAfter(kLightXenonFlashMs + 10u);                  // rising 10 ms: the first step, a dip
	const int32_t from = pct(30u) + static_cast<int32_t>(static_cast<int64_t>(pct(80u) - pct(30u)) * 10 / kLightXenonRiseMs);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(from - pct(kLightXenonFlickPct), lamp(AnalogComBusID::TEST_LAMP_0), "the rise from 30 %, in a dip");

	loopAfter(kLightXenonFlickMs);                        // rising 60 ms: the second step, no dip
	const int32_t at60 = pct(30u) + static_cast<int32_t>(static_cast<int64_t>(pct(80u) - pct(30u)) * 60 / kLightXenonRiseMs);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(at60, lamp(AnalogComBusID::TEST_LAMP_0), "the rise, out of the dip");

	loopAfter(kLightXenonRiseMs);                         // over
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(80u), lamp(AnalogComBusID::TEST_LAMP_0), "the level, the start over");

	combus_set_digital(comBus, DigitalComBusID::LOW_BEAM_BUS, false);
	loopAfter(30u);
	TEST_ASSERT_INT32_WITHIN_MESSAGE(2, pct(30u), lamp(AnalogComBusID::TEST_LAMP_0), "off: a fade, 50 % in 30 ms");
}



// =============================================================================
// THE EXTERNAL BEACONS
// =============================================================================

	/// Two beacons that differ: 4 modes, pulses of 100 ms, 5 at boot; 2 modes, 50 ms, 3 at boot.
static const LightBeacon kBeacons[] = {
	{ .infoName = "beacon A", .modes = 4u, .pulseMs = 100u, .syncPulses = 5u, .out = AnalogComBusID::TEST_LAMP_2 },
	{ .infoName = "beacon B", .modes = 2u, .pulseMs = 50u,  .syncPulses = 3u, .out = AnalogComBusID::TEST_LAMP_3 },
};

static const LightCfg kBeaconBoard = { .dev = nullptr, .count = 0u, .beacon = kBeacons, .beaconCount = 2u };

	/// The pulses seen on both beacons, one loop every 10 ms.
struct Pulses { uint8_t a; uint8_t b; };

static Pulses pulsesDuring(uint32_t ms)
{
	Pulses  seen  = { 0u, 0u };
	bool    prevA = lamp(AnalogComBusID::TEST_LAMP_2) > 0;
	bool    prevB = lamp(AnalogComBusID::TEST_LAMP_3) > 0;

	for (uint32_t t = 0u; t < ms; t += 10u) {
		loopAfter(10u);

		const bool a = lamp(AnalogComBusID::TEST_LAMP_2) > 0;
		const bool b = lamp(AnalogComBusID::TEST_LAMP_3) > 0;

		if (a && !prevA) { ++seen.a; }
		if (b && !prevB) { ++seen.b; }
		prevA = a;
		prevB = b;
	}
	return seen;
}

	/** Boot on the two beacons, and let their pulses of the boot go. */
static void bootBeacons(void)
{
	TEST_ASSERT_NULL(light_update_init(&kBeaconBoard));
	light_update(comBus);
	pulsesDuring(2000u);
}

static void askBeacon(bool on, int32_t mode)
{
	combus_set_digital(comBus, DigitalComBusID::BEACON_BUS, on);
	combus_set_analog(comBus, AnalogComBusID::BEACON_MODE, mode);
}


void test_the_beacons_sync_at_boot(void)
{
	TEST_ASSERT_NULL(light_update_init(&kBeaconBoard));
	light_update(comBus);

	const Pulses boot = pulsesDuring(2000u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(5u, boot.a, "beacon A: its 5 pulses of the boot");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(3u, boot.b, "beacon B: its 3");

	const Pulses after = pulsesDuring(1000u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, after.a, "then nothing, off");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, after.b, "then nothing, off");
}


void test_a_beacon_goes_on_and_off_by_its_pulses(void)
{
	bootBeacons();

	askBeacon(true, 1);
	Pulses p = pulsesDuring(1500u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(1u, p.a, "on, mode 1: one pulse");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(1u, p.b, "on, mode 1: one pulse");

	askBeacon(false, 0);
	p = pulsesDuring(1500u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(4u, p.a, "off from mode 1, 4 modes: the rest of its cycle");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(2u, p.b, "off from mode 1, 2 modes: 2");
}


void test_a_beacon_takes_its_last_mode_beyond_its_modes(void)
{
	bootBeacons();

	askBeacon(true, 3);
	Pulses p = pulsesDuring(1500u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(3u, p.a, "mode 3");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(2u, p.b, "beyond its 2 modes: its last one");

	askBeacon(true, 1);
	p = pulsesDuring(1500u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(3u, p.a, "from 3 to 1, on a cycle of 5: 3 pulses");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(2u, p.b, "from 2 to 1, on a cycle of 3: 2 pulses");
}


void test_a_request_during_the_boot_waits_for_its_pulses(void)
{
	TEST_ASSERT_NULL(light_update_init(&kBeaconBoard));
	askBeacon(true, 2);
	light_update(comBus);

	const Pulses p = pulsesDuring(3000u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(7u, p.a, "the 5 of the boot, then 2 for mode 2");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(5u, p.b, "the 3 of the boot, then 2 for mode 2");
}


void test_a_pulse_is_high_for_its_length_then_low_as_long(void)
{
	bootBeacons();
	askBeacon(true, 2);

		// Its first pulse: high for 100 ms
	uint32_t high = 0u;
	while (lamp(AnalogComBusID::TEST_LAMP_2) == 0 && high < 1000u) { loopAfter(10u); high += 10u; }
	TEST_ASSERT_EQUAL_INT32_MESSAGE(static_cast<int32_t>(CbusMaxVal), lamp(AnalogComBusID::TEST_LAMP_2), "a pulse: the top of its scale");

	uint32_t len = 0u;
	while (lamp(AnalogComBusID::TEST_LAMP_2) > 0 && len < 1000u) { loopAfter(10u); len += 10u; }
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(100u, len, "high for 100 ms");

	uint32_t gap = 0u;
	while (lamp(AnalogComBusID::TEST_LAMP_2) == 0 && gap < 1000u) { loopAfter(10u); gap += 10u; }
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(100u, gap, "then low for 100 ms before the next one");
}


void test_a_beacon_is_off_out_of_the_levels_of_the_commands(void)
{
	bootBeacons();
	askBeacon(true, 1);
	pulsesDuring(1500u);

	setLevel(RunLevel::SLEEPING);
	const Pulses p = pulsesDuring(1500u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(4u, p.a, "SLEEPING: off, the rest of its cycle");

	setLevel(RunLevel::IDLE);
	const Pulses idle = pulsesDuring(1500u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(1u, idle.a, "IDLE: the command the chains kept, on again");
}


void test_a_beacon_on_without_a_mode_takes_its_first(void)
{
	bootBeacons();

	askBeacon(true, 0);
	const Pulses p = pulsesDuring(1500u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(1u, p.a, "BEACON_BUS on, BEACON_MODE 0: mode 1");
}


void test_the_check_refuses_a_wrong_beacon(void)
{
	static const LightBeacon noModes[] = { { .infoName = "x", .modes = 0u, .out = AnalogComBusID::TEST_LAMP_2 } };
	static const LightBeacon noPulse[] = { { .infoName = "x", .pulseMs = 0u, .out = AnalogComBusID::TEST_LAMP_2 } };
	static const LightBeacon onLamp[]  = { { .infoName = "x", .out = AnalogComBusID::TEST_LAMP_1 } };
	static const LightBeacon twice[]   = { { .infoName = "a", .out = AnalogComBusID::TEST_LAMP_2 },
	                                       { .infoName = "b", .out = AnalogComBusID::TEST_LAMP_2 } };

	const LightCfg bModes   = { .dev = nullptr, .count = 0u, .beacon = noModes, .beaconCount = 1u };
	const LightCfg bPulse   = { .dev = nullptr, .count = 0u, .beacon = noPulse, .beaconCount = 1u };
	const LightCfg bLamp    = { .dev = kLamps,  .count = 4u, .beacon = onLamp,  .beaconCount = 1u };
	const LightCfg bNone    = { .dev = nullptr, .count = 0u, .beacon = nullptr, .beaconCount = 1u };
	const LightCfg bTwice   = { .dev = nullptr, .count = 0u, .beacon = twice,   .beaconCount = 2u };

	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&bModes), "a beacon without modes");
	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&bPulse), "a beacon without a length of pulse");
	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&bLamp),  "a beacon on the output of a lamp");
	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&bNone),  "no beacons in the table");
	TEST_ASSERT_NOT_NULL_MESSAGE(light_update_init(&bTwice), "two beacons on one output");   // last: rendered, it would pulse

	light_update(comBus);
	const Pulses p = pulsesDuring(1000u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, p.a, "a refused table: no pulse");
}



// =============================================================================
// THE CHANNELS A TYPE MAY LACK (combus::opt, combus_opt.h)
// =============================================================================

void test_an_absent_channel_reads_off_and_a_present_one_reads_its_value(void)
{
		// Absent from the dumper truck: test models of the catalogue
	static_assert(!combus::opt::TEST_FOG.has_value(), "TEST_FOG is not a channel of the dumper truck");
	static_assert(!combus::opt::TEST_BRAKE_BUS.has_value(), "TEST_BRAKE_BUS is not a channel of the dumper truck");
	TEST_ASSERT_FALSE_MESSAGE(combus_get_digital(comBus, combus::opt::TEST_FOG), "an absent digital channel reads off");
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, combus_get_analog(comBus, combus::opt::TEST_BRAKE_BUS), "an absent analog channel reads 0");

		// Present: the value of the channel
	static_assert(combus::opt::BEACON_BUS.has_value(), "BEACON_BUS is a channel of the dumper truck");
	combus_set_digital(comBus, DigitalComBusID::BEACON_BUS, true);
	TEST_ASSERT_TRUE(combus_get_digital(comBus, combus::opt::BEACON_BUS));
	combus_set_digital(comBus, DigitalComBusID::BEACON_BUS, false);
	TEST_ASSERT_FALSE(combus_get_digital(comBus, combus::opt::BEACON_BUS));
	combus_set_analog(comBus, AnalogComBusID::BEACON_MODE, 3);
	TEST_ASSERT_EQUAL_INT32(3, combus_get_analog(comBus, combus::opt::BEACON_MODE));
}



// =============================================================================
// THE ENABLE AND THE STATE (light_state.cb)
// =============================================================================

	/** The state of the module, on the bus. */
static bool fault(void) { return comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::LIGHT_FAULT)].value; }

static void turnOff(bool off) { combus_set_digital(comBus, DigitalComBusID::LIGHT_OFF, off); }


void test_light_off_turns_every_role_off(void)
{
	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, true);
	combus_set_digital(comBus, DigitalComBusID::LOW_BEAM_BUS, true);
	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, pct(100u));
	loopAfter(10u);
	loopAfter(100u);
	TEST_ASSERT_EQUAL_INT32(pct(100u), lamp(AnalogComBusID::TEST_LAMP_1));
	TEST_ASSERT_EQUAL_INT32(pct(60u), lamp(AnalogComBusID::TEST_LAMP_3));

	turnOff(true);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_1), "off: a lamp without effect, at once");
	TEST_ASSERT_TRUE_MESSAGE(lamp(AnalogComBusID::TEST_LAMP_3) > 0 && lamp(AnalogComBusID::TEST_LAMP_3) < pct(60u),
	                         "off: a lamp with a fade goes out through it");
	loopAfter(100u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_3), "then out");

	setLevel(RunLevel::IDLE);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(0, lamp(AnalogComBusID::TEST_LAMP_1), "off in IDLE too: no command");

	turnOff(false);
	loopAfter(10u);
	TEST_ASSERT_EQUAL_INT32_MESSAGE(pct(30u), lamp(AnalogComBusID::TEST_LAMP_1), "on again: the commands of IDLE");
}


void test_light_off_brings_the_beacons_back_to_off(void)
{
	bootBeacons();
	askBeacon(true, 1);
	pulsesDuring(1500u);

	turnOff(true);
	const Pulses p = pulsesDuring(1500u);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(4u, p.a, "off: the rest of its cycle, back to off");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(2u, p.b, "off: the rest of its cycle, back to off");
}


void test_the_state_follows_the_health_of_the_module(void)
{
		// 1. A table accepted: no fault, written at every loop
	combus_set_digital(comBus, DigitalComBusID::LIGHT_FAULT, true);
	loopAfter(10u);
	TEST_ASSERT_FALSE_MESSAGE(fault(), "a table accepted: no fault");

		// 2. Turned off, or the indicators that flash: still no fault
	turnOff(true);
	loopAfter(10u);
	TEST_ASSERT_FALSE_MESSAGE(fault(), "turned off is not a fault");
	turnOff(false);
	for (uint8_t i = 0u; i < 6u; ++i) {
		combus_set_digital(comBus, DigitalComBusID::INDICATOR_LEFT_BUS, (i % 2u) == 0u);
		loopAfter(333u);
		TEST_ASSERT_FALSE_MESSAGE(fault(), "the state never follows the outputs");
	}

		// 3. A table refused: a fault, written at every loop, though nothing is rendered
	static const LightDev twice[] = {
		{ .infoName = "a", .roles = kTail, .roleCount = 2u, .out = AnalogComBusID::TEST_LAMP_0 },
		{ .infoName = "b", .roles = kTail, .roleCount = 2u, .out = AnalogComBusID::TEST_LAMP_0 },
	};
	const LightCfg bTwice = { .dev = twice, .count = 2u };

	TEST_ASSERT_NOT_NULL(light_update_init(&bTwice));
	combus_set_digital(comBus, DigitalComBusID::LIGHT_FAULT, false);
	loopAfter(10u);
	TEST_ASSERT_TRUE_MESSAGE(fault(), "a table refused: a fault");

		// 4. No table: nothing to serve, no fault
	TEST_ASSERT_NULL(light_update_init(nullptr));
	loopAfter(10u);
	TEST_ASSERT_FALSE_MESSAGE(fault(), "no table is not a fault");

		// 5. A table accepted again
	TEST_ASSERT_NOT_NULL(light_update_init(&bTwice));
	loopAfter(10u);
	TEST_ASSERT_TRUE(fault());
	TEST_ASSERT_NULL(light_update_init(&kBoard));
	loopAfter(10u);
	TEST_ASSERT_FALSE_MESSAGE(fault(), "accepted after a refused one: no fault");
}



// =============================================================================
// THE FLASHER AND THE LINKS (light_flasher_links)
// =============================================================================

	/// Two rates: a frame every 20 ms (50 Hz), every 100 ms (10 Hz).
static const ComProtocolCfg kFast = { .rate = 115200u, .txHz = 50u, .linkTimeoutMs = 500u };
static const ComProtocolCfg kSlow = { .rate = 115200u, .txHz = 10u, .linkTimeoutMs = 500u };

static const ComDev kBoardFast = { .name = "board fast", .scope = LinkScope::INTRA_NODE, .type = LinkType::UNIDIRECTIONAL,
                                   .protocol = &kFast, .activation = LinkActivation::ALWAYS, .coupling = nullptr };
static const ComDev kBoardSlow = { .name = "board slow", .scope = LinkScope::INTRA_NODE, .type = LinkType::UNIDIRECTIONAL,
                                   .protocol = &kSlow, .activation = LinkActivation::ALWAYS, .coupling = nullptr };

	/// A link between nodes with a table: the left indicator sent, the right one received, a third channel sent.
static const uint8_t kTableIds[]   = { static_cast<uint8_t>(DigitalComBusID::INDICATOR_LEFT_BUS),
                                       static_cast<uint8_t>(DigitalComBusID::INDICATOR_RIGHT_BUS),
                                       static_cast<uint8_t>(DigitalComBusID::LIGHTS_BUS) };
static const bool    kSendsLeft[]  = { false, true,  false };   // rx: the left one sent
static const bool    kSendsNone[]  = { true,  true,  false };   // rx: both indicators received, LIGHTS_BUS sent
static const ComPeerLink kPeerLeft = { .coupler = "left", .role = ComLinkRole::SOCKET, .announced = {}, .expected = {},
                                       .analog = {}, .digital = { 3u, 3u, kTableIds, kSendsLeft } };
static const ComPeerLink kPeerNone = { .coupler = "none", .role = ComLinkRole::SOCKET, .announced = {}, .expected = {},
                                       .analog = {}, .digital = { 3u, 3u, kTableIds, kSendsNone } };
static const ComDev kNodeLeft = { .name = "node left", .scope = LinkScope::INTER_NODE, .type = LinkType::BIDIRECTIONAL,
                                  .protocol = &kSlow, .activation = LinkActivation::ALWAYS, .coupling = nullptr, .peer = &kPeerLeft };
static const ComDev kNodeNone = { .name = "node none", .scope = LinkScope::INTER_NODE, .type = LinkType::BIDIRECTIONAL,
                                  .protocol = &kSlow, .activation = LinkActivation::ALWAYS, .coupling = nullptr, .peer = &kPeerNone };

static const uint8_t kIndicators[] = { static_cast<uint8_t>(DigitalComBusID::INDICATOR_LEFT_BUS),
                                       static_cast<uint8_t>(DigitalComBusID::INDICATOR_RIGHT_BUS) };

static uint8_t slowOf(const ComDevMap& map, const LightFlasherCfg& cfg = LightFlasherCfg{})
{
	return light_flasher_slow_links(cfg, &map, 1u, kIndicators, 2u);
}


void test_the_limit_of_the_links_follows_the_rhythm(void)
{
	LightFlasherCfg cfg;
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(83u, light_flasher_max_frame_ms(cfg), "1.5 Hz, half on: 25 % of 333 ms");

	cfg.onMs = 200u;
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(50u, light_flasher_max_frame_ms(cfg), "a flash of 200 ms: its 25 %");

	cfg.onMs = 500u;
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(41u, light_flasher_max_frame_ms(cfg), "a pause of 167 ms: the shortest phase");

	cfg = LightFlasherCfg{};
	cfg.linkJitterPermil = 500u;
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(166u, light_flasher_max_frame_ms(cfg), "a tolerance of 50 %");
}


void test_a_board_link_is_slow_only_when_it_sends_too_slowly(void)
{
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, slowOf({ &kBoardFast, nullptr, LinkEnd::TX }), "a frame every 20 ms: right");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(1u, slowOf({ &kBoardSlow, nullptr, LinkEnd::TX }), "every 100 ms: too slow");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, slowOf({ &kBoardSlow, nullptr, LinkEnd::RX }), "an end that only receives sends nothing");

	TEST_ASSERT_EQUAL_UINT32_MESSAGE(100u, combus_link_tx_period_ms({ &kBoardSlow, nullptr, LinkEnd::TX }),    "the period it sends at: 100 ms");
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(100u, combus_link_tx_period_ms({ &kBoardSlow, nullptr, LinkEnd::TX_RX }), "both ways: it sends too");
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(0u,   combus_link_tx_period_ms({ &kBoardSlow, nullptr, LinkEnd::RX }),    "an end that only receives: no period");

	LightFlasherCfg tolerant;
	tolerant.linkJitterPermil = 400u;                  // 133 ms
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, slowOf({ &kBoardSlow, nullptr, LinkEnd::TX }, tolerant), "a wider tolerance: right");
}


void test_a_link_with_a_table_is_slow_only_when_it_sends_an_indicator(void)
{
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(1u, slowOf({ &kNodeLeft, nullptr, LinkEnd::TX_RX }), "it sends the left indicator, too slowly");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, slowOf({ &kNodeNone, nullptr, LinkEnd::TX_RX }), "it only receives the indicators");
}


void test_the_slow_links_are_counted_and_the_first_one_named(void)
{
	const ComDevMap maps[] = {
		{ &kBoardFast, nullptr, LinkEnd::TX },
		{ &kNodeNone,  nullptr, LinkEnd::TX_RX },
		{ &kBoardSlow, nullptr, LinkEnd::TX },
		{ &kNodeLeft,  nullptr, LinkEnd::TX_RX },
	};
	uint8_t first = 0xFFu;

	TEST_ASSERT_EQUAL_UINT8(2u, light_flasher_slow_links(LightFlasherCfg{}, maps, 4u, kIndicators, 2u, &first));
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(2u, first, "the first slow one: the third link");
}



// =============================================================================
// THE JUNCTION: A LAMP READ BY ITS DCDEVICE
// =============================================================================

	/// The last speed given to a DC device.
static float s_speed = -1.0f;

static void noOp(uint8_t)                   {}
static void fakeRun(uint8_t, float speed)   { s_speed = speed; }

static const DcDrvOps kFake = { noOp, noOp, noOp, noOp, noOp, fakeRun };

	/// A LED with levels.
static const DcCfg kOneWayCfg = { .signal = DcDrvSignal::PWM_ONE_WAY };

static DcDevice s_led[] = {
	{ .ID = 0, .infoName = "tail LED", .channel = AnalogComBusID::TEST_LAMP_1, .props = { .type = DcDevType::LIGHT }, .port = nullptr, .cfg = kOneWayCfg },
};

static EnvCfg s_machine = { .infoName = "lamps", .dcDev = s_led, .dcDevCount = 1u, .srvDev = nullptr, .srvDevCount = 0u, .light = &kBoard };


void test_a_lamp_drives_its_dc_device(void)
{
	HwBackends backends;
	backends.dc = &dc_backend(s_machine, kFake);
	hw_update_init(s_machine, backends);

	combus_set_digital(comBus, DigitalComBusID::LIGHTS_BUS, true);
	s_now += 10u;
	light_update(comBus);
	hw_update(s_machine, comBus);
	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(1.0f, 30.0f, s_speed, "the position: the LED at 30 % (dc_backend keeps whole percents)");

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, pct(50u));
	s_now += 10u;
	light_update(comBus);
	hw_update(s_machine, comBus);
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(100.0f, s_speed, "the stop: the LED at 100 %");
}



void setup() {
	delay(2000u);
	UNITY_BEGIN();

	RUN_TEST(test_no_table_renders_nothing);
	RUN_TEST(test_the_check_refuses_a_wrong_table);
	RUN_TEST(test_each_command_lights_its_own_role);
	RUN_TEST(test_the_strongest_role_wins);
	RUN_TEST(test_the_strongest_role_wins_wherever_it_is_in_the_line);
	RUN_TEST(test_the_stop_lights_beyond_its_threshold);
	RUN_TEST(test_the_reverse_lights_on_a_negative_direction);
	RUN_TEST(test_every_role_in_the_levels_of_the_drive);
	RUN_TEST(test_idle_shows_the_commands_without_stop_nor_reverse);
	RUN_TEST(test_sleeping_shutdown_and_an_unknown_level_light_nothing);
	RUN_TEST(test_the_fade_ramps_on_and_off);
	RUN_TEST(test_the_fade_ramps_between_two_levels);
	RUN_TEST(test_a_lamp_of_an_indicator_never_fades);
	RUN_TEST(test_the_fade_crosses_the_wrap_of_millis);
	RUN_TEST(test_the_xenon_flashes_then_rises_with_a_flicker);
	RUN_TEST(test_the_beacons_sync_at_boot);
	RUN_TEST(test_a_beacon_goes_on_and_off_by_its_pulses);
	RUN_TEST(test_a_beacon_takes_its_last_mode_beyond_its_modes);
	RUN_TEST(test_a_request_during_the_boot_waits_for_its_pulses);
	RUN_TEST(test_a_pulse_is_high_for_its_length_then_low_as_long);
	RUN_TEST(test_a_beacon_is_off_out_of_the_levels_of_the_commands);
	RUN_TEST(test_a_beacon_on_without_a_mode_takes_its_first);
	RUN_TEST(test_the_check_refuses_a_wrong_beacon);
	RUN_TEST(test_an_absent_channel_reads_off_and_a_present_one_reads_its_value);
	RUN_TEST(test_light_off_turns_every_role_off);
	RUN_TEST(test_light_off_brings_the_beacons_back_to_off);
	RUN_TEST(test_the_state_follows_the_health_of_the_module);
	RUN_TEST(test_the_limit_of_the_links_follows_the_rhythm);
	RUN_TEST(test_a_board_link_is_slow_only_when_it_sends_too_slowly);
	RUN_TEST(test_a_link_with_a_table_is_slow_only_when_it_sends_an_indicator);
	RUN_TEST(test_the_slow_links_are_counted_and_the_first_one_named);
	RUN_TEST(test_a_lamp_drives_its_dc_device);

	UNITY_END();
}

void loop() {}

// EOF test_light.cpp
