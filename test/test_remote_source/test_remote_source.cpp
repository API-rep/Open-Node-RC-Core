/******************************************************************************
 * @file  test_remote_source.cpp
 * @brief Source manager of the command sources: one source alive drives the inputs of the type.
 *
 * @details Two scripted fake sources (A and B) stand for the modules: the test says
 *   when each one is alive and what it gives.  Their mapper writes THROTTLE_STICK and
 *   HORN_BTN, BOARD inputs of the dumper truck, with the identity of the board.  One
 *   call of remote_sources_update() = one cycle.
 *
 *   Rows:
 *     1  one source alive: its values reach the inputs, NODE_LINK_FAIL false;
 *     2  the source alive drives, whatever its rank;
 *     3  loss: the inputs back to their safe value, NODE_LINK_FAIL true;
 *     4  two sources alive: no mapper runs, safe values, NODE_LINK_FAIL true;
 *     5  return: the source drives again, NODE_LINK_FAIL false;
 *     6  no source, or too many: NODE_LINK_FAIL true;
 *     7  a link to another node lost: NODE_LINK_FAIL true, the source still drives;
 *     8  a source back with a command held waits, inputs at their safe value, until all its
 *        inputs are at rest for kRemoteRestHoldMs (review 08, finding 3);
 *     9  at rest at the same time: an input released, then held again while another is
 *        released, does not count;
 *     10 a break in the rest starts the hold again;
 *     11 an exempt input (not in the rest list) may be held, but not before the source drives;
 *     12 each way a source becomes the driver waits: return, end of two alive, another source;
 *     13 nothing to find at rest: the source drives at once;
 *     14 INPUTS_SAFE_INIT, written every cycle: true when the inputs of the rest list are at
 *        their safe value, false when one is held; true without a source and during the wait
 *        (the position of the commands, not their health);
 *     15 an exempt input held, or an empty rest list: INPUTS_SAFE_INIT stays true.
 *
 *   Then a module (remote_module.h), with a fake backend that writes PS4_LY and
 *   PS4_CIRCLE, a reframer that adds an offset and counts its passes, and the
 *   tables (R3):
 *     m1  the module drives through the source manager: backend, reframer, then mapper;
 *     m2  the table of the instance replaces the one of the type;
 *     m3  a refused table at boot: the source is refused, never alive;
 *     m4  a refused table at the door: the previous one stays;
 *     m5  the checks: an input twice, a channel read twice, not an input, too long;
 *     m6  the reframer runs for a source alive only;
 *     m7  one read per period;
 *     m8  the table of the type for the PS4 passes the checks;
 *     m9  the scaling of the PS4 axes;
 *     m10 the cost of a read with a reframer of six chains (measure, printed);
 *     m11 a source that went silent is not alive, up to the maximum age, and comes back;
 *     m12 a module without an age, or without a maximum age, is refused, at the door too;
 *     m14 the maximum age holds on every cycle, not only once per read (review 09, A1);
 *     m15 a module whose age goes missing at the door is refused, never kept (review 09, A3);
 *     16  a rest list or a list of inputs with a count but no array: never at rest, no
 *         crash, and nothing reaches the bus through the inputs (review 09, finding 2);
 *     m13 the PS4 backend, fed through the library: the silence, and the values of before
 *         a loss, which never count (review 08).
 *
 *   No jumper needed.  Run: pio test -e test_remote_source
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>
#include <iterator>   // std::size

#include "combus.h"
#include <core/system/combus/combus_access.h>
#include <core/system/combus/combus_res.h>                            // CbusNeutral
#include <core/system/combus/protocol/link/combus_link_supervisor.h>  // combus_link_supervisor_start()
#include <core/system/input/remote_source.h>
#include <core/system/input/remote_module.h>
#include <core/system/input/ps4/ps4_backend.h>                           // ps4_scale_axis()
#include <core/config/machines/dumper_truck/inputs/ps4_map.h>           // kPs4TypeMap, ps4_instance_map()
#include <core/system/combus/processors/math/cb_scale.h>                 // cb_scale_fn, for the cost
#include <core/system/combus/processors/proc_chain.h>                    // proc_chain_update()

#include <PS4Controller.h>

	// The entries of the library its Bluetooth task calls (ps4_int.h): the controller, played by the test
extern "C" void ps4ConnectEvent( uint8_t isConnected );
extern "C" void ps4PacketEvent( ps4_t ps4, ps4_event_t event );



// =============================================================================
// FIXTURE
// =============================================================================

	/// A scripted source: alive or not, and what it gives.
struct FakeSource {
	bool     alive    = false;
	uint16_t throttle = 0u;
	bool     horn     = false;
	bool     routesThrottle = true;   ///< false: its table has no row for the throttle
	bool     routesKey = false;       ///< true: its table has a row for the key (a key button of its own)
	bool     key       = false;
	uint16_t polls    = 0u;
	uint16_t applies  = 0u;
};


static bool fakePoll( ComBus& /*bus*/, void* ctx )
{
	FakeSource* f = static_cast<FakeSource*>(ctx);
	++f->polls;

	return f->alive;
}


static void fakeApply( ComBus& bus, void* ctx )
{
	FakeSource* f = static_cast<FakeSource*>(ctx);
	++f->applies;

	if (f->routesThrottle) {
		TEST_ASSERT_TRUE_MESSAGE(combus_set_raw_analog(bus, AnalogComBusID::THROTTLE_STICK, f->throttle),
		                         "the mapper of a source cannot write a BOARD input");
	}
	TEST_ASSERT_TRUE(combus_set_digital(bus, DigitalComBusID::HORN_BTN, f->horn));
	if (f->routesKey) { TEST_ASSERT_TRUE(combus_set_digital(bus, DigitalComBusID::KEY_BTN, f->key)); }
}


static FakeSource s_a;
static FakeSource s_b;

static const RemoteSourceDev kDevs[] = {
	{ "fake_a", fakePoll, fakeApply, &s_a },
	{ "fake_b", fakePoll, fakeApply, &s_b },
};

static const AnalogComBusID  kAnalogInputs[]  = { AnalogComBusID::THROTTLE_STICK, AnalogComBusID::STEERING_STICK };
static const DigitalComBusID kDigitalInputs[] = { DigitalComBusID::HORN_BTN, DigitalComBusID::KEY_BTN };

static RemoteSources s_sources;


static uint16_t analog( AnalogComBusID id )   { return combus_get_raw_analog(comBus, id); }
static bool     digital( DigitalComBusID id ) { return comBus.digitalBus[static_cast<uint8_t>(id)].value; }
static bool     nodeLinkFail( void )          { return digital(DigitalComBusID::NODE_LINK_FAIL); }

	/** One cycle of the source manager. */
static void cycle( void ) { remote_sources_update(s_sources, comBus); }


	/** Inputs away from their safe value, so that a safe value is seen being written. */
static void moveInputs( void )
{
	combus_set_raw_analog(comBus, AnalogComBusID::THROTTLE_STICK, 1000u);
	combus_set_raw_analog(comBus, AnalogComBusID::STEERING_STICK, 2000u);
	combus_set_digital(comBus, DigitalComBusID::HORN_BTN, true);
	combus_set_digital(comBus, DigitalComBusID::KEY_BTN, true);
}


	/** Inputs at their safe value: sticks at neutral, buttons released. */
static void assertSafeValues( void )
{
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, analog(AnalogComBusID::THROTTLE_STICK));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, analog(AnalogComBusID::STEERING_STICK));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::HORN_BTN));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::KEY_BTN));
}


	/** Fresh start: both sources dead, the contributor at its default (fault), no link watched. */
void setUp( void )
{
	s_a = {};
	s_b = {};
	s_a.throttle = 50000u;
	s_a.horn     = true;
	s_b.throttle = 12000u;
	s_b.horn     = false;

	s_sources        = {};
	s_sources.devs   = kDevs;
	s_sources.count  = static_cast<uint8_t>(std::size(kDevs));
	s_sources.inputs = {
		{ kAnalogInputs,  static_cast<uint8_t>(std::size(kAnalogInputs)) },
		{ kDigitalInputs, static_cast<uint8_t>(std::size(kDigitalInputs)) },
	};

	combus_link_supervisor_start(nullptr, 0u);
	combus_set_digital(comBus, DigitalComBusID::NODE_LINK_FAIL, true);
	moveInputs();
}

void tearDown( void ) {}



// =============================================================================
// ROWS
// =============================================================================

void test_row1_one_source_alive_drives_the_inputs( void )
{
	s_a.alive = true;
	cycle();

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(s_sources.watch.state));
	TEST_ASSERT_EQUAL_UINT16(50000u, analog(AnalogComBusID::THROTTLE_STICK));
	TEST_ASSERT_TRUE(digital(DigitalComBusID::HORN_BTN));
	TEST_ASSERT_FALSE_MESSAGE(nodeLinkFail(), "one source drives: NODE_LINK_FAIL must be written false");
	TEST_ASSERT_EQUAL_UINT16(1u, s_a.applies);
}


void test_row2_the_source_alive_drives_whatever_its_rank( void )
{
	s_b.alive = true;
	cycle();

	TEST_ASSERT_EQUAL_UINT8(1u, s_sources.watch.active);
	TEST_ASSERT_EQUAL_UINT16(12000u, analog(AnalogComBusID::THROTTLE_STICK));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::HORN_BTN));
	TEST_ASSERT_EQUAL_UINT16(0u, s_a.applies);
	TEST_ASSERT_EQUAL_UINT16(1u, s_b.applies);
	TEST_ASSERT_FALSE(nodeLinkFail());
}


void test_row3_loss_sends_the_inputs_back_to_their_safe_value( void )
{
	s_a.alive = true;
	cycle();

	s_a.alive = false;
	moveInputs();
	cycle();

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::NONE), static_cast<int>(s_sources.watch.state));
	assertSafeValues();
	TEST_ASSERT_TRUE(nodeLinkFail());
	TEST_ASSERT_EQUAL_UINT16(1u, s_a.applies);   // no mapper after the loss
}


