/******************************************************************************
 * @file test_hw_update.cpp
 * @brief hw_update: the devices of the machine, each by its run-level policy.
 *
 * @details Two layers, tested apart and together:
 *   - hw_update alone, on a fake backend that records the modes and the applies: the policy of
 *     each level, the modes entered on a new level only, an unknown level, the applies in DRIVEN;
 *   - hw_update through the real DC backend (dc_backend), on fake DC verbs (DcDrvOps) that record
 *     every call.  These rows pin the behaviour main() had before hw_update, call by call, for a
 *     DC motor:
 *     boot         stop, sleep, disable
 *     IDLE         stop, wakeup, disable
 *     STARTING     stop, wakeup, enable
 *     RUNNING      stop, wakeup, enable, then the speed of its bus on every loop
 *     TURNING_OFF  stop, wakeup, disable
 *     SLEEPING     stop, sleep, disable
 *     SHUTDOWN     stop, sleep, disable
 *   The calls are made once per new run level, never again while it stays; a run level outside
 *   the enumeration changes nothing.  The speed is the raw bus mapped on −100..+100 percent,
 *   inverted by polInv.
 *   - a device on a port of an expander, through a fake port provider: the register of the
 *     providers, the check at boot, its level written on its channel, never a verb of the controller.
 *
 *   No jumper needed.  Run: pio test -e test_hw_update
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>
#include <string.h>

#include "combus.h"
#include <core/system/combus/combus_access.h>
#include <core/system/combus/combus_res.h>   // CbusNeutral
#include <core/system/hw/hw_update.h>
#include <core/system/hw/dev/dc_backend.h>
#include <core/system/hw/port_provider.h>



// =============================================================================
// FIXTURE
// =============================================================================

	/// One recorded call: its letter (s stop, S sleep, w wakeup, e enable, d disable, r run), its
	/// device, and the speed of a run.
struct Call {
	char    op;
	uint8_t idx;
	float   speed;
};

static Call    s_calls[128];
static uint8_t s_count = 0u;

static void record(char op, uint8_t idx, float speed = 0.0f)
{
	if (s_count < 128u) { s_calls[s_count++] = { op, idx, speed }; }
}

static void fakeStop(uint8_t i)             { record('s', i); }
static void fakeSleep(uint8_t i)            { record('S', i); }
static void fakeWakeup(uint8_t i)           { record('w', i); }
static void fakeEnable(uint8_t i)           { record('e', i); }
static void fakeDisable(uint8_t i)          { record('d', i); }
static void fakeRun(uint8_t i, float speed) { record('r', i, speed); }

static const DcDrvOps kFake = { fakeStop, fakeSleep, fakeWakeup, fakeEnable, fakeDisable, fakeRun };


	/// Two DC motors: the traction, and the steering inverted; a third device without a bus.
static DcDevice s_devs[] = {
	{ .ID = 0, .infoName = "traction", .drvPort = nullptr, .DevType = DcDevType::DC_MOTOR,
	  .comChannel = AnalogComBusID::TRACTION_BUS },
	{ .ID = 1, .infoName = "steering", .drvPort = nullptr, .DevType = DcDevType::DC_MOTOR,
	  .comChannel = AnalogComBusID::STEERING_BUS, .polInv = true },
	{ .ID = 2, .infoName = "no bus",   .drvPort = nullptr, .DevType = DcDevType::DC_ACTUATOR },
};

static EnvCfg s_machine = { .infoName = "test", .dcDev = s_devs, .dcDevCount = 3u, .srvDev = nullptr, .srvDevCount = 0u };


	/** The calls of one device, as letters, in order: "swd". */
static void callsOf(uint8_t idx, char* out, size_t size)
{
	size_t n = 0u;

	for (uint8_t i = 0u; i < s_count && n + 1u < size; ++i) {
		if (s_calls[i].idx == idx) { out[n++] = s_calls[i].op; }
	}
	out[n] = '\0';
}

