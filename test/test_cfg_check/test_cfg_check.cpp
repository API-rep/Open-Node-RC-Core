/******************************************************************************
 * @file test_cfg_check.cpp
 * @brief The checks of the tables of a board, before any init (core/system/hw/check/cfg_check.h).
 *
 * @details Fake tables of ports and of users, and a report that records every problem:
 *   - the ports of a board: a right table (two groups of bridges sharing their lines through
 *     two common instances, as the ESP32_8M_6S), then each refusal: a pin in two ports, a shared
 *     line with two roles, a pin twice in one port, a channel of an expander in two ports;
 *   - the users of the ports: one connector, one use, whoever the users are;
 *   - every problem is reported, not the first one only; without a receiver, they are counted;
 *   - the indicator of errors, in the stop (cfg_halt.h): its rhythm, held then released;
 *   - the stop (cfg_halt.h) keeps every problem sent to it, and counts those beyond its list.
 *     Its loop never returns: it is seen on the board, not here.
 *
 *   No jumper needed.  Run: pio test -e test_cfg_check
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>
#include <string.h>

#include <core/system/hw/check/cfg_check.h>
#include <core/system/hw/check/cfg_halt.h>                  // cfg_halt_sink(): what the stop keeps
#include <core/system/hw/dev/dc/dc_drv.h>              // DcDrvPins
#include <core/system/hw/controllers/controller.h>
#include <soc/gpio_reg.h>                                  // GPIO_ENABLE_REG: the outputs enabled

using namespace controller;



// =============================================================================
// FIXTURE
// =============================================================================

	/// What the report received.
static CfgProblem s_got[16];
static uint8_t    s_gotCount = 0u;

static void record(void*, const CfgProblem& problem)
{
	if (s_gotCount < 16u) { s_got[s_gotCount++] = problem; }
}

static const CfgReport kRecord = { record, nullptr };

void setUp(void)    { s_gotCount = 0u; }
void tearDown(void) {}


	/// Two groups of bridges, as the ESP32_8M_6S: each its brake, the enable, the sleep and the
	/// fault shared by both, through two common instances.
static const DcDrvPins kCommonA = { .enPin = GPIO33, .brkPin = GPIO26, .slpPin = GPIO25, .fltPin = GPIO34 };
static const DcDrvPins kCommonB = { .enPin = GPIO33, .brkPin = GPIO15, .slpPin = GPIO25, .fltPin = GPIO34 };
static const DcDrvPins kDrvA1   = { .ctrlPin = GPIO32, .common = &kCommonA };
static const DcDrvPins kDrvA2   = { .ctrlPin = GPIO27, .common = &kCommonA };
static const DcDrvPins kDrvB1   = { .ctrlPin = GPIO21, .common = &kCommonB };

static const DirectPins kSig19  = { .pins = { GPIO19 },         .pinCount = 1u };
static const DirectPins kCom    = { .pins = { GPIO18, GPIO13 }, .pinCount = 2u };

static const PortExpander kExp5 = { .provider = 1u, .channel = 5u };
static const PortExpander kExp6 = { .provider = 1u, .channel = 6u };

	/// A port of each kind, named after its connector.
static constexpr uint32_t kBridgeCaps = PortCap::TWO_WAY_PWM | PortCap::ONE_WAY_PWM | PortCap::ON_OFF;

static BoardPort port(const char* name, const DcDrvPins* hw)    { return { .infoName = name, .portCaps = kBridgeCaps,       .signalPower = SignalPower::POWER, .hw = hw }; }
static BoardPort port(const char* name, const DirectPins* hw)   { return { .infoName = name, .portCaps = PortCap::ON_OFF,   .signalPower = SignalPower::LOGIC, .hw = hw }; }
static BoardPort port(const char* name, const PortExpander* hw) { return { .infoName = name, .portCaps = PortCap::ON_OFF,   .signalPower = SignalPower::POWER, .hw = hw }; }



// =============================================================================
// THE PORTS OF A BOARD
// =============================================================================

	// A right table: the lines shared by two groups, with the same role in each
void test_a_right_table_of_ports_has_no_problem(void)
{
	const BoardPort ports[] = { port("M-1A", &kDrvA1), port("M-2A", &kDrvA2), port("M-1B", &kDrvB1),
	                            port("SRV-1A", &kSig19), port("COM", &kCom), port("EXP-5", &kExp5), port("EXP-6", &kExp6) };

	TEST_ASSERT_EQUAL_UINT8(0u, cfg_check_board_ports(ports, 7u, kRecord));
	TEST_ASSERT_EQUAL_UINT8(0u, s_gotCount);
}


	// A pin of its own in another port: refused, both ports named, the pin given
void test_a_pin_in_two_ports_is_refused(void)
{
	static const DirectPins onCtrl = { .pins = { GPIO27 }, .pinCount = 1u };     // the control pin of M-2A
	static const DirectPins onLine = { .pins = { GPIO26 }, .pinCount = 1u };     // the brake of group A
	const BoardPort ports[] = { port("M-2A", &kDrvA2), port("SRV-X", &onCtrl), port("SRV-Y", &onLine) };

	TEST_ASSERT_EQUAL_UINT8(2u, cfg_check_board_ports(ports, 3u, kRecord));
	TEST_ASSERT_EQUAL_STRING("a pin in two ports", s_got[0].what);
	TEST_ASSERT_EQUAL_STRING("M-2A",  s_got[0].first);
	TEST_ASSERT_EQUAL_STRING("SRV-X", s_got[0].second);
	TEST_ASSERT_EQUAL_INT16(27, s_got[0].pin);
	TEST_ASSERT_NULL(s_got[0].port);
	TEST_ASSERT_EQUAL_STRING_MESSAGE("a pin in two ports", s_got[1].what, "a shared line taken as the pin of another port");
	TEST_ASSERT_EQUAL_INT16(26, s_got[1].pin);
}


	// A shared line with another role elsewhere: the enable of one group, the sleep of the other
void test_a_shared_line_with_two_roles_is_refused(void)
{
	static const DcDrvPins commonX = { .enPin = GPIO33, .slpPin = GPIO4 };
	static const DcDrvPins commonY = { .enPin = GPIO5,  .slpPin = GPIO33 };
	static const DcDrvPins outX    = { .ctrlPin = GPIO32, .common = &commonX };
	static const DcDrvPins outY    = { .ctrlPin = GPIO21, .common = &commonY };
	const BoardPort ports[] = { port("M-X", &outX), port("M-Y", &outY) };

	TEST_ASSERT_EQUAL_UINT8(1u, cfg_check_board_ports(ports, 2u, kRecord));
	TEST_ASSERT_EQUAL_STRING("a shared line with two roles", s_got[0].what);
	TEST_ASSERT_EQUAL_INT16(33, s_got[0].pin);
}


	// A pin twice in one port: its control pin as its own enable
void test_a_pin_twice_in_one_port_is_refused(void)
{
	static const DcDrvPins twice = { .ctrlPin = GPIO5, .enPin = GPIO5 };
	const BoardPort ports[] = { port("M-Z", &twice) };

	TEST_ASSERT_EQUAL_UINT8(1u, cfg_check_board_ports(ports, 1u, kRecord));
	TEST_ASSERT_EQUAL_STRING("a pin twice in one port", s_got[0].what);
	TEST_ASSERT_EQUAL_STRING("M-Z", s_got[0].first);
	TEST_ASSERT_NULL(s_got[0].second);
	TEST_ASSERT_EQUAL_INT16(5, s_got[0].pin);
}


	// One channel of an expander in two ports; the same channel number on another expander is right
void test_a_channel_of_an_expander_in_two_ports_is_refused(void)
{
	static const PortExpander otherChip = { .provider = 2u, .channel = 5u };
	const BoardPort ports[] = { port("EXP-5", &kExp5), port("EXP-5 again", &kExp5), port("EXP2-5", &otherChip) };

	TEST_ASSERT_EQUAL_UINT8(1u, cfg_check_board_ports(ports, 3u, kRecord));
	TEST_ASSERT_EQUAL_STRING("a channel of an expander in two ports", s_got[0].what);
	TEST_ASSERT_EQUAL_STRING("EXP-5 again", s_got[0].second);
	TEST_ASSERT_EQUAL_INT16(-1, s_got[0].pin);
}


	// Every problem is reported, not the first one only; without a receiver, they are counted
void test_every_problem_is_reported_and_counted_without_a_receiver(void)
{
	static const DirectPins onCom = { .pins = { GPIO13 }, .pinCount = 1u };
	const BoardPort ports[] = { port("COM", &kCom), port("SRV-X", &onCom), port("EXP-5", &kExp5), port("EXP-5b", &kExp5) };

	TEST_ASSERT_EQUAL_UINT8(2u, cfg_check_board_ports(ports, 4u, kRecord));
	TEST_ASSERT_EQUAL_UINT8(2u, s_gotCount);
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(2u, cfg_check_board_ports(ports, 4u, CfgReport{}), "counted without a receiver");
	TEST_ASSERT_EQUAL_UINT8(0u, cfg_check_board_ports(nullptr, 4u, kRecord));
}



// =============================================================================
// THE USERS OF THE PORTS
// =============================================================================

static const BoardPort kPortM1A = port("M-1A",   &kDrvA1);
static const BoardPort kPortSrv = port("SRV-1A", &kSig19);
static const BoardPort kPortCom = port("COM",    &kCom);


	// One use per port: right; a user without a port is left to its own check
void test_one_user_per_port_is_right(void)
{
	const PortUser users[] = { { &kPortM1A, "steering" }, { &kPortSrv, "relay" }, { &kPortCom, "combus" }, { nullptr, "unwired" } };

	TEST_ASSERT_EQUAL_UINT8(0u, cfg_check_port_users(users, 4u, kRecord));
}


	// Two users on one port, whoever they are: refused, the port and both users named
void test_a_port_with_two_users_is_refused(void)
{
	const PortUser users[] = { { &kPortCom, "combus" }, { &kPortM1A, "steering" }, { &kPortCom, "a relay" } };

	TEST_ASSERT_EQUAL_UINT8(1u, cfg_check_port_users(users, 3u, kRecord));
	TEST_ASSERT_EQUAL_STRING("a port with two users", s_got[0].what);
	TEST_ASSERT_EQUAL_STRING("combus",  s_got[0].first);
	TEST_ASSERT_EQUAL_STRING("a relay", s_got[0].second);
	TEST_ASSERT_EQUAL_STRING("COM",     s_got[0].port);
	TEST_ASSERT_EQUAL_INT16(-1, s_got[0].pin);
}


	// Three users on one port: one problem per pair
void test_three_users_on_one_port_give_one_problem_per_pair(void)
{
	const PortUser users[] = { { &kPortSrv, "a" }, { &kPortSrv, "b" }, { &kPortSrv, "c" } };

	TEST_ASSERT_EQUAL_UINT8(3u, cfg_check_port_users(users, 3u, kRecord));
	TEST_ASSERT_EQUAL_UINT8(0u, cfg_check_port_users(nullptr, 3u, kRecord));
}



// =============================================================================
// THE INDICATOR OF ERRORS
// =============================================================================

	// The rhythm of the stop: three flashes of 150 ms, then a pause of 1 s, again and again
void test_the_indicator_flashes_three_times_then_pauses(void)
{
	const uint32_t cycle = 1900u;

	for (uint32_t n = 0u; n < 2u; ++n) {
		const uint32_t t0 = n * cycle;

		TEST_ASSERT_TRUE (cfg_halt_indicator_lit(t0 + 0u));
		TEST_ASSERT_TRUE (cfg_halt_indicator_lit(t0 + 149u));
		TEST_ASSERT_FALSE(cfg_halt_indicator_lit(t0 + 150u));
		TEST_ASSERT_TRUE (cfg_halt_indicator_lit(t0 + 300u));
		TEST_ASSERT_FALSE(cfg_halt_indicator_lit(t0 + 450u));
		TEST_ASSERT_TRUE (cfg_halt_indicator_lit(t0 + 600u));
		TEST_ASSERT_TRUE (cfg_halt_indicator_lit(t0 + 749u));
		TEST_ASSERT_FALSE_MESSAGE(cfg_halt_indicator_lit(t0 + 900u),  "the pause");
		TEST_ASSERT_FALSE_MESSAGE(cfg_halt_indicator_lit(t0 + 1899u), "the end of the pause");
	}
}


	// Held, it lights its pin at its active level; released, its pin is an input again (its
	// output disabled in the chip), and nothing is written.  On the board: the LED of the
	// development board, GPIO2.
void test_the_indicator_is_held_then_released(void)
{
	cfg_halt_indicator_begin(GPIO2, true);
	TEST_ASSERT_EQUAL_INT16(GPIO2, cfg_halt_indicator().pin);
	TEST_ASSERT_TRUE_MESSAGE((REG_READ(GPIO_ENABLE_REG) >> GPIO2) & 1u, "held: an output");
	TEST_ASSERT_EQUAL_INT_MESSAGE(LOW, digitalRead(GPIO2), "held: off");
	cfg_halt_indicator_write(true);
	TEST_ASSERT_EQUAL_INT_MESSAGE(HIGH, digitalRead(GPIO2), "lit, at its active level");

	cfg_halt_indicator_release();
	TEST_ASSERT_EQUAL_INT16(-1, cfg_halt_indicator().pin);
	TEST_ASSERT_FALSE_MESSAGE((REG_READ(GPIO_ENABLE_REG) >> GPIO2) & 1u, "released: an input");
	cfg_halt_indicator_write(true);   // released: nothing written
	TEST_ASSERT_FALSE_MESSAGE((REG_READ(GPIO_ENABLE_REG) >> GPIO2) & 1u, "still an input");
	TEST_ASSERT_EQUAL_INT_MESSAGE(LOW, digitalRead(GPIO2), "not lit");
}



// =============================================================================
// WHAT THE STOP KEEPS
// =============================================================================

	// The sink of the stop keeps each problem, in order; beyond its list, they are counted
void test_the_stop_keeps_every_problem_it_receives(void)
{
	const PortUser users[] = { { &kPortSrv, "a" }, { &kPortSrv, "b" }, { &kPortSrv, "c" } };

	cfg_halt_clear();
	TEST_ASSERT_EQUAL_UINT16(0u, cfg_halt_count());

	TEST_ASSERT_EQUAL_UINT8(3u, cfg_check_port_users(users, 3u, cfg_halt_sink()));
	TEST_ASSERT_EQUAL_UINT16(3u, cfg_halt_count());
	TEST_ASSERT_EQUAL_STRING("a", cfg_halt_state().problem[0].first);
	TEST_ASSERT_EQUAL_STRING("c", cfg_halt_state().problem[2].second);

	for (uint8_t i = 0u; i < kCfgHaltMax; ++i) { cfg_halt_add({ "more", "x", nullptr, nullptr, -1 }); }
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(kCfgHaltMax, cfg_halt_state().count, "the list is full");
	TEST_ASSERT_EQUAL_UINT8_MESSAGE(3u, cfg_halt_state().lost, "beyond it, counted");
	TEST_ASSERT_EQUAL_UINT16(kCfgHaltMax + 3u, cfg_halt_count());

	cfg_halt_clear();
}



void setup() {
	delay(2000u);
	UNITY_BEGIN();

	RUN_TEST(test_a_right_table_of_ports_has_no_problem);
	RUN_TEST(test_a_pin_in_two_ports_is_refused);
	RUN_TEST(test_a_shared_line_with_two_roles_is_refused);
	RUN_TEST(test_a_pin_twice_in_one_port_is_refused);
	RUN_TEST(test_a_channel_of_an_expander_in_two_ports_is_refused);
	RUN_TEST(test_every_problem_is_reported_and_counted_without_a_receiver);
	RUN_TEST(test_one_user_per_port_is_right);
	RUN_TEST(test_a_port_with_two_users_is_refused);
	RUN_TEST(test_three_users_on_one_port_give_one_problem_per_pair);
	RUN_TEST(test_the_indicator_flashes_three_times_then_pauses);
	RUN_TEST(test_the_indicator_is_held_then_released);
	RUN_TEST(test_the_stop_keeps_every_problem_it_receives);

	UNITY_END();
}

void loop() {}

// EOF test_cfg_check.cpp