void test_row4_two_sources_alive_block_the_driving( void )
{
	s_a.alive = true;
	s_b.alive = true;
	cycle();

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::SEVERAL), static_cast<int>(s_sources.watch.state));
	assertSafeValues();
	TEST_ASSERT_TRUE(nodeLinkFail());
	TEST_ASSERT_EQUAL_UINT16(0u, s_a.applies);
	TEST_ASSERT_EQUAL_UINT16(0u, s_b.applies);
	TEST_ASSERT_EQUAL_UINT16(1u, s_a.polls);    // both are asked
	TEST_ASSERT_EQUAL_UINT16(1u, s_b.polls);
}


void test_row5_return_the_source_drives_again( void )
{
	s_a.alive = true;
	cycle();
	s_a.alive = false;
	cycle();
	TEST_ASSERT_TRUE(nodeLinkFail());

	s_a.alive = true;
	cycle();

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(s_sources.watch.state));
	TEST_ASSERT_EQUAL_UINT16(50000u, analog(AnalogComBusID::THROTTLE_STICK));
	TEST_ASSERT_FALSE(nodeLinkFail());
}


void test_row5b_one_of_two_leaves_the_other_drives( void )
{
	s_a.alive = true;
	s_b.alive = true;
	cycle();
	TEST_ASSERT_TRUE(nodeLinkFail());

	s_a.alive = false;
	cycle();

	TEST_ASSERT_EQUAL_UINT8(1u, s_sources.watch.active);
	TEST_ASSERT_EQUAL_UINT16(12000u, analog(AnalogComBusID::THROTTLE_STICK));
	TEST_ASSERT_FALSE(nodeLinkFail());
}


	/** Row 5c: A drives, then B alone in the same cycle; B routes no throttle: the throttle of A
	 *  must not stay, it gets back its safe value (review 05, BUG02). */
void test_row5c_a_new_driver_starts_from_the_safe_values( void )
{
	s_a.alive = true;
	cycle();
	TEST_ASSERT_EQUAL_UINT16(50000u, analog(AnalogComBusID::THROTTLE_STICK));

	s_a.alive          = false;
	s_b.alive          = true;
	s_b.routesThrottle = false;
	cycle();

	TEST_ASSERT_EQUAL_UINT8(1u, s_sources.watch.active);
	TEST_ASSERT_FALSE(nodeLinkFail());
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(CbusNeutral, analog(AnalogComBusID::THROTTLE_STICK),
	                                 "the throttle of the previous source stayed");
}


void test_row6_no_source_declared_is_a_loss( void )
{
	s_sources.devs  = nullptr;
	s_sources.count = 0u;
	combus_set_digital(comBus, DigitalComBusID::NODE_LINK_FAIL, false);
	cycle();

	assertSafeValues();
	TEST_ASSERT_TRUE(nodeLinkFail());
}


void test_row6b_too_many_sources_is_a_loss( void )
{
	s_a.alive       = true;
	s_sources.count = kRemoteSourceMaxCount + 1u;   // devs is too short, but nothing is read
	combus_set_digital(comBus, DigitalComBusID::NODE_LINK_FAIL, false);
	cycle();

	TEST_ASSERT_EQUAL_UINT16(0u, s_a.polls);
	assertSafeValues();
	TEST_ASSERT_TRUE(nodeLinkFail());
}


void test_row7_a_lost_link_to_another_node_counts( void )
{
		// One receiving link to another node, never seen: lost at once
	static const ComDev   dev = { "node_link", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL, nullptr,
	                              LinkActivation::ALWAYS, nullptr };
	static ComLinkRuntime rt[1];

	rt[0]                     = {};
	rt[0].dev                 = &dev;
	rt[0].watch.receives      = true;
	rt[0].watch.linkTimeoutMs = 100u;
	combus_link_supervisor_start(rt, 1u);

	s_a.alive = true;
	cycle();

	TEST_ASSERT_TRUE_MESSAGE(nodeLinkFail(), "a lost link to another node must raise NODE_LINK_FAIL");
	TEST_ASSERT_EQUAL_UINT16(50000u, analog(AnalogComBusID::THROTTLE_STICK));   // the source still drives

	combus_link_supervisor_start(nullptr, 0u);
	cycle();
	TEST_ASSERT_FALSE(nodeLinkFail());
}



	/** The rest list of rows 8 to 12: the throttle and the horn. */
static const AnalogComBusID  kRestAnalog[]  = { AnalogComBusID::THROTTLE_STICK };
static const DigitalComBusID kRestDigital[] = { DigitalComBusID::HORN_BTN };

static void restOnThrottleAndHorn( void )
{
	s_sources.rest = { { kRestAnalog, 1u }, { kRestDigital, 1u } };
}

static RemoteSourceState state( void ) { return s_sources.watch.state; }

	/** Cycles during `ms` milliseconds. */
static void cyclesFor( uint32_t ms )
{
	for (const uint32_t t0 = millis(); (millis() - t0) < ms; ) { cycle(); delay(2u); }
}


void test_row8_a_source_back_with_a_command_held_waits( void )
{
	restOnThrottleAndHorn();
	s_a.alive = true;                     // throttle 50000, horn held
	cycle();

	TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()),
	                          "a source back with a command held drives at once");
	assertSafeValues();
	TEST_ASSERT_TRUE(nodeLinkFail());
	TEST_ASSERT_EQUAL_UINT16(1u, s_a.applies);   // its mapper runs, for the check

		// Held for long: it keeps waiting
	cyclesFor(kRemoteRestHoldMs * 2u);
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()));
	assertSafeValues();

		// All released: still waiting until the hold is over
	s_a.throttle = CbusNeutral;
	s_a.horn     = false;
	cycle();
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()));
	TEST_ASSERT_TRUE(nodeLinkFail());
	cyclesFor(kRemoteRestHoldMs + 10u);

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
	TEST_ASSERT_FALSE(nodeLinkFail());

		// Now it drives: a real press reaches the machine
	s_a.horn = true;
	cycle();
	TEST_ASSERT_TRUE(digital(DigitalComBusID::HORN_BTN));
}


void test_the_inputs_that_hold_a_start_are_counted( void )
{
	restOnThrottleAndHorn();
	s_a.alive = true;                     // throttle 50000, horn held
	cycle();                              // waiting: the bus is back to the safe values

	TEST_ASSERT_EQUAL_UINT8(0u, remote_sources_log_held(s_sources, comBus));

	s_a.throttle = CbusNeutral;
	s_a.horn     = false;
	cyclesFor(kRemoteRestHoldMs + 10u);
	s_a.throttle = 50000u;                // driving: the throttle pushed, then the horn too
	cycle();
	TEST_ASSERT_EQUAL_UINT8(1u, remote_sources_log_held(s_sources, comBus));

	s_a.horn = true;
	cycle();
	TEST_ASSERT_EQUAL_UINT8(2u, remote_sources_log_held(s_sources, comBus));
}


void test_row9_at_rest_at_the_same_time( void )
{
	restOnThrottleAndHorn();
	s_a.alive = true;
	cycle();

		// The horn released, the throttle held
	s_a.horn = false;
	cyclesFor(kRemoteRestHoldMs + 10u);
		// The horn held again, the throttle released: each has been at rest, never together
	s_a.horn     = true;
	s_a.throttle = CbusNeutral;
	cyclesFor(kRemoteRestHoldMs + 10u);

	TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()),
	                          "inputs at rest one after the other let the source drive");
	assertSafeValues();

	s_a.horn = false;
	cyclesFor(kRemoteRestHoldMs + 10u);
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
}


void test_row10_a_break_in_the_rest_starts_the_hold_again( void )
{
	restOnThrottleAndHorn();
	s_a.throttle = CbusNeutral;
	s_a.horn     = false;
	s_a.alive    = true;
	cyclesFor(kRemoteRestHoldMs - 30u);

		// One cycle held, then at rest again
	s_a.horn = true;
	cycle();
	s_a.horn = false;
	cyclesFor(kRemoteRestHoldMs - 30u);

	TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()),
	                          "the hold did not start again after a break");
	cyclesFor(40u);
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
}


void test_row11_an_exempt_input_may_be_held( void )
{
	static const DigitalComBusID none[] = { DigitalComBusID::HORN_BTN };
	s_sources.rest = { { kRestAnalog, 1u }, { none, 0u } };    // the horn is exempt (safeAtInit: false)

	s_a.throttle = CbusNeutral;
	s_a.horn     = true;
	s_a.alive    = true;
	cycle();

		// Waiting: even the exempt input keeps its safe value
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()));
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::HORN_BTN), "an exempt input reached the machine before the source drives");

	cyclesFor(kRemoteRestHoldMs + 10u);
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
	TEST_ASSERT_TRUE(digital(DigitalComBusID::HORN_BTN));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, analog(AnalogComBusID::THROTTLE_STICK));
}


	/** Row 12: the source at rest, until it drives. */
static void driveAtRest( FakeSource& s )
{
	s.throttle = CbusNeutral;
	s.horn     = false;
	cyclesFor(kRemoteRestHoldMs + 10u);
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
}


void test_row12_each_way_to_become_the_driver_waits( void )
{
	restOnThrottleAndHorn();

		// Return after a loss
	s_a.alive = true;
	driveAtRest(s_a);
	s_a.alive = false;
	cycle();
	s_a.alive    = true;
	s_a.throttle = 60000u;
	cycle();
	TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()), "return");
	assertSafeValues();

		// The end of two sources alive
	driveAtRest(s_a);
	s_b.alive = true;
	cycle();
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::SEVERAL), static_cast<int>(state()));
	s_b.alive    = false;
	s_a.throttle = 60000u;
	cycle();
	TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()), "end of two");
	assertSafeValues();

		// Another source, in the same cycle
	driveAtRest(s_a);
	s_a.alive    = false;
	s_b.alive    = true;
	s_b.throttle = 60000u;
	cycle();
	TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()), "another source");
	TEST_ASSERT_EQUAL_UINT8(1u, s_sources.watch.active);
	assertSafeValues();
	TEST_ASSERT_TRUE(nodeLinkFail());
}