static void expectCalls(uint8_t idx, const char* expected, const char* why)
{
	char got[64];

	callsOf(idx, got, sizeof(got));
	TEST_ASSERT_EQUAL_STRING_MESSAGE(expected, got, why);
}

static void clearCalls(void) { s_count = 0u; }

static void setLevel(RunLevel level) { combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, static_cast<int32_t>(level)); }

	/** One loop of main(): hw_update on the run level of the bus. */
static void loopAt(RunLevel level) { setLevel(level); hw_update(s_machine, comBus); }

	/** Boot on the real DC backend, on the fake verbs. */
static void bootOnDcBackend(void)
{
	HwBackends backends;
	backends.dc = &dc_backend(s_machine, kFake);
	hw_update_init(s_machine, backends);
}


void setUp(void)
{
	combus_set_raw_analog(comBus, AnalogComBusID::TRACTION_BUS, CbusNeutral);
	combus_set_raw_analog(comBus, AnalogComBusID::STEERING_BUS, CbusNeutral);
	setLevel(RunLevel::IDLE);
	bootOnDcBackend();
	clearCalls();
}

void tearDown(void) {}



// =============================================================================
// THE OLD TABLE OF MAIN(), CALL BY CALL
// =============================================================================

void test_boot_stops_sleeps_and_disables_every_device(void)
{
	clearCalls();
	bootOnDcBackend();

	for (uint8_t i = 0u; i < 3u; ++i) { expectCalls(i, "sSd", "boot: stop, sleep, disable"); }
}


void test_idle_stops_wakes_up_and_disables(void)
{
	loopAt(RunLevel::IDLE);                       // the first loop: a new run level
	expectCalls(0u, "swd", "IDLE");
	expectCalls(2u, "swd", "IDLE, a device without a bus as well");
}


void test_starting_stops_wakes_up_and_enables(void)
{
	loopAt(RunLevel::IDLE);
	clearCalls();
	loopAt(RunLevel::STARTING);
	expectCalls(0u, "swe", "STARTING");
}


void test_running_enables_then_drives_on_every_loop(void)
{
	loopAt(RunLevel::IDLE);
	clearCalls();
	loopAt(RunLevel::RUNNING);
	expectCalls(0u, "swer", "RUNNING: entered, then driven in the same loop");

	clearCalls();
	loopAt(RunLevel::RUNNING);
	loopAt(RunLevel::RUNNING);
	expectCalls(0u, "rr", "RUNNING, staying: driven on every loop, never entered again");
	expectCalls(2u, "", "a device without a bus is never driven");
}


void test_turning_off_stops_wakes_up_and_disables(void)
{
	loopAt(RunLevel::RUNNING);
	clearCalls();
	loopAt(RunLevel::TURNING_OFF);
	expectCalls(0u, "swd", "TURNING_OFF: no speed any more");
}


void test_sleeping_and_shutdown_stop_sleep_and_disable(void)
{
	loopAt(RunLevel::IDLE);
	clearCalls();
	loopAt(RunLevel::SLEEPING);
	expectCalls(0u, "sSd", "SLEEPING");

	clearCalls();
	loopAt(RunLevel::SHUTDOWN);
	expectCalls(0u, "sSd", "SHUTDOWN");

	clearCalls();
	loopAt(RunLevel::SHUTDOWN);
	expectCalls(0u, "", "SHUTDOWN, staying: nothing again");
}


void test_a_new_level_with_the_same_mode_is_entered_again(void)
{
	loopAt(RunLevel::IDLE);
	clearCalls();
	loopAt(RunLevel::TURNING_OFF);               // both STANDBY: main() entered it again
	expectCalls(0u, "swd", "TURNING_OFF after IDLE");
}


void test_a_level_outside_the_enumeration_changes_nothing(void)
{
	loopAt(RunLevel::RUNNING);
	clearCalls();
	combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, 9);
	hw_update(s_machine, comBus);
	expectCalls(0u, "", "an unknown level: nothing, main() writes SHUTDOWN");

	loopAt(RunLevel::SHUTDOWN);
	expectCalls(0u, "sSd", "then SHUTDOWN, entered on the next loop");
}



