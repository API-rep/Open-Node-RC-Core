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

	UNITY_END();
}

void loop() {}

// EOF test_hw_update.cpp