void test_row13_nothing_to_find_at_rest_drives_at_once( void )
{
	s_a.alive = true;                     // the rest list is empty (setUp)
	cycle();

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
	TEST_ASSERT_EQUAL_UINT16(50000u, analog(AnalogComBusID::THROTTLE_STICK));
}


// =============================================================================
// THE KEY OF A SOURCE WITHOUT A KEY BUTTON  (autoKey: a short pulse at each take-over)
// =============================================================================

	/// Source a has no key button; source b has one (its own key, never pulsed for it).
static const RemoteSourceDev kDevsAutoKey[] = {
	{ "fake_a", fakePoll, fakeApply, &s_a, true  },
	{ "fake_b", fakePoll, fakeApply, &s_b, false },
};

static const DigitalComBusID kKeyInput = DigitalComBusID::KEY_BTN;

	/// What the key did while the cycles ran: its rises, and the hours of the last rise and fall.
struct KeySeen {
	bool     prev    = false;
	uint16_t rises   = 0u;
	uint32_t riseMs  = 0u;
	uint32_t fallMs  = 0u;
};

static KeySeen s_key;

	/** The board of these rows: a key input, the throttle and the horn to find at rest, a at rest. */
static void autoKeyBoard( void )
{
	s_sources.devs     = kDevsAutoKey;
	s_sources.keyInput = &kKeyInput;
	restOnThrottleAndHorn();
	s_a.throttle = CbusNeutral;
	s_a.horn     = false;
	s_b.throttle = CbusNeutral;
	s_key        = {};
	combus_set_digital(comBus, DigitalComBusID::KEY_BTN, false);   // setUp moved it: a pressed key must come from the source manager
}

	/** Cycles during `ms` milliseconds, watching the key. */
static void keyCyclesFor( uint32_t ms )
{
	for (const uint32_t t0 = millis(); (millis() - t0) < ms; ) {
		cycle();

		const bool k = digital(DigitalComBusID::KEY_BTN);
		if (k && !s_key.prev)  { ++s_key.rises; s_key.riseMs = millis(); }
		if (!k && s_key.prev)  { s_key.fallMs = millis(); }
		s_key.prev = k;

		delay(2u);
	}
}


void test_auto_key_a_take_over_turns_the_key_once_with_a_short_pulse( void )
{
	autoKeyBoard();
	s_a.alive = true;
	keyCyclesFor(kRemoteRestHoldMs + 300u);

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(1u, s_key.rises, "a source without a key button must turn the key once when it takes over");
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::KEY_BTN), "the key must be released after the pulse");

	const uint32_t pulse = s_key.fallMs - s_key.riseMs;
	TEST_ASSERT_TRUE_MESSAGE(pulse >= kRemoteKeyPulseMs - 5u && pulse <= kRemoteKeyPulseMs + 20u, "the pulse is not a short one");

		// Driving on: the key is never turned again
	keyCyclesFor(500u);
	TEST_ASSERT_EQUAL_UINT16(1u, s_key.rises);
}


void test_auto_key_waits_for_the_inputs_at_rest( void )
{
	autoKeyBoard();
	s_a.throttle = 50000u;                // a stick held at boot
	s_a.alive    = true;
	keyCyclesFor(kRemoteRestHoldMs * 3u);

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()));
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(0u, s_key.rises, "the key was turned with an input held");

	s_a.throttle = CbusNeutral;           // released: the machine starts by itself
	keyCyclesFor(kRemoteRestHoldMs + 100u);
	TEST_ASSERT_EQUAL_UINT16(1u, s_key.rises);
}


void test_auto_key_turns_the_key_again_when_the_source_comes_back( void )
{
	autoKeyBoard();
	s_a.alive = true;
	keyCyclesFor(kRemoteRestHoldMs + 100u);
	TEST_ASSERT_EQUAL_UINT16(1u, s_key.rises);

	s_a.alive = false;                    // lost
	keyCyclesFor(100u);
	TEST_ASSERT_FALSE(digital(DigitalComBusID::KEY_BTN));

	s_a.alive = true;                     // back, at rest: the machine starts again
	keyCyclesFor(kRemoteRestHoldMs + 100u);
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(2u, s_key.rises, "the source came back: the key must be turned again");
}


void test_auto_key_is_never_turned_for_a_source_with_its_key_button( void )
{
	autoKeyBoard();
	s_b.alive = true;                     // b has its own key button
	keyCyclesFor(kRemoteRestHoldMs + 200u);

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
	TEST_ASSERT_EQUAL_UINT16(0u, s_key.rises);
}


void test_auto_key_is_never_turned_on_a_board_without_a_key_input( void )
{
	autoKeyBoard();
	s_sources.keyInput = nullptr;         // no key on this board
	s_a.alive = true;
	keyCyclesFor(kRemoteRestHoldMs + 200u);

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(state()));
	TEST_ASSERT_EQUAL_UINT16(0u, s_key.rises);
}


void test_auto_key_a_lost_source_stops_the_pulse( void )
{
	autoKeyBoard();
	s_a.alive = true;
		// Cycle up to the take-over: the key pressed (bounded, never more than the hold and a margin)
	for (const uint32_t t0 = millis(); !digital(DigitalComBusID::KEY_BTN) && (millis() - t0) < kRemoteRestHoldMs + 100u; ) {
		cycle();
		delay(2u);
	}
	TEST_ASSERT_TRUE_MESSAGE(digital(DigitalComBusID::KEY_BTN), "the take-over did not press the key");
	TEST_ASSERT_TRUE(s_sources.watch.keyPulsing);

	s_a.alive = false;                    // lost in the middle of the pulse
	cycle();
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::KEY_BTN), "a lost source must release the key at once");
	TEST_ASSERT_FALSE(s_sources.watch.keyPulsing);
}


void test_auto_key_leaves_the_key_button_of_the_source_alone_out_of_the_pulse( void )
{
	autoKeyBoard();
	s_a.routesKey = true;                 // a has a key button too (the PS4 of the trial)
	s_a.alive     = true;
	keyCyclesFor(kRemoteRestHoldMs + 200u);
	TEST_ASSERT_EQUAL_UINT16(1u, s_key.rises);                    // the pulse of the take-over
	TEST_ASSERT_FALSE(digital(DigitalComBusID::KEY_BTN));

	s_a.key = true;                       // the driver presses its own key button
	cycle();
	TEST_ASSERT_TRUE_MESSAGE(digital(DigitalComBusID::KEY_BTN), "the source manager masked the key button of the source");

	s_a.key = false;
	cycle();
	TEST_ASSERT_FALSE(digital(DigitalComBusID::KEY_BTN));
}


static bool inputsSafeInit( void )         { return digital(DigitalComBusID::INPUTS_SAFE_INIT); }
static void setInputsSafeInit( bool v )    { combus_set_digital(comBus, DigitalComBusID::INPUTS_SAFE_INIT, v); }


void test_row14_the_fact_follows_the_inputs( void )
{
	restOnThrottleAndHorn();

		// No source: the inputs at their safe value
	setInputsSafeInit(false);
	cycle();
	TEST_ASSERT_TRUE_MESSAGE(inputsSafeInit(), "not written, or false without a source");

		// A source back with a command held waits: the inputs stay at their safe value
	s_a.alive = true;                     // throttle 50000, horn held
	setInputsSafeInit(false);
	cycle();
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()));
	TEST_ASSERT_TRUE(inputsSafeInit());

		// It drives, at rest
	driveAtRest(s_a);
	TEST_ASSERT_TRUE(inputsSafeInit());

		// A stick held, then a button held
	s_a.throttle = 60000u;
	cycle();
	TEST_ASSERT_FALSE_MESSAGE(inputsSafeInit(), "a stick held");
	s_a.throttle = CbusNeutral;
	s_a.horn     = true;
	cycle();
	TEST_ASSERT_FALSE_MESSAGE(inputsSafeInit(), "a button held");
	s_a.horn = false;
	setInputsSafeInit(false);
	cycle();
	TEST_ASSERT_TRUE_MESSAGE(inputsSafeInit(), "everything released");

		// A loss with a command held: the position, not the health
	s_a.horn  = true;
	s_a.alive = false;
	setInputsSafeInit(false);
	cycle();
	TEST_ASSERT_TRUE(inputsSafeInit());
	TEST_ASSERT_TRUE(nodeLinkFail());
}


void test_row15_an_exempt_input_does_not_count( void )
{
	static const DigitalComBusID none[] = { DigitalComBusID::HORN_BTN };
	s_sources.rest = { { kRestAnalog, 1u }, { none, 0u } };    // the horn is exempt

	s_a.alive = true;
	driveAtRest(s_a);
	s_a.horn = true;
	setInputsSafeInit(false);
	cycle();
	TEST_ASSERT_TRUE(digital(DigitalComBusID::HORN_BTN));
	TEST_ASSERT_TRUE_MESSAGE(inputsSafeInit(), "an exempt input counted");

		// An empty rest list: nothing to find at rest
	s_sources.rest = {};
	s_a.throttle   = 60000u;
	setInputsSafeInit(false);
	cycle();
	TEST_ASSERT_EQUAL_UINT16(60000u, analog(AnalogComBusID::THROTTLE_STICK));
	TEST_ASSERT_TRUE(inputsSafeInit());
}



// =============================================================================
// MODULE FIXTURE
// =============================================================================

	/// A scripted backend: connected or not, the age of its sample, and what the controller gives.