// =============================================================================
// THE SPEED
// =============================================================================

	/** The speed of the last run of a device. */
static float lastSpeed(uint8_t idx)
{
	for (int i = static_cast<int>(s_count) - 1; i >= 0; --i) {
		if (s_calls[i].idx == idx && s_calls[i].op == 'r') { return s_calls[i].speed; }
	}
	TEST_FAIL_MESSAGE("no run");
	return 0.0f;
}


void test_the_speed_is_the_raw_bus_mapped_on_plus_minus_one_hundred(void)
{
	loopAt(RunLevel::RUNNING);

	combus_set_raw_analog(comBus, AnalogComBusID::TRACTION_BUS, comBus.analogBusMaxVal);
	loopAt(RunLevel::RUNNING);
	TEST_ASSERT_EQUAL_FLOAT(100.0f, lastSpeed(0u));

	combus_set_raw_analog(comBus, AnalogComBusID::TRACTION_BUS, 0u);
	loopAt(RunLevel::RUNNING);
	TEST_ASSERT_EQUAL_FLOAT(-100.0f, lastSpeed(0u));
}


void test_pol_inv_inverts_the_speed(void)
{
	loopAt(RunLevel::RUNNING);

	combus_set_raw_analog(comBus, AnalogComBusID::STEERING_BUS, comBus.analogBusMaxVal);
	loopAt(RunLevel::RUNNING);
	TEST_ASSERT_EQUAL_FLOAT(-100.0f, lastSpeed(1u));
}



// =============================================================================
// GUARDS
// =============================================================================

void test_no_device_and_no_backend_never_crash(void)
{
	EnvCfg     empty    = { .infoName = "empty", .dcDev = nullptr, .dcDevCount = 0u, .srvDev = nullptr, .srvDevCount = 0u };
	HwBackends backends;
	backends.dc = &dc_backend(empty, kFake);

	hw_update_init(empty, backends);
	setLevel(RunLevel::RUNNING);
	hw_update(empty, comBus);
	TEST_ASSERT_EQUAL_UINT8(0u, s_count);

	hw_update_init(s_machine, HwBackends{});      // no backend for the DC devices
	hw_update(s_machine, comBus);
	TEST_ASSERT_EQUAL_UINT8(0u, s_count);
}



// =============================================================================
// HW_UPDATE ALONE, ON A FAKE BACKEND
// =============================================================================

	/// What the fake backend saw: the last mode of each device, and its applies.
static HwDevMode s_mode[3];
static uint8_t   s_enters[3];
static uint8_t   s_applies[3];

static void genericEnter(uint8_t i, HwDevMode mode)  { if (i < 3u) { s_mode[i] = mode; ++s_enters[i]; } }
static void genericApply(uint8_t i, const ComBus&)   { if (i < 3u) { ++s_applies[i]; } }

static const HwBackend kGeneric = { genericEnter, genericApply };

static void bootOnGeneric(void)
{
	memset(s_enters, 0, sizeof(s_enters));
	memset(s_applies, 0, sizeof(s_applies));

	HwBackends backends;
	backends.dc = &kGeneric;
	hw_update_init(s_machine, backends);
}


void test_the_policy_of_a_motor_gives_each_level_its_mode(void)
{
	bootOnGeneric();
	TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(HwDevMode::SLEEP), static_cast<int>(s_mode[0]), "boot");

	const struct { RunLevel level; HwDevMode mode; } rows[] = {
		{ RunLevel::IDLE,        HwDevMode::STANDBY },
		{ RunLevel::STARTING,    HwDevMode::ARMED   },
		{ RunLevel::RUNNING,     HwDevMode::DRIVEN  },
		{ RunLevel::TURNING_OFF, HwDevMode::STANDBY },
		{ RunLevel::SLEEPING,    HwDevMode::SLEEP   },
		{ RunLevel::SHUTDOWN,    HwDevMode::SLEEP   },
	};

	for (const auto& row : rows) {
		loopAt(row.level);
		TEST_ASSERT_EQUAL(static_cast<int>(row.mode), static_cast<int>(s_mode[0]));
		TEST_ASSERT_EQUAL(static_cast<int>(row.mode), static_cast<int>(s_mode[2]));   // an actuator: the same policy
	}
}


