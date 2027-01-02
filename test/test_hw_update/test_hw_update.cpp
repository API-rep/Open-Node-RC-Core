/******************************************************************************
 * @file test_hw_update.cpp
 * @brief hw_update: the devices of the machine, each by its mode for each state.
 *
 * @details Two layers, tested apart and together:
 *   - hw_update alone, on a fake backend that records the modes and the applies: the mode for state of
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
 *   inverted by the device, exclusive or its port (dc_dev_inverted()).
 *   - a device on a port of an expander, through a fake port provider: the register of the
 *     providers, the check at boot, its level written on its channel, never a verb of the controller.
 *   - the check of a device against its port (board_port.h): the nature of its input, what a DC
 *     device or a servo accepts behind its port.
 *   - the two inversions, the device and its port (dc_dev_inverted()): their exclusive or, on a
 *     motor and on an on/off output of an expander; a level inverted is refused at boot.
 *   - the config of a device (DcCfg): its kind of signal, what it asks of its port, its frequency;
 *     shared, it gives the same kind to every device on it; each keeps its own channel and mode for state.
 *     The test devices share one config per kind.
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
#include <core/system/hw/dev/dc/dc_backend.h>
#include <core/system/hw/dev/dc/dc_drv.h>       // DcDrvPins, dc_drv_pins_resolved()
#include <core/system/hw/check/dc_check.h>     // dc_dev_problem()
#include <core/system/hw/check/srv_check.h>    // srv_dev_problem()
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


	/// The configs of the test devices, one per kind of signal: shared by every device that uses it.
static const DcCfg kTwoWayCfg    = DcTwoWayCfg{};
static const DcCfg kOneWayCfg    = DcOneWayCfg{};
static const DcCfg kOnOffCfg     = DcOnOffCfg{};
	/// A level at its own frequency.
static const DcCfg kOneWayPwmCfg = DcOneWayCfg{ .pwmFreq = 1000u };
	/// The config of the test servos: its defaults.
static const SrvCfg kServoCfg      = {};


	/// Two DC motors: the traction, and the steering inverted; a third device without a bus.
static DcDevice s_devs[] = {
	{ .ID = 0, .infoName = "traction", .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR }, .port = nullptr, .cfg = kTwoWayCfg },
	{ .ID = 1, .infoName = "steering", .channel = AnalogComBusID::STEERING_BUS, .spec = { .type = DcDevType::DC_MOTOR, .inverted = true }, .port = nullptr, .cfg = kTwoWayCfg },
	{ .ID = 2, .infoName = "no bus",   .spec = { .type = DcDevType::DC_ACTUATOR }, .port = nullptr, .cfg = kTwoWayCfg },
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


void test_the_mode_for_state_of_a_motor_gives_each_level_its_mode(void)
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
		TEST_ASSERT_EQUAL(static_cast<int>(row.mode), static_cast<int>(s_mode[2]));   // an actuator: the same mode for state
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
	{ .ID = 0, .infoName = "level LED",  .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = nullptr, .cfg = kOneWayCfg },
	{ .ID = 1, .infoName = "horn relay", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID }, .port = nullptr, .cfg = kOnOffCfg },
	{ .ID = 2, .infoName = "on/off LED", .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = nullptr, .cfg = kOnOffCfg },
	{ .ID = 3, .infoName = "power switch", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID, .modeForState = &kHwAlwaysModeForState }, .port = nullptr, .cfg = kOnOffCfg },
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

	bootOnGeneric();                                  // the mode for state, on the generic backend
	const RunLevel driven[] = { RunLevel::IDLE, RunLevel::STARTING, RunLevel::RUNNING, RunLevel::TURNING_OFF };
	for (RunLevel level : driven) {
		TEST_ASSERT_EQUAL(static_cast<int>(HwDevMode::DRIVEN), static_cast<int>(hw_dc_mode_for_state(DcDevType::LIGHT).mode[static_cast<uint8_t>(level)]));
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
	setLevel(RunLevel::RUNNING);                      // a SOLENOID keeps the mode for state of a motor: driven in RUNNING only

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

void test_a_device_mode_for_state_overrides_the_one_of_its_type(void)
{
	TEST_ASSERT_EQUAL_PTR_MESSAGE(&kHwMotorModeForState,  &hw_dc_mode_for_state_of(s_lightDevs[1]), "no mode for state of its own: the one of its type");
	TEST_ASSERT_EQUAL_PTR_MESSAGE(&kHwAlwaysModeForState, &hw_dc_mode_for_state_of(s_lightDevs[3]), "its own mode for state");

	bootLights();
	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, true);

	setLevel(RunLevel::SHUTDOWN);
	hw_update(s_lights, comBus);
	expectCalls(3u, "swer", "the power switch in SHUTDOWN: driven, it acts");
	expectCalls(1u, "sSd",  "a SOLENOID of the same type, without a mode for state of its own: asleep");
	TEST_ASSERT_EQUAL_FLOAT(100.0f, lastSpeed(3u));

	clearCalls();
	setLevel(RunLevel::SLEEPING);
	hw_update(s_lights, comBus);
	expectCalls(3u, "swer", "SLEEPING: still driven");
}


	// Two devices on one config: both take its kind of signal; each keeps its own channel, and its
	// own mode for state (in its spec: its own, or the one of its type)
void test_the_devices_on_one_config_share_what_it_does(void)
{
	const DcDevice relay = { .ID = 0, .infoName = "relay", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID, .modeForState = &kHwAlwaysModeForState }, .port = nullptr, .cfg = kOnOffCfg };
	const DcDevice lamp  = { .ID = 1, .infoName = "lamp",  .channel = AnalogComBusID::BRAKE_BUS,  .spec = { .type = DcDevType::LIGHT },    .port = nullptr, .cfg = kOnOffCfg };

	TEST_ASSERT_EQUAL_PTR_MESSAGE(&kHwAlwaysModeForState, &hw_dc_mode_for_state_of(relay), "its own mode for state");
	TEST_ASSERT_EQUAL_PTR_MESSAGE(&kHwLightModeForState,  &hw_dc_mode_for_state_of(lamp),  "on the same config, the mode for state of its type");
	TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<DcOnOffCfg>(lamp.cfg), "the kind of the config");
	TEST_ASSERT_TRUE_MESSAGE(&relay.cfg == &lamp.cfg, "one instance");
	TEST_ASSERT_TRUE_MESSAGE(dev_analog_channel(lamp.channel) == AnalogComBusID::BRAKE_BUS, "its own channel");
	TEST_ASSERT_TRUE_MESSAGE(dev_digital_channel(relay.channel) == DigitalComBusID::HORN_BUS, "and the other its own");
}



// =============================================================================
// THE CHECK OF A DC DEVICE AT BOOT (dc_dev_problem)
// =============================================================================

	/// What is behind the fake ports: a H-bridge, the pin of a MOSFET, a bare pin, a servo signal.
static const DcDrvPins  kDrv5    = { .ctrlPin = 5u };
static const DirectPins kPin6    = { .pins = { 6u },  .pinCount = 1u };
static const DirectPins kPin7    = { .pins = { 7u },  .pinCount = 1u };
static const DirectPins kPin8    = { .pins = { 8u },  .pinCount = 1u };
static const DirectPins kNoPin   = { .pins = { 0u },  .pinCount = 0u };

	/// A H-bridge, a MOSFET on a PWM pin, a bare output: POWER; a servo connector: LOGIC, its rail.
static const BoardPort kHBridge = { .infoName = "H-bridge", .portCaps = PortCap::TWO_WAY_PWM | PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                    .signalPower = SignalPower::POWER, .hw = &kDrv5 };
static const BoardPort kMosfet  = { .infoName = "MOSFET",   .portCaps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                    .signalPower = SignalPower::POWER, .hw = &kPin6 };
static const BoardPort kBare    = { .infoName = "bare",     .portCaps = PortCap::ON_OFF,
                                    .signalPower = SignalPower::POWER, .hw = &kPin7 };
static const BoardPort kServoCn = { .infoName = "servo",    .portCaps = PortCap::SERVO_SIG | PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                    .signalPower = SignalPower::LOGIC, .hw = &kPin8 };


void test_the_check_accepts_the_right_devices(void)
{
	const DcDevice motor  = { .ID = 0, .infoName = "motor",  .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR }, .port = &kHBridge, .cfg = kTwoWayCfg };
	const DcDevice level  = { .ID = 1, .infoName = "level",  .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = &kMosfet, .cfg = kOneWayCfg };
	const DcDevice relay  = { .ID = 2, .infoName = "relay",  .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID }, .port = &kBare, .cfg = kOnOffCfg };
	const DcDevice onoff  = { .ID = 3, .infoName = "on/off", .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = &kBare, .cfg = kOnOffCfg };

	TEST_ASSERT_NULL(dc_dev_problem(motor));
	TEST_ASSERT_NULL(dc_dev_problem(level));
	TEST_ASSERT_NULL(dc_dev_problem(relay));
	TEST_ASSERT_NULL(dc_dev_problem(onoff));
}


void test_the_check_refuses_the_wrong_devices(void)
{
		// Two channels at once: impossible by construction, a device has one DevChannel
	const DcDevice none   = { .ID = 1, .infoName = "none",    .spec = { .type = DcDevType::SOLENOID }, .port = &kBare, .cfg = kOnOffCfg };
	const DcDevice digital = { .ID = 2, .infoName = "digital", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::LIGHT }, .port = &kMosfet, .cfg = kOneWayCfg };
	const DcDevice twoWay  = { .ID = 3, .infoName = "light",   .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = &kHBridge, .cfg = kTwoWayCfg };
	const DcDevice levelOnBare = { .ID = 4, .infoName = "level", .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = &kBare, .cfg = kOneWayCfg };
	const DcDevice motorOnMosfet = { .ID = 5, .infoName = "motor", .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR }, .port = &kMosfet, .cfg = kTwoWayCfg };

	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(none),          "no channel");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(digital),       "a digital channel on a level");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(twoWay),        "a light two ways");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(levelOnBare),   "levels on a bare output");
	TEST_ASSERT_NOT_NULL_MESSAGE(dc_dev_problem(motorOnMosfet), "a motor on a MOSFET");
}


	// The kind of signal of a config: what it asks of its port, its frequency; unset and an ESC
	// refused.  An on/off device with PWM settings: impossible by construction, its kind has none.
void test_the_kind_of_signal_of_a_config(void)
{
	static const DcCfg unset = DcUnsetSignal{};
	static const DcCfg esc   = DcServoSigCfg{};
	static const DcCfg motor = DcTwoWayCfg{ .pwmFreq = 16000u };

	TEST_ASSERT_EQUAL_UINT32(PortCap::TWO_WAY_PWM, dc_cfg_port_cap(kTwoWayCfg));
	TEST_ASSERT_EQUAL_UINT32(PortCap::ONE_WAY_PWM, dc_cfg_port_cap(kOneWayCfg));
	TEST_ASSERT_EQUAL_UINT32(PortCap::ON_OFF,      dc_cfg_port_cap(kOnOffCfg));
	TEST_ASSERT_EQUAL_UINT32(PortCap::SERVO_SIG,   dc_cfg_port_cap(esc));
	TEST_ASSERT_EQUAL_UINT32(PortCap::NONE,        dc_cfg_port_cap(unset));

	TEST_ASSERT_TRUE_MESSAGE(dc_cfg_pwm_freq(motor).has_value(),         "a motor: a frequency");
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(16000u, *dc_cfg_pwm_freq(motor),    "a motor: its frequency");
	TEST_ASSERT_TRUE_MESSAGE(dc_cfg_pwm_freq(kOneWayPwmCfg).has_value(), "a level: a frequency");
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(1000u, *dc_cfg_pwm_freq(kOneWayPwmCfg), "a level: its frequency");
	TEST_ASSERT_FALSE_MESSAGE(dc_cfg_pwm_freq(kTwoWayCfg).has_value(),        "none named: the default of the driver");
	TEST_ASSERT_FALSE_MESSAGE(dc_cfg_pwm_freq(kOnOffCfg).has_value(),         "on/off: no PWM");

	const DcDevice noSignal = { .ID = 0, .infoName = "no signal", .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR }, .port = &kHBridge, .cfg = unset };
	const DcDevice onEsc    = { .ID = 1, .infoName = "ESC",       .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR, .inputPower = SignalPower::LOGIC }, .port = &kServoCn, .cfg = esc };
	const DcDevice levelPwm = { .ID = 2, .infoName = "level",     .channel = AnalogComBusID::BRAKE_BUS,    .spec = { .type = DcDevType::LIGHT }, .port = &kMosfet, .cfg = kOneWayPwmCfg };

	TEST_ASSERT_EQUAL_STRING("no signal", dc_dev_problem(noSignal));
	TEST_ASSERT_EQUAL_STRING("an ESC on a servo signal is not handled yet", dc_dev_problem(onEsc));
	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(levelPwm), "a level with its frequency");
}


	// Rb3, Rb4: the nature of the input of a DC device against the signal of its port
void test_the_check_of_the_nature_of_its_input(void)
{
	const DcDevice module   = { .ID = 0, .infoName = "relay module", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID, .inputPower = SignalPower::LOGIC }, .port = &kServoCn, .cfg = kOnOffCfg };
	const DcDevice onBridge = { .ID = 1, .infoName = "relay module", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID, .inputPower = SignalPower::LOGIC }, .port = &kHBridge, .cfg = kOnOffCfg };
	const DcDevice coil     = { .ID = 2, .infoName = "relay coil",   .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID }, .port = &kServoCn, .cfg = kOnOffCfg };

	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(module), "a relay module on a servo connector");
	TEST_ASSERT_EQUAL_STRING("a logic device on a power output: its voltage", dc_dev_problem(onBridge));
	TEST_ASSERT_EQUAL_STRING("a power device on a logic signal: its current", dc_dev_problem(coil));
}


	// Rb5: what a DC device accepts behind its port, by its kind
void test_the_check_of_what_a_dc_device_accepts_behind_its_port(void)
{
	static const BoardPort twoWayPins = { .infoName = "pins, H-bridge caps", .portCaps = PortCap::TWO_WAY_PWM | PortCap::ON_OFF,
	                                      .signalPower = SignalPower::POWER, .hw = &kPin6 };
	static const BoardPort empty      = { .infoName = "no pin", .portCaps = PortCap::ON_OFF,
	                                      .signalPower = SignalPower::POWER, .hw = &kNoPin };

	const DcDevice motor  = { .ID = 0, .infoName = "motor",  .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR }, .port = &twoWayPins, .cfg = kTwoWayCfg };
	const DcDevice onoff  = { .ID = 1, .infoName = "on/off", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID }, .port = &twoWayPins, .cfg = kOnOffCfg };
	const DcDevice noPin  = { .ID = 2, .infoName = "on/off", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID }, .port = &empty, .cfg = kOnOffCfg };
	const DcDevice bridge = { .ID = 3, .infoName = "motor",  .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR }, .port = &kHBridge, .cfg = kTwoWayCfg };

	TEST_ASSERT_EQUAL_STRING("direct pins deliver one way or on/off only", dc_dev_problem(motor));
	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(onoff),  "on/off on direct pins");
	TEST_ASSERT_EQUAL_STRING("its port has no pin", dc_dev_problem(noPin));
	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(bridge), "a motor on a bridge output");
}


	// Rb4, Rb5: a servo asks a servo signal, a LOGIC input, on direct pins
void test_the_check_of_a_servo_against_its_port(void)
{
	static const DcDrvPins drvSig = { .ctrlPin = 9u };
	static const BoardPort servoCaps = { .infoName = "DC driver, servo caps", .portCaps = PortCap::SERVO_SIG,
	                                     .signalPower = SignalPower::LOGIC, .hw = &drvSig };
	static const BoardPort servoNone = { .infoName = "servo, no pin", .portCaps = PortCap::SERVO_SIG,
	                                     .signalPower = SignalPower::LOGIC, .hw = &kNoPin };

	const SrvDevice onServo  = { .ID = 0, .infoName = "servo", .port = &kServoCn, .cfg = kServoCfg };
	const SrvDevice onBridge = { .ID = 1, .infoName = "servo", .port = &kHBridge, .cfg = kServoCfg };
	const SrvDevice onBare   = { .ID = 2, .infoName = "servo", .port = &kBare, .cfg = kServoCfg };
	const SrvDevice onOther  = { .ID = 3, .infoName = "servo", .port = &servoCaps, .cfg = kServoCfg };
	const SrvDevice unwired  = { .ID = 4, .infoName = "servo", .port = nullptr, .cfg = kServoCfg };
	const SrvDevice noPin    = { .ID = 5, .infoName = "servo", .port = &servoNone, .cfg = kServoCfg };

	TEST_ASSERT_NULL_MESSAGE(srv_dev_problem(onServo), "a servo on a servo connector");
	TEST_ASSERT_EQUAL_STRING("its port cannot deliver it", srv_dev_problem(onBridge));
	TEST_ASSERT_EQUAL_STRING("its port cannot deliver it", srv_dev_problem(onBare));
	TEST_ASSERT_EQUAL_STRING("a servo needs direct pins",  srv_dev_problem(onOther));
	TEST_ASSERT_NULL_MESSAGE(srv_dev_problem(unwired), "no port: its init reports it");
	TEST_ASSERT_EQUAL_STRING("its port has no pin",        srv_dev_problem(noPin));

	const SrvDevice analogCh  = { .ID = 6, .infoName = "servo", .channel = AnalogComBusID::STEERING_BUS, .port = &kServoCn, .cfg = kServoCfg };
	const SrvDevice digitalCh = { .ID = 7, .infoName = "servo", .channel = DigitalComBusID::HORN_BUS,    .port = &kServoCn, .cfg = kServoCfg };

	TEST_ASSERT_NULL_MESSAGE(srv_dev_problem(analogCh), "a servo on an analog channel");
	TEST_ASSERT_EQUAL_STRING("a servo needs an analog channel", srv_dev_problem(digitalCh));
}


	// The pins of a DC driver output: its own where set, else those of its common instance, one level only
void test_the_pins_of_a_dc_driver_output_take_its_common_instance(void)
{
	static const DcDrvModel kModel = { .infoName = "model" };
	static const DcDrvPins   kDeep  = { .fltPin = 34u };
	static const DcDrvPins   kCommon = { .ctrlPin = 99u, .enPin = 33u, .brkPin = 26u, .slpPin = 25u,
	                                     .driverModel = &kModel, .common = &kDeep };
	static const DcDrvPins   kOwn    = { .ctrlPin = 32u, .dirPin = 18u, .brkPin = 15u, .common = &kCommon };
	static const DcDrvPins   kAlone  = { .ctrlPin = 21u, .enPin = 4u };

	const DcDrvPins out = dc_drv_pins_resolved(kOwn);

	TEST_ASSERT_EQUAL_UINT8_MESSAGE(32u, out.ctrlPin,  "its control pin, never the common one");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(18u, *out.dirPin,  "its own direction");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(15u, *out.brkPin,  "its own brake wins over the common one");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(33u, *out.enPin,   "enable from the common instance");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(25u, *out.slpPin,  "sleep from the common instance");
	TEST_ASSERT_TRUE_MESSAGE(out.driverModel == &kModel, "the model from the common instance");
	TEST_ASSERT_FALSE_MESSAGE(out.fltPin.has_value(),   "one level only: the common of the common is ignored");
	TEST_ASSERT_NULL_MESSAGE(out.common,                "resolved: no common instance left");

	const DcDrvPins alone = dc_drv_pins_resolved(kAlone);

	TEST_ASSERT_EQUAL_UINT8_MESSAGE(4u, *alone.enPin, "without a common instance: its own pins");
	TEST_ASSERT_FALSE_MESSAGE(alone.slpPin.has_value(), "without a common instance: nothing added");
}



// =============================================================================
// THE TWO INVERSIONS: THE DEVICE, AND ITS PORT
// =============================================================================

	/// A H-bridge and a MOSFET whose board inverts the level.
static const BoardPort kInvBridge = { .infoName = "inverted H-bridge", .portCaps = PortCap::TWO_WAY_PWM | PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                      .signalPower = SignalPower::POWER, .invertedLevel = true, .hw = &kDrv5 };
static const BoardPort kInvMosfet = { .infoName = "inverted MOSFET", .portCaps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                      .signalPower = SignalPower::POWER, .invertedLevel = true, .hw = &kPin6 };


	// The inversion applied: the device, exclusive or its port; without a port, the device alone
void test_the_inversion_is_the_device_exclusive_or_its_port(void)
{
	const DcDevice plainAlone   = { .ID = 0, .infoName = "plain",    .spec = { .inverted = false }, .port = nullptr, .cfg = kTwoWayCfg };
	const DcDevice invAlone     = { .ID = 1, .infoName = "inverted", .spec = { .inverted = true },  .port = nullptr, .cfg = kTwoWayCfg };
	const DcDevice plainOnPlain = { .ID = 2, .infoName = "plain",    .spec = { .inverted = false }, .port = &kHBridge, .cfg = kTwoWayCfg };
	const DcDevice invOnPlain   = { .ID = 3, .infoName = "inverted", .spec = { .inverted = true },  .port = &kHBridge, .cfg = kTwoWayCfg };
	const DcDevice plainOnInv   = { .ID = 4, .infoName = "plain",    .spec = { .inverted = false }, .port = &kInvBridge, .cfg = kTwoWayCfg };
	const DcDevice invOnInv     = { .ID = 5, .infoName = "inverted", .spec = { .inverted = true },  .port = &kInvBridge, .cfg = kTwoWayCfg };

	TEST_ASSERT_FALSE_MESSAGE(dc_dev_inverted(plainAlone),   "no port, plain");
	TEST_ASSERT_TRUE_MESSAGE (dc_dev_inverted(invAlone),     "no port, inverted");
	TEST_ASSERT_FALSE_MESSAGE(dc_dev_inverted(plainOnPlain), "plain on a plain port");
	TEST_ASSERT_TRUE_MESSAGE (dc_dev_inverted(invOnPlain),   "inverted on a plain port");
	TEST_ASSERT_TRUE_MESSAGE (dc_dev_inverted(plainOnInv),   "plain on an inverted port");
	TEST_ASSERT_FALSE_MESSAGE(dc_dev_inverted(invOnInv),     "inverted on an inverted port: they cancel out");
}


	/// Two motors on TRACTION_BUS, on an inverted port: one plain, one inverted itself.
static DcDevice s_invDevs[] = {
	{ .ID = 0, .infoName = "plain",    .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR }, .port = &kInvBridge, .cfg = kTwoWayCfg },
	{ .ID = 1, .infoName = "inverted", .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR, .inverted = true }, .port = &kInvBridge, .cfg = kTwoWayCfg },
};

static EnvCfg s_inv = { .infoName = "inverted port", .dcDev = s_invDevs, .dcDevCount = 2u, .srvDev = nullptr, .srvDevCount = 0u };


	// A motor on an inverted port turns the other way; inverted itself too, it turns forward
void test_an_inverted_port_inverts_the_speed_of_a_motor(void)
{
	HwBackends backends;
	backends.dc = &dc_backend(s_inv, kFake);
	hw_update_init(s_inv, backends);
	clearCalls();

	combus_set_raw_analog(comBus, AnalogComBusID::TRACTION_BUS, comBus.analogBusMaxVal);
	setLevel(RunLevel::RUNNING);
	hw_update(s_inv, comBus);

	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(-100.0f, lastSpeed(0u), "plain on an inverted port: backward");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE( 100.0f, lastSpeed(1u), "inverted on an inverted port: forward");
}


	// A level inverted, by its mounting or by its port, is refused: stopped at 0, it would be fully on
void test_the_check_refuses_an_inverted_level(void)
{
	const DcDevice invLevel   = { .ID = 0, .infoName = "level",  .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT, .inverted = true }, .port = &kMosfet, .cfg = kOneWayCfg };
	const DcDevice onInvPort  = { .ID = 1, .infoName = "level",  .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = &kInvMosfet, .cfg = kOneWayCfg };
	const DcDevice twice      = { .ID = 2, .infoName = "level",  .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT, .inverted = true }, .port = &kInvMosfet, .cfg = kOneWayCfg };
	const DcDevice onoffOnInv = { .ID = 3, .infoName = "on/off", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::SOLENOID }, .port = &kInvMosfet, .cfg = kOnOffCfg };

	TEST_ASSERT_EQUAL_STRING("an inverted level is not handled yet", dc_dev_problem(invLevel));
	TEST_ASSERT_EQUAL_STRING("an inverted level is not handled yet", dc_dev_problem(onInvPort));
	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(twice),      "inverted twice: a plain level");
	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(onoffOnInv), "an on/off device on an inverted port: active low, right");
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
static const PortExpander kExpCh5 = { .provider = 1u, .channel = 5u };
static const PortExpander kExpCh6 = { .provider = 1u, .channel = 6u };
static const PortExpander kExpCh7 = { .provider = 1u, .channel = 7u };
static const PortExpander kExpCh8 = { .provider = 1u, .channel = 8u };
static const PortExpander kExpCh9 = { .provider = 1u, .channel = 9u };

static const BoardPort kExpLevel = { .infoName = "exp ch 5", .portCaps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                     .signalPower = SignalPower::POWER, .hw = &kExpCh5 };
static const BoardPort kExpRelay = { .infoName = "exp ch 6", .portCaps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                     .signalPower = SignalPower::POWER, .hw = &kExpCh6 };
static const BoardPort kExpInv8  = { .infoName = "exp ch 8", .portCaps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                     .signalPower = SignalPower::POWER, .invertedLevel = true, .hw = &kExpCh8 };
static const BoardPort kExpInv9  = { .infoName = "exp ch 9", .portCaps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
                                     .signalPower = SignalPower::POWER, .invertedLevel = true, .hw = &kExpCh9 };

	/// A native LED, a LED with levels on the expander, an on/off LED active low on the expander;
	/// on an inverted port of the expander, an on/off LED plain (active low), and inverted (active high).
static DcDevice s_expDevs[] = {
	{ .ID = 0, .infoName = "native LED", .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = nullptr, .cfg = kOneWayCfg },
	{ .ID = 1, .infoName = "exp LED", .channel = AnalogComBusID::BRAKE_BUS, .spec = { .type = DcDevType::LIGHT }, .port = &kExpLevel, .cfg = kOneWayCfg },
	{ .ID = 2, .infoName = "exp on/off", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::LIGHT, .inverted = true }, .port = &kExpRelay, .cfg = kOnOffCfg },
	{ .ID = 3, .infoName = "exp inv port", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::LIGHT }, .port = &kExpInv8, .cfg = kOnOffCfg },
	{ .ID = 4, .infoName = "exp inv twice", .channel = DigitalComBusID::HORN_BUS, .spec = { .type = DcDevType::LIGHT, .inverted = true }, .port = &kExpInv9, .cfg = kOnOffCfg },
};

static EnvCfg s_exp = { .infoName = "expander", .dcDev = s_expDevs, .dcDevCount = 5u, .srvDev = nullptr, .srvDevCount = 0u };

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
	static const BoardPort hBridge = { .infoName = "exp, H-bridge caps", .portCaps = PortCap::TWO_WAY_PWM | PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
	                                   .signalPower = SignalPower::POWER, .hw = &kExpCh7 };
	const DcDevice motor = { .ID = 0, .infoName = "motor", .channel = AnalogComBusID::TRACTION_BUS, .spec = { .type = DcDevType::DC_MOTOR }, .port = &hBridge, .cfg = kTwoWayCfg };

	port_provider_clear();
	TEST_ASSERT_NULL_MESSAGE(dc_dev_problem(s_expDevs[1]), "not registered: the config is right, the registration is a fact of the init");
	TEST_ASSERT_FALSE_MESSAGE(dc_dev_expander_ready(s_expDevs[1]), "its expander is not registered: not ready");
	TEST_ASSERT_TRUE_MESSAGE(dc_dev_expander_ready(s_expDevs[0]), "a device not on an expander: always ready");

	TEST_ASSERT_TRUE(port_provider_register(1u, kFakeExpander));
	TEST_ASSERT_TRUE_MESSAGE(dc_dev_expander_ready(s_expDevs[1]), "registered: ready");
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
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(100.0f, s_chan[8], "boot: on an inverted port, active low: high");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f,   s_chan[9], "boot: inverted on an inverted port, active high: low");

	setLevel(RunLevel::IDLE);
	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, true);
	hw_update(s_exp, comBus);
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, s_chan[6], "on, active low: 0");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f,   s_chan[8], "on, an inverted port: 0");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(100.0f, s_chan[9], "on, inverted twice: 100");

	combus_set_digital(comBus, DigitalComBusID::HORN_BUS, false);
	hw_update(s_exp, comBus);
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(100.0f, s_chan[6], "off, active low: 100");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(100.0f, s_chan[8], "off, an inverted port: 100");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f,   s_chan[9], "off, inverted twice: 0");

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
	RUN_TEST(test_the_mode_for_state_of_a_motor_gives_each_level_its_mode);
	RUN_TEST(test_a_device_is_applied_only_in_driven_and_on_every_loop);
	RUN_TEST(test_a_light_is_driven_at_idle_and_off_in_sleep_and_shutdown);
	RUN_TEST(test_a_one_way_level_is_the_logical_bus_on_zero_to_one_hundred);
	RUN_TEST(test_an_on_off_output_follows_its_digital_channel);
	RUN_TEST(test_an_on_off_output_on_an_analog_channel_is_on_above_zero);
	RUN_TEST(test_a_device_mode_for_state_overrides_the_one_of_its_type);
	RUN_TEST(test_the_devices_on_one_config_share_what_it_does);
	RUN_TEST(test_the_check_accepts_the_right_devices);
	RUN_TEST(test_the_check_refuses_the_wrong_devices);
	RUN_TEST(test_the_kind_of_signal_of_a_config);
	RUN_TEST(test_the_check_of_the_nature_of_its_input);
	RUN_TEST(test_the_check_of_what_a_dc_device_accepts_behind_its_port);
	RUN_TEST(test_the_check_of_a_servo_against_its_port);
	RUN_TEST(test_the_inversion_is_the_device_exclusive_or_its_port);
	RUN_TEST(test_an_inverted_port_inverts_the_speed_of_a_motor);
	RUN_TEST(test_the_check_refuses_an_inverted_level);
	RUN_TEST(test_the_pins_of_a_dc_driver_output_take_its_common_instance);
	RUN_TEST(test_the_register_of_the_providers);
	RUN_TEST(test_the_check_of_a_device_on_an_expander);
	RUN_TEST(test_a_device_on_an_expander_goes_through_its_provider);
	RUN_TEST(test_an_on_off_device_on_an_expander_follows_its_polarity);
	RUN_TEST(test_without_its_provider_a_device_on_an_expander_writes_nothing);

	UNITY_END();
}

void loop() {}

// EOF test_hw_update.cpp