struct FakeBackend {
	bool     connected = false;
	uint32_t ageMs     = 0u;
	uint16_t ly        = CbusNeutral;
	bool     circle    = false;
	uint16_t reads     = 0u;
};

static FakeBackend s_backend;


static uint32_t fakeSampleAge( void* ctx )
{
	const FakeBackend* b = static_cast<const FakeBackend*>(ctx);

	return b->connected ? b->ageMs : kRemoteNoSample;
}


	/// Rewrites both channels on every call, as the contract of refresh() wants.
static void fakeRefresh( ComBus& bus, bool alive, void* ctx )
{
	FakeBackend* b = static_cast<FakeBackend*>(ctx);
	++b->reads;

	combus_set_raw_analog(bus, AnalogComBusID::PS4_LY, alive ? b->ly : CbusNeutral);
	combus_set_digital(bus, DigitalComBusID::PS4_CIRCLE, alive && b->circle);
}


	/// The reframer: adds kOffset to the value, counts its passes in its state.  A chain sees the
	/// logical value: PS4_LY is centred (`zeroAt: neutral`), signed around 0.
static constexpr uint16_t kOffset = 1000u;

static void offsetFn( CbProc* proc, int32_t& value, bool& /*claimed*/ )
{
	++*static_cast<uint16_t*>(proc->state);
	value = value + static_cast<int32_t>(kOffset);
}

static uint16_t s_reframes = 0u;

static CbProc s_reframeProcs[] = {
	{ .name = "offset", .fn = offsetFn, .cfg = nullptr, .state = &s_reframes },
};

static CbChain s_reframeChains[] = {
	{ .name = "reframe_ly", .inCh = AnalogComBusID::PS4_LY, .outCh = AnalogComBusID::PS4_LY,
	  .procs = s_reframeProcs, .procCount = 1u },
};


	/// The inputs of the dumper truck on this board: all of them.
static const AnalogComBusID kAllAnalogInputs[] = {
	AnalogComBusID::THROTTLE_STICK, AnalogComBusID::STEERING_STICK, AnalogComBusID::DUMP_STICK,
	AnalogComBusID::BRAKE_STICK,
};
static const DigitalComBusID kAllDigitalInputs[] = {
	DigitalComBusID::SUBGEAR_SET_BTN,   DigitalComBusID::GEAR_UP_BTN,       DigitalComBusID::GEAR_DOWN_BTN,
	DigitalComBusID::CRUISE_UP_BTN,     DigitalComBusID::CRUISE_DOWN_BTN,   DigitalComBusID::HORN_BTN,
	DigitalComBusID::KEY_BTN,           DigitalComBusID::DIRECT_DRIVE_BTN,  DigitalComBusID::CRUISE_TOGGLE_BTN,
	DigitalComBusID::LIGHT_SWITCH_BTN,  DigitalComBusID::LIGHT_UP_BTN,      DigitalComBusID::LIGHT_DOWN_BTN,
	DigitalComBusID::BEACON_BTN,        DigitalComBusID::WORK_LIGHTS_BTN,   DigitalComBusID::INDICATOR_LEFT_BTN,
	DigitalComBusID::INDICATOR_RIGHT_BTN,
};
static const RemoteInputs kAllInputs = {
	{ kAllAnalogInputs,  static_cast<uint8_t>(std::size(kAllAnalogInputs)) },
	{ kAllDigitalInputs, static_cast<uint8_t>(std::size(kAllDigitalInputs)) },
};


	/// The table of the type, for the fake source: LY to the throttle, circle to the horn.
static const RemoteAnalogRoute  kTypeAnalog[]  = { { AnalogComBusID::PS4_LY, AnalogComBusID::THROTTLE_STICK, false } };
static const RemoteDigitalRoute kTypeDigital[] = { { DigitalComBusID::PS4_CIRCLE, DigitalComBusID::HORN_BTN, false } };
static const RemoteMapTable     kTypeMap       = { "type", { kTypeAnalog, 1u }, { kTypeDigital, 1u } };

	/// The table of an instance: LY to the steering, inverted; circle to the key.
static const RemoteAnalogRoute  kInstAnalog[]  = { { AnalogComBusID::PS4_LY, AnalogComBusID::STEERING_STICK, true } };
static const RemoteDigitalRoute kInstDigital[] = { { DigitalComBusID::PS4_CIRCLE, DigitalComBusID::KEY_BTN, false } };
static const RemoteMapTable     kInstMap       = { "instance", { kInstAnalog, 1u }, { kInstDigital, 1u } };

	/// Refused: the same input written twice.
static const RemoteAnalogRoute  kBadAnalog[]   = {
	{ AnalogComBusID::PS4_LY, AnalogComBusID::THROTTLE_STICK, false },
	{ AnalogComBusID::PS4_RY, AnalogComBusID::THROTTLE_STICK, false },
};
static const RemoteMapTable     kBadMap        = { "bad", { kBadAnalog, 2u }, { nullptr, 0u } };


static constexpr uint32_t kPeriodMs = 20u;
static constexpr uint32_t kMaxAgeMs = 250u;
static_assert(remote_period_ok(kPeriodMs), "the period of the fake module is over the ceiling");

static RemoteModuleCfg   s_modCfg;
static RemoteModuleState s_modState;
static RemoteModule      s_module = { &s_modCfg, &s_modState };


	/** A fresh module, with the given tables, not started. */
static void freshModule( const RemoteMapTable* typeMap, const RemoteMapTable* instanceMap )
{
	s_backend  = {};
	s_reframes = 0u;
	s_modState = {};
	s_modCfg   = {
		.name        = "fake_ps4",
		.backend     = { nullptr, fakeSampleAge, fakeRefresh, &s_backend },
		.periodMs    = kPeriodMs,
		.maxAgeMs    = kMaxAgeMs,
		.reframer    = { s_reframeChains, static_cast<uint8_t>(std::size(s_reframeChains)) },
		.typeMap     = typeMap,
		.instanceMap = instanceMap,
		.inputs      = &kAllInputs,
	};
}


	/** Force the next poll to read. */
static void nextSample( void ) { s_modState.everRead = false; }



// =============================================================================
// MODULE ROWS
// =============================================================================

void test_m1_the_module_drives_through_the_base( void )
{
	freshModule(&kTypeMap, nullptr);
	TEST_ASSERT_TRUE(remote_module_begin(s_module));

	static const RemoteSourceDev devs[] = { { "fake_ps4", remote_module_poll, remote_module_apply, &s_module } };
	s_sources.devs  = devs;
	s_sources.count = 1u;

	s_backend.connected = true;
	s_backend.ly        = 40000u;
	s_backend.circle    = true;
	cycle();

	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(s_sources.watch.state));
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(40000u + kOffset, analog(AnalogComBusID::THROTTLE_STICK),
	                                 "the mapper must read the channel the reframer left");
	TEST_ASSERT_TRUE(digital(DigitalComBusID::HORN_BTN));
	TEST_ASSERT_FALSE(nodeLinkFail());

		// The controller goes away: safe values through the source manager
	s_backend.connected = false;
	nextSample();
	cycle();

	assertSafeValues();
	TEST_ASSERT_TRUE(nodeLinkFail());
}


void test_m2_the_table_of_the_instance_replaces_the_one_of_the_type( void )
{
	freshModule(&kTypeMap, &kInstMap);
	TEST_ASSERT_TRUE(remote_module_begin(s_module));
	TEST_ASSERT_EQUAL_STRING("instance", s_modState.map.name);

	s_backend.connected = true;
	s_backend.ly        = 20000u;
	s_backend.circle    = true;
	combus_set_digital(comBus, DigitalComBusID::KEY_BTN, false);

	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
	remote_module_apply(comBus, &s_module);

	TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(2u * CbusNeutral - (20000u + kOffset)),   // mirrored around the neutral
	                         analog(AnalogComBusID::STEERING_STICK));
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(1000u, analog(AnalogComBusID::THROTTLE_STICK),
	                                 "a row of the type must not survive: no fusion");
	TEST_ASSERT_TRUE(digital(DigitalComBusID::KEY_BTN));
	TEST_ASSERT_TRUE(digital(DigitalComBusID::HORN_BTN));   // untouched: still the value moveInputs() left
}


void test_m2b_an_inverted_stick_at_rest_stays_at_rest( void )
{
	RemoteMapRam ram = {};
	TEST_ASSERT_TRUE(remote_map_apply(ram, kInstMap, kAllInputs));   // LY to the steering, inverted

	combus_set_raw_analog(comBus, AnalogComBusID::PS4_LY, CbusNeutral);
	remote_map_route(ram, comBus);
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::STEERING_STICK)].safe,
	                                 analog(AnalogComBusID::STEERING_STICK),
	                                 "the neutral mirrored stays the neutral: the rest check of the start sees it");

	combus_set_raw_analog(comBus, AnalogComBusID::PS4_LY, 0u);        // the ends: mirrored around the neutral, bounded
	remote_map_route(ram, comBus);
	TEST_ASSERT_EQUAL_UINT16(2u * CbusNeutral, analog(AnalogComBusID::STEERING_STICK));
	combus_set_raw_analog(comBus, AnalogComBusID::PS4_LY, CbusMaxVal);
	remote_map_route(ram, comBus);
	TEST_ASSERT_EQUAL_UINT16(0u, analog(AnalogComBusID::STEERING_STICK));
}


void test_m3_a_refused_table_at_boot_refuses_the_source( void )
{
	freshModule(&kBadMap, nullptr);
	TEST_ASSERT_FALSE(remote_module_begin(s_module));

	s_backend.connected = true;
	TEST_ASSERT_FALSE(remote_module_poll(comBus, &s_module));
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(0u, s_backend.reads, "a refused source must not even be read");

		// No table at all is refused too
	freshModule(nullptr, nullptr);
	TEST_ASSERT_FALSE(remote_module_begin(s_module));
}