void test_a_device_is_applied_only_in_driven_and_on_every_loop(void)
{
	bootOnGeneric();

	loopAt(RunLevel::IDLE);
	loopAt(RunLevel::IDLE);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_applies[0], "STANDBY: never applied");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(2u, s_enters[0], "boot, then IDLE once");

	loopAt(RunLevel::RUNNING);
	loopAt(RunLevel::RUNNING);
	loopAt(RunLevel::RUNNING);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(3u, s_applies[0], "DRIVEN: applied on every loop");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(3u, s_enters[0], "and entered once");
}


// =============================================================================
// THE LIGHTS AND THE ON/OFF OUTPUTS (part 2)
// =============================================================================

	/// A LED with levels on BRAKE_BUS (a channel at zero at its start), an on/off output on the
	/// digital HORN_BUS, an on/off LED on the analog BRAKE_BUS.
static DcDevice s_lightDevs[] = {
	{ .ID = 0, .infoName = "level LED",  .drvPort = nullptr, .DevType = DcDevType::LIGHT,
	  .signal = DcDrvSignal::PWM_ONE_WAY, .comChannel = AnalogComBusID::BRAKE_BUS },
	{ .ID = 1, .infoName = "horn relay", .drvPort = nullptr, .DevType = DcDevType::SOLENOID,
	  .signal = DcDrvSignal::ON_OFF, .digitalChannel = DigitalComBusID::HORN_BUS },
	{ .ID = 2, .infoName = "on/off LED", .drvPort = nullptr, .DevType = DcDevType::LIGHT,
	  .signal = DcDrvSignal::ON_OFF, .comChannel = AnalogComBusID::BRAKE_BUS },
	{ .ID = 3, .infoName = "power switch", .drvPort = nullptr, .DevType = DcDevType::SOLENOID,
	  .signal = DcDrvSignal::ON_OFF, .digitalChannel = DigitalComBusID::HORN_BUS, .policy = &kHwAlwaysPolicy },
};

static EnvCfg s_lights = { .infoName = "lights", .dcDev = s_lightDevs, .dcDevCount = 4u, .srvDev = nullptr, .srvDevCount = 0u };

	/** Boot the light machine on the DC backend and the fake verbs, at IDLE (a light is DRIVEN there). */
static void bootLights(void)
{
	HwBackends backends;
	backends.dc = &dc_backend(s_lights, kFake);
	hw_update_init(s_lights, backends);
	clearCalls();
}

static void lightsLoop(void) { setLevel(RunLevel::IDLE); hw_update(s_lights, comBus); }


void test_a_light_is_driven_at_idle_and_off_in_sleep_and_shutdown(void)
{
	bootLights();
	lightsLoop();
	expectCalls(0u, "swer", "a light at IDLE: entered DRIVEN, then applied");

	clearCalls();
	setLevel(RunLevel::SLEEPING);
	hw_update(s_lights, comBus);
	expectCalls(0u, "sSd", "a light in SLEEPING: off");

	clearCalls();
	setLevel(RunLevel::SHUTDOWN);
	hw_update(s_lights, comBus);
	expectCalls(0u, "sSd", "a light in SHUTDOWN: off");

	bootOnGeneric();                                  // the policy, on the generic backend
	const RunLevel driven[] = { RunLevel::IDLE, RunLevel::STARTING, RunLevel::RUNNING, RunLevel::TURNING_OFF };
	for (RunLevel level : driven) {
		TEST_ASSERT_EQUAL(static_cast<int>(HwDevMode::DRIVEN), static_cast<int>(hw_dc_policy(DcDevType::LIGHT).mode[static_cast<uint8_t>(level)]));
	}
}