void test_m4_a_refused_table_at_the_door_leaves_the_previous_one( void )
{
	freshModule(&kTypeMap, nullptr);
	TEST_ASSERT_TRUE(remote_module_begin(s_module));

	TEST_ASSERT_FALSE(remote_module_map_apply(s_module, kBadMap));
	TEST_ASSERT_EQUAL_STRING("type", s_modState.map.name);
	TEST_ASSERT_EQUAL_UINT8(1u, s_modState.map.analogCount);
	TEST_ASSERT_TRUE(s_modState.mapReady);

	s_backend.connected = true;
	s_backend.ly        = 30000u;
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
	remote_module_apply(comBus, &s_module);
	TEST_ASSERT_EQUAL_UINT16(30000u + kOffset, analog(AnalogComBusID::THROTTLE_STICK));

		// A valid table through the door takes its place
	TEST_ASSERT_TRUE(remote_module_map_apply(s_module, kInstMap));
	TEST_ASSERT_EQUAL_STRING("instance", s_modState.map.name);
}


void test_m5_the_checks_of_a_table( void )
{
	RemoteMapRam ram = {};

		// A channel of the source read twice
	static const RemoteDigitalRoute twiceFrom[] = {
		{ DigitalComBusID::PS4_CIRCLE, DigitalComBusID::HORN_BTN, false },
		{ DigitalComBusID::PS4_CIRCLE, DigitalComBusID::KEY_BTN,  false },
	};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "twice_from", { nullptr, 0u }, { twiceFrom, 2u } }, kAllInputs));

		// An input written twice
	TEST_ASSERT_FALSE(remote_map_apply(ram, kBadMap, kAllInputs));

		// Rows announced, none given (review 05, BUG04): refused, never read
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "no_rows", { nullptr, 1u }, { nullptr, 0u } }, kAllInputs));
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "no_rows", { nullptr, 0u }, { nullptr, 1u } }, kAllInputs));

		// A channel that is not an input (an output of the machine)
	static const RemoteDigitalRoute notInput[] = {
		{ DigitalComBusID::PS4_CIRCLE, DigitalComBusID::NODE_LINK_FAIL, false },
	};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "not_input", { nullptr, 0u }, { notInput, 1u } }, kAllInputs));

		// A channel that is not on the bus
	static const RemoteAnalogRoute offBus[] = {
		{ static_cast<AnalogComBusID>(AnalogComBusID::CH_COUNT), AnalogComBusID::THROTTLE_STICK, false },
	};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "off_bus", { offBus, 1u }, { nullptr, 0u } }, kAllInputs));

		// Too long
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "too_long", { kTypeAnalog, kRemoteMapMaxAnalog + 1u }, { nullptr, 0u } },
	                                   kAllInputs));

	TEST_ASSERT_NULL_MESSAGE(ram.name, "a refused table must leave nothing in RAM");
	TEST_ASSERT_EQUAL_UINT8(0u, ram.analogCount);
	TEST_ASSERT_EQUAL_UINT8(0u, ram.digitalCount);

		// And a valid one passes
	TEST_ASSERT_TRUE(remote_map_apply(ram, kTypeMap, kAllInputs));
}


void test_m6_the_reframer_runs_for_a_source_alive_only( void )
{
	freshModule(&kTypeMap, nullptr);
	TEST_ASSERT_TRUE(remote_module_begin(s_module));

		// Not connected: read, but no reframing
	TEST_ASSERT_FALSE(remote_module_poll(comBus, &s_module));
	TEST_ASSERT_EQUAL_UINT16(1u, s_backend.reads);
	TEST_ASSERT_EQUAL_UINT16(0u, s_reframes);

		// Connected: one reframing per read
	s_backend.connected = true;
	nextSample();
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
	TEST_ASSERT_EQUAL_UINT16(1u, s_reframes);

		// Within the period: no read, no reframing, the reframed value stays
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
	TEST_ASSERT_EQUAL_UINT16(2u, s_backend.reads);
	TEST_ASSERT_EQUAL_UINT16(1u, s_reframes);
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral + kOffset, analog(AnalogComBusID::PS4_LY));
}


void test_m7_one_read_per_period( void )
{
	freshModule(&kTypeMap, nullptr);
	TEST_ASSERT_TRUE(remote_module_begin(s_module));
	s_backend.connected = true;

	remote_module_poll(comBus, &s_module);
	remote_module_poll(comBus, &s_module);
	remote_module_poll(comBus, &s_module);
	TEST_ASSERT_EQUAL_UINT16(1u, s_backend.reads);

	delay(kPeriodMs + 2u);
	remote_module_poll(comBus, &s_module);
	TEST_ASSERT_EQUAL_UINT16(2u, s_backend.reads);
}


void test_m8_the_table_of_the_type_for_the_ps4_passes_the_checks( void )
{
	RemoteMapRam ram = {};

	TEST_ASSERT_TRUE(remote_map_apply(ram, kPs4TypeMap, kAllInputs));
	TEST_ASSERT_EQUAL_UINT8(4u, ram.analogCount);
	TEST_ASSERT_EQUAL_UINT8(15u, ram.digitalCount);
	TEST_ASSERT_EQUAL_UINT8(1u, ram.modifierCount);   // CROSS, the lights
	TEST_ASSERT_NULL_MESSAGE(ps4_instance_map(), "no instance declares a table in this build");
}


void test_m9_the_scaling_of_the_ps4_axes( void )
{
	const uint32_t maxV = comBus.analogBusMaxVal;

		// A stick: 0 at one end, neutral at the centre, max at the other end
	TEST_ASSERT_EQUAL_UINT16(0u,          ps4_scale_axis(-127, kPs4Stick, maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(0,    kPs4Stick, maxV));
	TEST_ASSERT_EQUAL_UINT16(65535u,      ps4_scale_axis(127,  kPs4Stick, maxV));
	TEST_ASSERT_EQUAL_UINT16(0u,          ps4_scale_axis(-128, kPs4Stick, maxV));   // clamped

		// The noise of a stick at rest stays neutral, just beyond it moves (review 05, BUG05)
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(10,  kPs4Stick, maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(-10, kPs4Stick, maxV));
	TEST_ASSERT_TRUE(ps4_scale_axis(11,  kPs4Stick, maxV) > CbusNeutral);
	TEST_ASSERT_TRUE(ps4_scale_axis(-11, kPs4Stick, maxV) < CbusNeutral);

		// A trigger: neutral at rest and in the deadband, max fully pressed
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(0,   kPs4Trigger, maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(5,   kPs4Trigger, maxV));
	TEST_ASSERT_TRUE(ps4_scale_axis(6, kPs4Trigger, maxV) > CbusNeutral);
	TEST_ASSERT_EQUAL_UINT16(65535u,      ps4_scale_axis(255, kPs4Trigger, maxV));
}


void test_m9b_the_bus_does_not_depend_on_the_resolution_of_an_axis( void )
{
	const uint32_t maxV = comBus.analogBusMaxVal;

		// The same axes with 4, 8 and 12 bits: only the range of the controller changes
	const Ps4AxisScale trigger4  = {    0,   15, 0u, true  };
	const Ps4AxisScale trigger8  = {    0,  255, 0u, true  };
	const Ps4AxisScale trigger12 = {    0, 4095, 0u, true  };
	const Ps4AxisScale stick4    = {   -7,    7, 0u, false };
	const Ps4AxisScale stick8    = { -127,  127, 0u, false };
	const Ps4AxisScale stick12   = {-2047, 2047, 0u, false };

		// A trigger: neutral at rest, max fully pressed, whatever its resolution
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(0,    trigger4,  maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(0,    trigger8,  maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(0,    trigger12, maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusMaxVal,  ps4_scale_axis(15,   trigger4,  maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusMaxVal,  ps4_scale_axis(255,  trigger8,  maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusMaxVal,  ps4_scale_axis(4095, trigger12, maxV));

		// A stick: 0, neutral, max at its ends and its centre, whatever its resolution
	TEST_ASSERT_EQUAL_UINT16(0u,          ps4_scale_axis(-7,    stick4,  maxV));
	TEST_ASSERT_EQUAL_UINT16(0u,          ps4_scale_axis(-127,  stick8,  maxV));
	TEST_ASSERT_EQUAL_UINT16(0u,          ps4_scale_axis(-2047, stick12, maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(0,     stick4,  maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(0,     stick8,  maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, ps4_scale_axis(0,     stick12, maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusMaxVal,  ps4_scale_axis(7,     stick4,  maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusMaxVal,  ps4_scale_axis(127,   stick8,  maxV));
	TEST_ASSERT_EQUAL_UINT16(CbusMaxVal,  ps4_scale_axis(2047,  stick12, maxV));

		// The positive side of a stick and the whole travel of a trigger are the same
		// distance from the neutral: a stick and a trigger can stand in for each other
	TEST_ASSERT_EQUAL_UINT32(ps4_scale_axis(127, stick8, maxV) - CbusNeutral,
	                         ps4_scale_axis(255, trigger8, maxV) - CbusNeutral);
	TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(CbusMaxVal) - CbusNeutral,
	                         ps4_scale_axis(15, trigger4, maxV) - CbusNeutral);
}


void test_m10_the_cost_of_a_read_with_a_reframer( void )
{
		// Six chains of one cb_scale each: one per axis of a controller
	static const CbScaleCfg kScale = { .inMax = 65535u, .outMax = 60000u };
	static CbProc  procs[6] = {};
	static CbChain chains[6] = {};
	const AnalogComBusID axes[6] = {
		AnalogComBusID::PS4_LX, AnalogComBusID::PS4_LY, AnalogComBusID::PS4_RX,
		AnalogComBusID::PS4_RY, AnalogComBusID::PS4_L2, AnalogComBusID::PS4_R2,
	};

	for (uint8_t i = 0u; i < 6u; ++i) {
		procs[i].name       = "scale";
		procs[i].fn         = cb_scale_fn;
		procs[i].cfg        = &kScale;
		procs[i].state      = nullptr;
		chains[i].name      = "reframe";
		chains[i].inCh      = axes[i];
		chains[i].outCh     = axes[i];
		chains[i].procs     = &procs[i];
		chains[i].procCount = 1u;
	}

	freshModule(&kPs4TypeMap, nullptr);
	s_modCfg.reframer = { chains, 6u };
	TEST_ASSERT_TRUE(remote_module_begin(s_module));
	s_backend.connected = true;

		// A read with its reframing, then the mapper, averaged
	constexpr uint16_t kPasses = 1000u;
	const uint32_t     t0      = micros();

	for (uint16_t n = 0u; n < kPasses; ++n) {
		nextSample();
		remote_module_poll(comBus, &s_module);
		remote_module_apply(comBus, &s_module);
	}

	const uint32_t dt = micros() - t0;

	char msg[96];
	snprintf(msg, sizeof(msg), "read + reframer (6 chains) + mapper (12 rows): %lu us per pass (%u passes)",
	         (unsigned long)(dt / kPasses), (unsigned)kPasses);
	TEST_MESSAGE(msg);

	TEST_ASSERT_EQUAL_UINT16(kPasses, s_backend.reads);
}



void test_m11_a_silent_source_is_not_alive( void )
{
	freshModule(&kTypeMap, nullptr);
	TEST_ASSERT_TRUE(remote_module_begin(s_module));

	s_backend.connected = true;
	s_backend.ly        = 60000u;
	s_backend.circle    = true;

		// Up to the maximum age: alive
	s_backend.ageMs = kMaxAgeMs;
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
	TEST_ASSERT_EQUAL_UINT16(60000u + kOffset, analog(AnalogComBusID::PS4_LY));

		// Beyond, still "connected": not alive, the channels at their safe value, no reframing
	const uint16_t reframes = s_reframes;

	s_backend.ageMs = kMaxAgeMs + 1u;
	nextSample();
	TEST_ASSERT_FALSE_MESSAGE(remote_module_poll(comBus, &s_module), "a source that went silent still drives");
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, analog(AnalogComBusID::PS4_LY));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::PS4_CIRCLE));
	TEST_ASSERT_EQUAL_UINT16(reframes, s_reframes);

		// No sample at all: the largest age, whatever the maximum
	s_backend.connected = false;
	nextSample();
	TEST_ASSERT_FALSE(remote_module_poll(comBus, &s_module));

		// It speaks again
	s_backend.connected = true;
	s_backend.ageMs     = 0u;
	nextSample();
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
}


void test_m12_a_module_without_an_age_is_refused( void )
{
		// No maximum age
	freshModule(&kTypeMap, nullptr);
	s_modCfg.maxAgeMs   = 0u;
	s_backend.connected = true;
	TEST_ASSERT_FALSE_MESSAGE(remote_module_begin(s_module), "a module without a maximum age is accepted");
	TEST_ASSERT_FALSE(remote_module_poll(comBus, &s_module));
	TEST_ASSERT_FALSE_MESSAGE(remote_module_map_apply(s_module, kInstMap), "the door of the mapper brings it back");
	TEST_ASSERT_FALSE(remote_module_poll(comBus, &s_module));

		// A maximum age that accepts "no sample"
	freshModule(&kTypeMap, nullptr);
	s_modCfg.maxAgeMs = kRemoteNoSample;
	TEST_ASSERT_FALSE(remote_module_begin(s_module));

		// No age
	freshModule(&kTypeMap, nullptr);
	s_modCfg.backend.sampleAgeMs = nullptr;
	TEST_ASSERT_FALSE(remote_module_begin(s_module));
	TEST_ASSERT_FALSE(remote_module_map_apply(s_module, kInstMap));

		// No read
	freshModule(&kTypeMap, nullptr);
	s_modCfg.backend.refresh = nullptr;
	TEST_ASSERT_FALSE(remote_module_begin(s_module));
}


	/** One report of the controller: the stick fully up or at rest, the triangle pressed or not. */
static void ps4Report( int8_t ly, bool triangle )
{
	ps4_t       report = {};
	ps4_event_t event  = {};

	report.analog.stick.ly = static_cast<int8_t>(-ly);   // the library gives the Y axes back inverted
	report.button.triangle = triangle;
	ps4PacketEvent(report, event);
}


void test_m13_the_ps4_never_drives_with_old_values( void )
{
	static char address[] = "02:00:00:00:00:01";

	freshModule(&kPs4TypeMap, nullptr);
	s_modCfg.backend  = { ps4_backend_begin, ps4_backend_sample_age_ms, ps4_backend_refresh, address };
	s_modCfg.reframer = { nullptr, 0u };
	TEST_ASSERT_TRUE(remote_module_begin(s_module));

		// Never connected
	TEST_ASSERT_FALSE(remote_module_poll(comBus, &s_module));

		// First report: connected, but not readable yet; then reports
	ps4Report(127, true);
	TEST_ASSERT_TRUE_MESSAGE(PS4.isConnected(), "the library is not fed: the test cannot bite");
	nextSample();
	TEST_ASSERT_FALSE_MESSAGE(remote_module_poll(comBus, &s_module), "alive before the first readable report");
	ps4Report(127, true);
	nextSample();
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
	TEST_ASSERT_EQUAL_UINT16(65535u, analog(AnalogComBusID::PS4_LY));
	TEST_ASSERT_TRUE(digital(DigitalComBusID::PS4_TRIANGLE));

		// Silence, the library still says connected
	delay(kMaxAgeMs + 20u);
	TEST_ASSERT_TRUE(PS4.isConnected());
	nextSample();
	TEST_ASSERT_FALSE_MESSAGE(remote_module_poll(comBus, &s_module), "the silence is not seen");
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, analog(AnalogComBusID::PS4_LY));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::PS4_TRIANGLE));

		// It speaks again
	ps4Report(127, true);
	nextSample();
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));

		// A maximum age far over the 250 ms the library waits at a connection: the age alone would let the old
		// values through
	s_modCfg.maxAgeMs = 5000u;

		// Disconnected, then back with everything released: the old values never reach the bus
	ps4ConnectEvent(0u);
	nextSample();
	TEST_ASSERT_FALSE(remote_module_poll(comBus, &s_module));
	ps4Report(0, false);
	TEST_ASSERT_TRUE(PS4.isConnected());
	nextSample();
	TEST_ASSERT_FALSE_MESSAGE(remote_module_poll(comBus, &s_module), "alive with the values of before the loss");
	TEST_ASSERT_FALSE(digital(DigitalComBusID::PS4_TRIANGLE));
	ps4Report(0, false);
	nextSample();
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
	TEST_ASSERT_EQUAL_UINT16(CbusNeutral, analog(AnalogComBusID::PS4_LY));

		// Lost and back between two reads: the loss was not seen here, the old report is forgotten all the same
	ps4Report(127, true);
	ps4ConnectEvent(0u);
	ps4Report(0, false);
	nextSample();
	TEST_ASSERT_FALSE_MESSAGE(remote_module_poll(comBus, &s_module), "a report of before an unseen loss counts");
}



	/** m14: a sample over the maximum age never drives, even within the period of the read. */
void test_m14_the_maximum_age_holds_on_every_cycle( void )
{
	freshModule(&kTypeMap, nullptr);
	s_modCfg.periodMs = 1000u;                            // one read a second, the age bound at 250 ms
	TEST_ASSERT_TRUE(remote_module_begin(s_module));

	s_backend.connected = true;
	s_backend.ageMs     = 0u;
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));

	s_backend.ageMs = kMaxAgeMs + 50u;                    // silent since: within the same period
	TEST_ASSERT_FALSE_MESSAGE(remote_module_poll(comBus, &s_module), "a sample over the maximum age drove within the period");
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(1u, s_backend.reads, "the read is no longer once per period");

	s_backend.ageMs = 0u;                                 // fresh again
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));
}


	/** m15: a module whose age goes missing, then put through the door: refused, it no longer drives. */
void test_m15_a_module_without_an_age_at_the_door_is_refused( void )
{
	freshModule(&kTypeMap, nullptr);
	TEST_ASSERT_TRUE(remote_module_begin(s_module));
	s_backend.connected = true;
	TEST_ASSERT_TRUE(remote_module_poll(comBus, &s_module));

	s_modCfg.backend.sampleAgeMs = nullptr;               // the configuration broken while running
	TEST_ASSERT_FALSE(remote_module_map_apply(s_module, kTypeMap));
	TEST_ASSERT_FALSE_MESSAGE(remote_module_poll(comBus, &s_module), "a module without an age kept driving");
	nextSample();
	TEST_ASSERT_FALSE(remote_module_poll(comBus, &s_module));
}


	/** Row 16: a list with a count but no array: never at rest, and nothing read through it. */
void test_row16_a_list_without_its_array( void )
{
	setUp();
	s_sources.rest = { { nullptr, 1u }, { nullptr, 0u } };
	s_a.throttle   = CbusNeutral;
	s_a.horn       = false;
	s_a.alive      = true;
	cyclesFor(kRemoteRestHoldMs * 2u);
	TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(state()),
	                          "a rest list without its array let the source drive");
	TEST_ASSERT_FALSE(inputsSafeInit());
	TEST_ASSERT_TRUE(nodeLinkFail());

	s_sources.inputs = { { nullptr, 2u }, { nullptr, 2u } };   // the inputs too: nothing to take back
	s_a.alive = false;
	cycle();
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::NONE), static_cast<int>(state()));

		// A valid rest list, the inputs without their array: no source is run, nothing reaches the bus
	restOnThrottleAndHorn();
	combus_set_raw_analog(comBus, AnalogComBusID::THROTTLE_STICK, CbusNeutral);
	s_a.throttle = 60000u;
	s_a.applies  = 0u;
	s_a.alive    = true;
	cycle();
	TEST_ASSERT_EQUAL_UINT16_MESSAGE(CbusNeutral, analog(AnalogComBusID::THROTTLE_STICK),
	                                 "a value reached the bus through a list of inputs without its array");
	TEST_ASSERT_EQUAL_UINT16(0u, s_a.applies);
	TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::NONE), static_cast<int>(state()));
	TEST_ASSERT_TRUE(nodeLinkFail());
}