void test_a_one_way_level_is_the_logical_bus_on_zero_to_one_hundred(void)
{
	bootLights();

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, 0);
	lightsLoop();
	TEST_ASSERT_EQUAL_FLOAT(0.0f, lastSpeed(0u));

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, static_cast<int32_t>(CbusMaxVal));
	lightsLoop();
	TEST_ASSERT_EQUAL_FLOAT(100.0f, lastSpeed(0u));

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, static_cast<int32_t>(CbusMaxVal / 2u));
	lightsLoop();
	TEST_ASSERT_FLOAT_WITHIN(1.0f, 50.0f, lastSpeed(0u));
}


void test_an_on_off_output_follows_its_digital_channel(void)
{
	bootLights();
	setLevel(RunLevel::RUNNING);                      // a SOLENOID keeps the policy of a motor: driven in RUNNING only

	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, true);
	hw_update(s_lights, comBus);
	TEST_ASSERT_EQUAL_FLOAT(100.0f, lastSpeed(1u));

	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, false);
	hw_update(s_lights, comBus);
	TEST_ASSERT_EQUAL_FLOAT(0.0f, lastSpeed(1u));

	clearCalls();
	setLevel(RunLevel::IDLE);
	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, true);
	hw_update(s_lights, comBus);
	expectCalls(1u, "swd", "a SOLENOID at IDLE: STANDBY, never driven");
}


void test_an_on_off_output_on_an_analog_channel_is_on_above_zero(void)
{
	bootLights();

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, 1);
	lightsLoop();
	TEST_ASSERT_EQUAL_FLOAT(100.0f, lastSpeed(2u));

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, 0);
	lightsLoop();
	TEST_ASSERT_EQUAL_FLOAT(0.0f, lastSpeed(2u));
}



// =============================================================================
// THE POLICY OF A DEVICE OVER THE ONE OF ITS TYPE (part 3)
// =============================================================================

void test_a_device_policy_overrides_the_policy_of_its_type(void)
{
	TEST_ASSERT_EQUAL_PTR_MESSAGE(&kHwMotorPolicy,  &hw_dc_policy_of(s_lightDevs[1]), "no policy of its own: the one of its type");
	TEST_ASSERT_EQUAL_PTR_MESSAGE(&kHwAlwaysPolicy, &hw_dc_policy_of(s_lightDevs[3]), "its own policy");

	bootLights();
	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, true);

	setLevel(RunLevel::SHUTDOWN);
	hw_update(s_lights, comBus);
	expectCalls(3u, "swer", "the power switch in SHUTDOWN: driven, it acts");
	expectCalls(1u, "sSd",  "a SOLENOID of the same type, without a policy of its own: asleep");
	TEST_ASSERT_EQUAL_FLOAT(100.0f, lastSpeed(3u));

	clearCalls();
	setLevel(RunLevel::SLEEPING);
	hw_update(s_lights, comBus);
	expectCalls(3u, "swer", "SLEEPING: still driven");
}



// =============================================================================
// THE CHECK OF A DC DEVICE AT BOOT (dc_dev_problem)
// =============================================================================

	/// A H-bridge (the default capability), a MOSFET on a PWM pin, a bare output.
static const DriverPort kHBridge = { .ID = 0, .infoName = "H-bridge", .pwmPin = 5 };
static const DriverPort kMosfet  = { .ID = 1, .infoName = "MOSFET",   .pwmPin = 6, .caps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF };
static const DriverPort kBare    = { .ID = 2, .infoName = "bare",     .pwmPin = 7, .caps = PortCap::ON_OFF };