// =============================================================================
// THE COMMAND MATRIX
// =============================================================================

	/// Two modifiers: CROSS (Mod1, the lights), SQUARE (Mod2, the cruise tapped alone).
static const RemoteModifier kMatrixMods[] = {
	{ DigitalComBusID::PS4_CROSS,  DigitalComBusID::LIGHT_SWITCH_BTN },
	{ DigitalComBusID::PS4_SQUARE, DigitalComBusID::CRUISE_TOGGLE_BTN },
};

	/// UP on two layers, RIGHT on three: none, CROSS, CROSS + SQUARE.
static const RemoteDigitalRoute kMatrixRows[] = {
	{ DigitalComBusID::PS4_UP,    DigitalComBusID::CRUISE_UP_BTN,   false },
	{ DigitalComBusID::PS4_UP,    DigitalComBusID::LIGHT_UP_BTN,    false, kRemoteMod1 },
	{ DigitalComBusID::PS4_RIGHT, DigitalComBusID::GEAR_UP_BTN,     false },
	{ DigitalComBusID::PS4_RIGHT, DigitalComBusID::BEACON_BTN,      false, kRemoteMod1 },
	{ DigitalComBusID::PS4_RIGHT, DigitalComBusID::WORK_LIGHTS_BTN, false, kRemoteMod1 | kRemoteMod2 },
};

static const RemoteMapTable kMatrixMap = {
	.name      = "matrix",
	.analog    = { nullptr, 0u },
	.digital   = { kMatrixRows, static_cast<uint8_t>(std::size(kMatrixRows)) },
	.modifiers = { kMatrixMods, static_cast<uint8_t>(std::size(kMatrixMods)) },
};


	/** A button of the source, pressed or released. */
static void btn( DigitalComBusID id, bool pressed ) { combus_set_digital(comBus, id, pressed); }


	/** A fresh matrix: the table in place, every button of the source released, one routing. */
static void freshMatrix( RemoteMapRam& ram )
{
	btn(DigitalComBusID::PS4_UP, false);
	btn(DigitalComBusID::PS4_RIGHT, false);
	btn(DigitalComBusID::PS4_CROSS, false);
	btn(DigitalComBusID::PS4_SQUARE, false);
	TEST_ASSERT_TRUE(remote_map_apply(ram, kMatrixMap, kAllInputs));
	remote_map_route(ram, comBus);
}


	/** mx1: a button alone writes its row without modifiers, with CROSS held the row of CROSS. */
void test_mx1_the_modifiers_held_pick_the_layer( void )
{
	RemoteMapRam ram = {};
	freshMatrix(ram);

		// UP alone: the speed
	btn(DigitalComBusID::PS4_UP, true);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE(digital(DigitalComBusID::CRUISE_UP_BTN));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::LIGHT_UP_BTN));
	btn(DigitalComBusID::PS4_UP, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE(digital(DigitalComBusID::CRUISE_UP_BTN));

		// CROSS held, then UP: the lights
	btn(DigitalComBusID::PS4_CROSS, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_UP, true);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE(digital(DigitalComBusID::LIGHT_UP_BTN));
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::CRUISE_UP_BTN), "the layer without modifiers fired too");

		// CROSS released before UP: the row picked at the press stays until UP is released
	btn(DigitalComBusID::PS4_CROSS, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE_MESSAGE(digital(DigitalComBusID::LIGHT_UP_BTN), "the layer changed under a button held");
	TEST_ASSERT_FALSE(digital(DigitalComBusID::CRUISE_UP_BTN));
	btn(DigitalComBusID::PS4_UP, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE(digital(DigitalComBusID::LIGHT_UP_BTN));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::CRUISE_UP_BTN));

		// UP held first, then CROSS: still the speed, CROSS does not take a button already held
	btn(DigitalComBusID::PS4_UP, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_CROSS, true);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE(digital(DigitalComBusID::CRUISE_UP_BTN));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::LIGHT_UP_BTN));

		// CROSS released: it changed no button, it was tapped alone (owner, 2026-12-27)
	btn(DigitalComBusID::PS4_CROSS, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE_MESSAGE(digital(DigitalComBusID::LIGHT_SWITCH_BTN), "CROSS pressed over a button already held gave no pulse");
	TEST_ASSERT_TRUE(digital(DigitalComBusID::CRUISE_UP_BTN));
}


	/** mx2: the mask must be exactly the modifiers held. */
void test_mx2_the_mask_is_exact( void )
{
	RemoteMapRam ram = {};
	freshMatrix(ram);

		// CROSS + SQUARE, then RIGHT: only the row of both
	btn(DigitalComBusID::PS4_CROSS, true);
	btn(DigitalComBusID::PS4_SQUARE, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_RIGHT, true);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE(digital(DigitalComBusID::WORK_LIGHTS_BTN));
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::BEACON_BTN), "a row of CROSS alone fired with CROSS + SQUARE");
	TEST_ASSERT_FALSE(digital(DigitalComBusID::GEAR_UP_BTN));
	btn(DigitalComBusID::PS4_RIGHT, false);
	remote_map_route(ram, comBus);

		// SQUARE alone, then RIGHT: no row has SQUARE alone, nothing fires
	btn(DigitalComBusID::PS4_CROSS, false);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_RIGHT, true);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE(digital(DigitalComBusID::WORK_LIGHTS_BTN));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::BEACON_BTN));
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::GEAR_UP_BTN), "a row without modifiers fired with SQUARE held");
	btn(DigitalComBusID::PS4_RIGHT, false);
	btn(DigitalComBusID::PS4_SQUARE, false);
	remote_map_route(ram, comBus);

		// CROSS alone, then RIGHT: the beacon
	btn(DigitalComBusID::PS4_CROSS, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_RIGHT, true);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE(digital(DigitalComBusID::BEACON_BTN));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::WORK_LIGHTS_BTN));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::GEAR_UP_BTN));
}


	/** mx3: a modifier tapped alone gives one pulse of kRemoteTapPulseMs on its tap input. */
void test_mx3_a_modifier_tapped_alone_gives_a_pulse( void )
{
	RemoteMapRam ram = {};
	freshMatrix(ram);

		// Held: nothing yet, the tap is at the release
	btn(DigitalComBusID::PS4_CROSS, true);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE(digital(DigitalComBusID::LIGHT_SWITCH_BTN));

		// Released: the pulse, held for its length, then off
	btn(DigitalComBusID::PS4_CROSS, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE_MESSAGE(digital(DigitalComBusID::LIGHT_SWITCH_BTN), "no pulse for a modifier tapped alone");
	delay(kRemoteTapPulseMs / 2u);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE_MESSAGE(digital(DigitalComBusID::LIGHT_SWITCH_BTN), "the pulse ended too soon");
	delay(kRemoteTapPulseMs / 2u + 5u);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::LIGHT_SWITCH_BTN), "the pulse did not end");
	TEST_ASSERT_FALSE(digital(DigitalComBusID::CRUISE_TOGGLE_BTN));   // the other modifier: untouched
}


	/** mx4: a modifier used with another button gives no pulse, whatever the order of the presses. */
void test_mx4_a_modifier_used_gives_no_pulse( void )
{
	RemoteMapRam ram = {};
	freshMatrix(ram);

		// CROSS, then UP, CROSS released first
	btn(DigitalComBusID::PS4_CROSS, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_UP, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_CROSS, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::LIGHT_SWITCH_BTN), "a pulse for a modifier used");
	btn(DigitalComBusID::PS4_UP, false);
	remote_map_route(ram, comBus);

		// CROSS and UP in the same routing: the layer of CROSS, and no pulse
	btn(DigitalComBusID::PS4_CROSS, true);
	btn(DigitalComBusID::PS4_UP, true);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE(digital(DigitalComBusID::LIGHT_UP_BTN));
	btn(DigitalComBusID::PS4_UP, false);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_CROSS, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::LIGHT_SWITCH_BTN), "a pulse for a modifier pressed with its row");

		// SQUARE, then RIGHT with no row for SQUARE alone: a button pressed all the same, no pulse
	btn(DigitalComBusID::PS4_SQUARE, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_RIGHT, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_RIGHT, false);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_SQUARE, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE_MESSAGE(digital(DigitalComBusID::CRUISE_TOGGLE_BTN), "a pulse for a modifier pressed with a button");

		// CROSS and SQUARE together, nothing else: neither is alone
	btn(DigitalComBusID::PS4_CROSS, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_SQUARE, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_CROSS, false);
	btn(DigitalComBusID::PS4_SQUARE, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_FALSE(digital(DigitalComBusID::LIGHT_SWITCH_BTN));
	TEST_ASSERT_FALSE(digital(DigitalComBusID::CRUISE_TOGGLE_BTN));

		// And alone again: the pulse comes back
	btn(DigitalComBusID::PS4_CROSS, true);
	remote_map_route(ram, comBus);
	btn(DigitalComBusID::PS4_CROSS, false);
	remote_map_route(ram, comBus);
	TEST_ASSERT_TRUE(digital(DigitalComBusID::LIGHT_SWITCH_BTN));
}


	/** mx5: the checks of the modifiers; a refused table leaves nothing in RAM. */