void test_the_check_accepts_the_right_devices(void)
{
	const DcDevice motor  = { .ID = 0, .infoName = "motor",  .drvPort = &kHBridge, .DevType = DcDevType::DC_MOTOR,
	                          .signal = DcDrvSignal::PWM_TWO_WAY_NEUTRAL_CENTER, .comChannel = AnalogComBusID::TRACTION_BUS };
	const DcDevice level  = { .ID = 1, .infoName = "level",  .drvPort = &kMosfet,  .DevType = DcDevType::LIGHT,
	                          .signal = DcDrvSignal::PWM_ONE_WAY, .comChannel = AnalogComBusID::BRAKE_BUS };
	const DcDevice relay  = { .ID = 2, .infoName = "relay",  .drvPort = &kBare,    .DevType = DcDevType::SOLENOID,
	                          .signal = DcDrvSignal::ON_OFF, .digitalChannel = DigitalComBusID::HORN_BUS };
	const DcDevice onoff  = { .ID = 3, .infoName = "on/off", .drvPort = &kBare,    .DevType = DcDevType::LIGHT,
	                          .signal = DcDrvSignal::ON_OFF, .comChannel = AnalogComBusID::BRAKE_BUS };

	TEST_ASSERT_NULL(dc_dev_problem(motor));
	TEST_ASSERT_NULL(dc_dev_problem(level));
	TEST_ASSERT_NULL(dc_dev_problem(relay));
	TEST_ASSERT_NULL(dc_dev_problem(onoff));
}


void test_the_check_refuses_the_wrong_devices(void)
{
	const DcDevice both    = { .ID = 0, .infoName = "both",    .drvPort = &kBare, .DevType = DcDevType::SOLENOID, .signal = DcDrvSignal::ON_OFF,
	                           .comChannel = AnalogComBusID::BRAKE_BUS, .digitalChannel = DigitalComBusID::HORN_BUS };
	const DcDevice none    = { .ID = 1, .infoName = "none",    .drvPort = &kBare, .DevType = DcDevType::SOLENOID, .signal = DcDrvSignal::ON_OFF };
	const DcDevice digital = { .ID = 2, .infoName = "digital", .drvPort = &kMosfet, .DevType = DcDevType::LIGHT, .signal = DcDrvSignal::PWM_ONE_WAY,
	                           .digitalChannel = DigitalComBusID::HORN_BUS };
	const DcDevice twoWay  = { .ID = 3, .infoName = "light",   .drvPort = &kHBridge, .DevType = DcDevType::LIGHT, .signal = DcDrvSignal::PWM_TWO_WAY_NEUTRAL_CENTER,
	                           .comChannel = AnalogComBusID::BRAKE_BUS };
	const DcDevice levelOnBare = { .ID = 4, .infoName = "level", .drvPort = &kBare, .DevType = DcDevType::LIGHT, .signal = DcDrvSignal::PWM_ONE_WAY,
	                               .comChannel = AnalogComBusID::BRAKE_BUS };
	const DcDevice motorOnMosfet = { .ID = 5, .infoName = "motor", .drvPort = &kMosfet, .DevType = DcDevType::DC_MOTOR,
	                                 .signal = DcDrvSignal::PWM_TWO_WAY_NEUTRAL_CENTER, .comChannel = AnalogComBusID::TRACTION_BUS };

	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(both),          "two channels");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(none),          "no channel");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(digital),       "a digital channel on a level");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(twoWay),        "a light two ways");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(levelOnBare),   "levels on a bare output");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(motorOnMosfet), "a motor on a MOSFET");
}


// =============================================================================
// THE PORTS OF AN EXPANDER (port_provider)
// =============================================================================

	/// What the fake provider saw: the last level of each channel, and its writes.
static float   s_chan[16];
static uint8_t s_writes = 0u;

static void fakeWrite(uint8_t channel, float percent) { if (channel < 16u) { s_chan[channel] = percent; } ++s_writes; }

static const PortProvider kFakeExpander = { "fake expander", fakeWrite };
static const PortProvider kNoVerb       = { "no verb", nullptr };

	/// Two channels of the expander of index 1.
static const DriverPort kExpLevel = { .ID = 3, .infoName = "exp ch 5", .caps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                      .expander = PortExpander{ .provider = 1u, .channel = 5u } };
static const DriverPort kExpRelay = { .ID = 4, .infoName = "exp ch 6", .caps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                      .expander = PortExpander{ .provider = 1u, .channel = 6u } };

	/// A native LED, a LED with levels on the expander, an on/off LED active low on the expander.
static DcDevice s_expDevs[] = {
	{ .ID = 0, .infoName = "native LED", .drvPort = nullptr, .DevType = DcDevType::LIGHT,
	  .signal = DcDrvSignal::PWM_ONE_WAY, .comChannel = AnalogComBusID::BRAKE_BUS },
	{ .ID = 1, .infoName = "exp LED", .drvPort = &kExpLevel, .DevType = DcDevType::LIGHT,
	  .signal = DcDrvSignal::PWM_ONE_WAY, .comChannel = AnalogComBusID::BRAKE_BUS },
	{ .ID = 2, .infoName = "exp on/off", .drvPort = &kExpRelay, .DevType = DcDevType::LIGHT,
	  .signal = DcDrvSignal::ON_OFF, .polInv = true, .digitalChannel = DigitalComBusID::HORN_BUS },
};

static EnvCfg s_exp = { .infoName = "expander", .dcDev = s_expDevs, .dcDevCount = 3u, .srvDev = nullptr, .srvDevCount = 0u };

	/** Boot the expander machine on the DC backend and the fake verbs. */
static void bootExpander(void)
{
	for (float& c : s_chan) { c = -1.0f; }
	s_writes = 0u;

	HwBackends backends;
	backends.dc = &dc_backend(s_exp, kFake);
	hw_update_init(s_exp, backends);
}


void test_the_register_of_the_providers(void)
{
	port_provider_clear();

	TEST_ASSERT_FALSE_MESSAGE(port_provider_register(kPortProviderMax, kFakeExpander), "an index out of range");
	TEST_ASSERT_FALSE_MESSAGE(port_provider_register(1u, kNoVerb),                    "a provider without its verb");
	TEST_ASSERT_TRUE_MESSAGE (port_provider_register(1u, kFakeExpander),              "registered");
	TEST_ASSERT_FALSE_MESSAGE(port_provider_register(1u, kFakeExpander),              "an index already taken");
	TEST_ASSERT_EQUAL_PTR(&kFakeExpander, port_provider_get(1u));
	TEST_ASSERT_NULL(port_provider_get(0u));
	TEST_ASSERT_NULL(port_provider_get(kPortProviderMax));

	port_provider_clear();
	TEST_ASSERT_NULL_MESSAGE(port_provider_get(1u), "forgotten");
}


void test_the_check_of_a_device_on_an_expander(void)
{
	static const DriverPort hBridge = { .ID = 6, .infoName = "exp, H-bridge caps",
	                                    .expander = PortExpander{ .provider = 1u, .channel = 7u } };
	const DcDevice motor = { .ID = 0, .infoName = "motor", .drvPort = &hBridge, .DevType = DcDevType::DC_MOTOR,
	                         .signal = DcDrvSignal::PWM_TWO_WAY_NEUTRAL_CENTER, .comChannel = AnalogComBusID::TRACTION_BUS };

	port_provider_clear();
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(s_expDevs[1]), "its expander is not registered");

	TEST_ASSERT_TRUE(port_provider_register(1u, kFakeExpander));
	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(s_expDevs[1]), "registered: right");
	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(s_expDevs[2]), "an on/off device: right");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(motor), "a motor on an expander, even with the caps of a H-bridge");

	port_provider_clear();
}