void test_mx5_the_checks_of_the_modifiers( void )
{
	RemoteMapRam ram = {};

		// A row names a modifier the table does not declare
	static const RemoteDigitalRoute undeclared[] = {
		{ DigitalComBusID::PS4_UP, DigitalComBusID::LIGHT_UP_BTN, false, kRemoteMod2 },
	};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "undeclared", { nullptr, 0u }, { undeclared, 1u }, { kMatrixMods, 1u } },
	                                   kAllInputs));

		// The same button with the same modifiers, twice
	static const RemoteDigitalRoute sameLayer[] = {
		{ DigitalComBusID::PS4_UP, DigitalComBusID::LIGHT_UP_BTN,   false, kRemoteMod1 },
		{ DigitalComBusID::PS4_UP, DigitalComBusID::LIGHT_DOWN_BTN, false, kRemoteMod1 },
	};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "same_layer", { nullptr, 0u }, { sameLayer, 2u }, { kMatrixMods, 1u } },
	                                   kAllInputs));

		// The same input on two layers
	static const RemoteDigitalRoute sameInput[] = {
		{ DigitalComBusID::PS4_UP,   DigitalComBusID::LIGHT_UP_BTN, false },
		{ DigitalComBusID::PS4_DOWN, DigitalComBusID::LIGHT_UP_BTN, false, kRemoteMod1 },
	};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "same_input", { nullptr, 0u }, { sameInput, 2u }, { kMatrixMods, 1u } },
	                                   kAllInputs));

		// A modifier with a row of its own
	static const RemoteDigitalRoute modRow[] = {
		{ DigitalComBusID::PS4_CROSS, DigitalComBusID::HORN_BTN, false },
	};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "mod_row", { nullptr, 0u }, { modRow, 1u }, { kMatrixMods, 1u } },
	                                   kAllInputs));

		// A row writes the tap input of a modifier
	static const RemoteDigitalRoute tapRow[] = {
		{ DigitalComBusID::PS4_CIRCLE, DigitalComBusID::LIGHT_SWITCH_BTN, false },
	};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "tap_row", { nullptr, 0u }, { tapRow, 1u }, { kMatrixMods, 1u } },
	                                   kAllInputs));

		// A modifier off the bus, a tap input that is not an input, two modifiers sharing a button or a tap
	static const RemoteModifier offBus[]   = { { static_cast<DigitalComBusID>(DigitalComBusID::CH_COUNT),
	                                             DigitalComBusID::LIGHT_SWITCH_BTN } };
	static const RemoteModifier notInput[] = { { DigitalComBusID::PS4_CROSS, DigitalComBusID::NODE_LINK_FAIL } };
	static const RemoteModifier sameBtn[]  = { { DigitalComBusID::PS4_CROSS, DigitalComBusID::LIGHT_SWITCH_BTN },
	                                           { DigitalComBusID::PS4_CROSS, DigitalComBusID::CRUISE_TOGGLE_BTN } };
	static const RemoteModifier sameTap[]  = { { DigitalComBusID::PS4_CROSS,  DigitalComBusID::LIGHT_SWITCH_BTN },
	                                           { DigitalComBusID::PS4_SQUARE, DigitalComBusID::LIGHT_SWITCH_BTN } };
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "mod_off_bus", { nullptr, 0u }, { nullptr, 0u }, { offBus, 1u } }, kAllInputs));
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "mod_not_input", { nullptr, 0u }, { nullptr, 0u }, { notInput, 1u } }, kAllInputs));
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "mod_same_btn", { nullptr, 0u }, { nullptr, 0u }, { sameBtn, 2u } }, kAllInputs));
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "mod_same_tap", { nullptr, 0u }, { nullptr, 0u }, { sameTap, 2u } }, kAllInputs));

		// Too many (five valid ones, one more than the RAM holds), or announced and not given
	static const RemoteModifier tooMany[] = {
		{ DigitalComBusID::PS4_CROSS,    DigitalComBusID::LIGHT_SWITCH_BTN },
		{ DigitalComBusID::PS4_SQUARE,   DigitalComBusID::CRUISE_TOGGLE_BTN },
		{ DigitalComBusID::PS4_CIRCLE,   DigitalComBusID::HORN_BTN },
		{ DigitalComBusID::PS4_TRIANGLE, DigitalComBusID::KEY_BTN },
		{ DigitalComBusID::PS4_OPTIONS,  DigitalComBusID::DIRECT_DRIVE_BTN },
	};
	static_assert(std::size(tooMany) == kRemoteMapMaxModifiers + 1u, "one modifier more than the RAM holds");
	TEST_ASSERT_TRUE(remote_map_apply(ram, { "mod_four", { nullptr, 0u }, { nullptr, 0u },
	                                         { tooMany, kRemoteMapMaxModifiers } }, kAllInputs));   // four: they pass
	ram = {};
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "mod_too_many", { nullptr, 0u }, { nullptr, 0u },
	                                          { tooMany, kRemoteMapMaxModifiers + 1u } }, kAllInputs));
	TEST_ASSERT_FALSE(remote_map_apply(ram, { "mod_no_rows", { nullptr, 0u }, { nullptr, 0u }, { nullptr, 1u } }, kAllInputs));

	TEST_ASSERT_NULL_MESSAGE(ram.name, "a refused table must leave nothing in RAM");
	TEST_ASSERT_EQUAL_UINT8(0u, ram.modifierCount);

		// And the matrix passes
	TEST_ASSERT_TRUE(remote_map_apply(ram, kMatrixMap, kAllInputs));
	TEST_ASSERT_EQUAL_UINT8(2u, ram.modifierCount);
}



// =============================================================================
// RUNNER
// =============================================================================

void setup()
{
	delay(2000u);
	UNITY_BEGIN();

	RUN_TEST(test_row1_one_source_alive_drives_the_inputs);
	RUN_TEST(test_row2_the_source_alive_drives_whatever_its_rank);
	RUN_TEST(test_row3_loss_sends_the_inputs_back_to_their_safe_value);
	RUN_TEST(test_row4_two_sources_alive_block_the_driving);
	RUN_TEST(test_row5_return_the_source_drives_again);
	RUN_TEST(test_row5b_one_of_two_leaves_the_other_drives);
	RUN_TEST(test_row5c_a_new_driver_starts_from_the_safe_values);
	RUN_TEST(test_row6_no_source_declared_is_a_loss);
	RUN_TEST(test_row6b_too_many_sources_is_a_loss);
	RUN_TEST(test_row7_a_lost_link_to_another_node_counts);
	RUN_TEST(test_row8_a_source_back_with_a_command_held_waits);
	RUN_TEST(test_the_inputs_that_hold_a_start_are_counted);
	RUN_TEST(test_row9_at_rest_at_the_same_time);
	RUN_TEST(test_row10_a_break_in_the_rest_starts_the_hold_again);
	RUN_TEST(test_row11_an_exempt_input_may_be_held);
	RUN_TEST(test_row12_each_way_to_become_the_driver_waits);
	RUN_TEST(test_row13_nothing_to_find_at_rest_drives_at_once);
	RUN_TEST(test_auto_key_a_take_over_turns_the_key_once_with_a_short_pulse);
	RUN_TEST(test_auto_key_waits_for_the_inputs_at_rest);
	RUN_TEST(test_auto_key_turns_the_key_again_when_the_source_comes_back);
	RUN_TEST(test_auto_key_is_never_turned_for_a_source_with_its_key_button);
	RUN_TEST(test_auto_key_is_never_turned_on_a_board_without_a_key_input);
	RUN_TEST(test_auto_key_a_lost_source_stops_the_pulse);
	RUN_TEST(test_auto_key_leaves_the_key_button_of_the_source_alone_out_of_the_pulse);
	RUN_TEST(test_row14_the_fact_follows_the_inputs);
	RUN_TEST(test_row15_an_exempt_input_does_not_count);

	RUN_TEST(test_m1_the_module_drives_through_the_base);
	RUN_TEST(test_m2_the_table_of_the_instance_replaces_the_one_of_the_type);
	RUN_TEST(test_m2b_an_inverted_stick_at_rest_stays_at_rest);
	RUN_TEST(test_m3_a_refused_table_at_boot_refuses_the_source);
	RUN_TEST(test_m4_a_refused_table_at_the_door_leaves_the_previous_one);
	RUN_TEST(test_m5_the_checks_of_a_table);
	RUN_TEST(test_m6_the_reframer_runs_for_a_source_alive_only);
	RUN_TEST(test_m7_one_read_per_period);
	RUN_TEST(test_m8_the_table_of_the_type_for_the_ps4_passes_the_checks);
	RUN_TEST(test_m9_the_scaling_of_the_ps4_axes);
	RUN_TEST(test_m9b_the_bus_does_not_depend_on_the_resolution_of_an_axis);
	RUN_TEST(test_m10_the_cost_of_a_read_with_a_reframer);
	RUN_TEST(test_m11_a_silent_source_is_not_alive);
	RUN_TEST(test_m12_a_module_without_an_age_is_refused);
	RUN_TEST(test_m13_the_ps4_never_drives_with_old_values);
	RUN_TEST(test_m14_the_maximum_age_holds_on_every_cycle);
	RUN_TEST(test_m15_a_module_without_an_age_at_the_door_is_refused);
	RUN_TEST(test_row16_a_list_without_its_array);

	RUN_TEST(test_mx1_the_modifiers_held_pick_the_layer);
	RUN_TEST(test_mx2_the_mask_is_exact);
	RUN_TEST(test_mx3_a_modifier_tapped_alone_gives_a_pulse);
	RUN_TEST(test_mx4_a_modifier_used_gives_no_pulse);
	RUN_TEST(test_mx5_the_checks_of_the_modifiers);

	UNITY_END();
}

void loop() {}

// EOF test_remote_source.cpp