void test_a_device_on_an_expander_goes_through_its_provider(void)
{
	port_provider_clear();
	TEST_ASSERT_TRUE(port_provider_register(1u, kFakeExpander));

	clearCalls();
	bootExpander();
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, s_chan[5], "boot: the expander LED stopped, its level at 0");
	expectCalls(1u, "", "boot: never a verb of the controller for a device on an expander");
	expectCalls(0u, "sSd", "boot: the native LED, by its verbs");

	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, static_cast<int32_t>(CbusMaxVal / 2u));
	clearCalls();
	setLevel(RunLevel::IDLE);
	hw_update(s_exp, comBus);
	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(1.0f, 50.0f, s_chan[5], "its level, on its channel");
	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(1.0f, 50.0f, lastSpeed(0u), "the native LED, the same level by its verbs");
	expectCalls(1u, "", "never a verb of the controller");

	port_provider_clear();
}


void test_an_on_off_device_on_an_expander_follows_its_polarity(void)
{
	port_provider_clear();
	TEST_ASSERT_TRUE(port_provider_register(1u, kFakeExpander));
	bootExpander();
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(100.0f, s_chan[6], "boot: stopped, active low: its channel high");

	setLevel(RunLevel::IDLE);
	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, true);
	hw_update(s_exp, comBus);
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, s_chan[6], "on, active low: 0");

	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, false);
	hw_update(s_exp, comBus);
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(100.0f, s_chan[6], "off, active low: 100");

	port_provider_clear();
}


void test_without_its_provider_a_device_on_an_expander_writes_nothing(void)
{
	port_provider_clear();
	clearCalls();
	bootExpander();

	setLevel(RunLevel::IDLE);
	combus_set_analog(comBus, AnalogComBusID::BRAKE_BUS, static_cast<int32_t>(CbusMaxVal));
	hw_update(s_exp, comBus);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, s_writes, "no provider: nothing written");
	expectCalls(1u, "", "and never a verb of the controller instead");
}



void setup() {
	delay(2000u);
	UNITY_BEGIN();

	RUN_TEST(test_boot_stops_sleeps_and_disables_every_device);
	RUN_TEST(test_idle_stops_wakes_up_and_disables);
	RUN_TEST(test_starting_stops_wakes_up_and_enables);
	RUN_TEST(test_running_enables_then_drives_on_every_loop);
	RUN_TEST(test_turning_off_stops_wakes_up_and_disables);
	RUN_TEST(test_sleeping_and_shutdown_stop_sleep_and_disable);
	RUN_TEST(test_a_new_level_with_the_same_mode_is_entered_again);
	RUN_TEST(test_a_level_outside_the_enumeration_changes_nothing);
	RUN_TEST(test_the_speed_is_the_raw_bus_mapped_on_plus_minus_one_hundred);
	RUN_TEST(test_pol_inv_inverts_the_speed);
	RUN_TEST(test_no_device_and_no_backend_never_crash);
	RUN_TEST(test_the_policy_of_a_motor_gives_each_level_its_mode);
	RUN_TEST(test_a_device_is_applied_only_in_driven_and_on_every_loop);
	RUN_TEST(test_a_light_is_driven_at_idle_and_off_in_sleep_and_shutdown);
	RUN_TEST(test_a_one_way_level_is_the_logical_bus_on_zero_to_one_hundred);
	RUN_TEST(test_an_on_off_output_follows_its_digital_channel);
	RUN_TEST(test_an_on_off_output_on_an_analog_channel_is_on_above_zero);
	RUN_TEST(test_a_device_policy_overrides_the_policy_of_its_type);
	RUN_TEST(test_the_check_accepts_the_right_devices);
	RUN_TEST(test_the_check_refuses_the_wrong_devices);
	RUN_TEST(test_the_register_of_the_providers);
	RUN_TEST(test_the_check_of_a_device_on_an_expander);
	RUN_TEST(test_a_device_on_an_expander_goes_through_its_provider);
	RUN_TEST(test_an_on_off_device_on_an_expander_follows_its_polarity);
	RUN_TEST(test_without_its_provider_a_device_on_an_expander_writes_nothing);

	UNITY_END();
}

void loop() {}

// EOF test_hw_update.cpp
