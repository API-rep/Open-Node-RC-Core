/******************************************************************************
 * @file  light_render.cpp
 * @brief The render of the lights: the table of the lamps of a board, turned into a level per lamp.
 *
 * @details The behaviour is in light_render.h.
 *****************************************************************************/

#if defined(HAS_LIGHT_MODULE)

#include "light_render.h"
#include "light_levels.h"   // light_level_lit(), light_level_parked()

#include <core/system/combus/combus_access.h>        // combus_get_analog(), combus_get_digital(), combus_set_analog()
#include <combus_opt.h>                               // combus::opt: the channels of the norm the type may lack (generated)
#include <core/system/combus/combus_res.h>           // CbusMaxVal
#include <core/system/combus/processors/cb_time.h>  // cb_now_ms()

#include <new>                                       // std::nothrow



// =============================================================================
// 1. STATE
// =============================================================================

	/// The level of one lamp, and its effect under way.
struct LampState {
	int32_t  out;          ///< the level written last, 0..CbusMaxVal
	bool     xenon;        ///< a xenon start under way
	uint32_t xenonMs;      ///< its start
};

	/// An external beacon: the state it is assumed in, its pulse under way.
struct BeaconState {
	uint8_t  at;           ///< the state assumed: 0 off, 1..modes
	uint8_t  syncLeft;     ///< the pulses of the boot still to send
	bool     high;         ///< a pulse under way: its output at the top
	bool     timed;        ///< the hour of its last step is known
	uint32_t lastMs;       ///< the hour of its last step
};

	/// The table given at boot; nullptr: nothing to render.
static const LightCfg* s_board = nullptr;

	/// The states of the lamps and of the beacons, allocated at boot to the size of the table.
	/// A table checked again keeps them, grown only when it is bigger: no allocation in the run.
static LampState*   s_lamp      = nullptr;
static uint8_t      s_lampCap   = 0u;
static BeaconState* s_beacon    = nullptr;
static uint8_t      s_beaconCap = 0u;

	/// The hour of the previous loop: the length of a ramp step.
static uint32_t s_lastMs  = 0u;
static bool     s_started = false;

	/// The health of the module, published on LIGHT_FAULT: a table refused at boot.
static bool s_fault = false;



// =============================================================================
// 2. HELPERS
// =============================================================================

	/// A percent of the full scale, in the units of the bus.
static int32_t ofScale(uint32_t percent)
{
	return static_cast<int32_t>(static_cast<int64_t>(CbusMaxVal) * percent / 100);
}


/**
 * @brief Which roles are on, at this loop.
 *
 * @details The channels of the norm are read through combus::opt: a type that lacks one (a
 *   submarine has no beacon) leaves its role off.  LIGHT_OFF is read directly: it is the contract
 *   of the module (the pack light_core), its absence is an error at the build.
 *
 * @param bus  The commands, the brake, the direction, the run level.
 * @param on   Out: one flag per role.
 */

static void rolesOn(const ComBus& bus, bool on[])
{
	const int32_t level  = combus_get_analog(bus, AnalogComBusID::RUNLEVEL);
	const bool    drive  = light_level_lit(level);
	const bool    parked = light_level_parked(level);

	for (uint8_t r = 0u; r < static_cast<uint8_t>(LightRole::COUNT); ++r) { on[r] = false; }

		// Check: everything off outside the drive and IDLE, and when the module is turned off
	if (!drive && !parked) { return; }
	if (combus_get_digital(bus, DigitalComBusID::LIGHT_OFF)) { return; }

		// 1. The commands of the norm
	on[static_cast<uint8_t>(LightRole::POSITION)]        = combus_get_digital(bus, combus::opt::LIGHTS_BUS);
	on[static_cast<uint8_t>(LightRole::LOW_BEAM)]        = combus_get_digital(bus, combus::opt::LOW_BEAM_BUS);
	on[static_cast<uint8_t>(LightRole::HIGH_BEAM)]       = combus_get_digital(bus, combus::opt::HIGH_BEAM_BUS);
	on[static_cast<uint8_t>(LightRole::INDICATOR_LEFT)]  = combus_get_digital(bus, combus::opt::INDICATOR_LEFT_BUS);
	on[static_cast<uint8_t>(LightRole::INDICATOR_RIGHT)] = combus_get_digital(bus, combus::opt::INDICATOR_RIGHT_BUS);
	on[static_cast<uint8_t>(LightRole::FOG_REAR)]        = combus_get_digital(bus, combus::opt::FOG_REAR_BUS);
	on[static_cast<uint8_t>(LightRole::BEACON)]          = combus_get_digital(bus, combus::opt::BEACON_BUS);
	on[static_cast<uint8_t>(LightRole::WORK)]            = combus_get_digital(bus, combus::opt::WORK_LIGHTS_BUS);
	on[static_cast<uint8_t>(LightRole::CAB)]             = combus_get_digital(bus, combus::opt::CAB_LIGHT_BUS);

		// Check: the stop and the reverse in the levels of the drive only
	if (!drive) { return; }

		// 2. The drive
	const int32_t brakeOn = static_cast<int32_t>(static_cast<int64_t>(CbusMaxVal) * s_board->brakeOnPermil / 1000);

	on[static_cast<uint8_t>(LightRole::STOP)]    = combus_get_analog(bus, combus::opt::BRAKE_BUS) > brakeOn;
	on[static_cast<uint8_t>(LightRole::REVERSE)] = combus_get_analog(bus, combus::opt::DIRECTION_BUS) < 0;
}


/**
 * @brief The level a lamp asks: the strongest of its roles that are on.
 *
 * @param dev  The lamp.
 * @param on   The roles that are on.
 * @return Its level, 0..CbusMaxVal.
 */

static int32_t targetOf(const LightDev& dev, const bool on[])
{
	uint8_t best = 0u;

	for (uint8_t i = 0u; i < dev.roleCount; ++i) {
		const LightRoleLevel& rl = dev.roles[i];

		if (on[static_cast<uint8_t>(rl.role)] && rl.percent > best) { best = rl.percent; }
	}
	return ofScale(best);
}


	/// The lamp serves an indicator: it never fades.
static bool servesIndicator(const LightDev& dev)
{
	for (uint8_t i = 0u; i < dev.roleCount; ++i) {
		if (dev.roles[i].role == LightRole::INDICATOR_LEFT || dev.roles[i].role == LightRole::INDICATOR_RIGHT) { return true; }
	}
	return false;
}


/**
 * @brief A ramp step: the level moves towards the target, the full scale in `fadeMs`.
 *
 * @param from    The level now.
 * @param to      The target.
 * @param fadeMs  The length of the full scale; 0: at once.
 * @param dt      The time since the previous loop.
 * @return The new level.
 */

static int32_t ramp(int32_t from, int32_t to, uint16_t fadeMs, uint32_t dt)
{
		// Check
	if (fadeMs == 0u) { return to; }

	const int64_t step = static_cast<int64_t>(CbusMaxVal) * dt / fadeMs;

	if (to > from) { return (static_cast<int64_t>(to) - from <= step) ? to : static_cast<int32_t>(from + step); }
	if (to < from) { return (static_cast<int64_t>(from) - to <= step) ? to : static_cast<int32_t>(from - step); }
	return to;
}


/**
 * @brief The xenon start, under way: the flash, then the rise with its flicker.
 *
 * @param st      The lamp: its start.
 * @param target  The level asked.
 * @param now     The hour.
 * @return The level, or -1 once the start is over.
 */

static int32_t xenonStart(const LampState& st, int32_t target, uint32_t now)
{
	const uint32_t elapsed = now - st.xenonMs;

		// 1. The flash
	if (elapsed < kLightXenonFlashMs) { return ofScale(100u); }

		// Check: over
	const uint32_t rising = elapsed - kLightXenonFlashMs;

	if (rising >= kLightXenonRiseMs) { return -1; }

		// 2. The rise, from 30 % (or the target, below it)
	const int32_t from  = (target < ofScale(kLightXenonFromPct)) ? target : ofScale(kLightXenonFromPct);
	int32_t       level = from + static_cast<int32_t>(static_cast<int64_t>(target - from) * rising / kLightXenonRiseMs);

		// 3. The flicker: a dip every third step
	if ((rising / kLightXenonFlickMs) % 3u == 0u) {
		level -= ofScale(kLightXenonFlickPct);
		if (level < 0) { level = 0; }
	}
	return level;
}


/**
 * @brief One lamp: its target, through its effect.
 *
 * @param dev     The lamp.
 * @param st      Its level, its effect under way.
 * @param target  The level it asks.
 * @param now     The hour.
 * @param dt      The time since the previous loop.
 */

static void renderLamp(const LightDev& dev, LampState& st, int32_t target, uint32_t now, uint32_t dt)
{
	const LightEffect effect = servesIndicator(dev) ? LightEffect::NONE : dev.effect;

		// 1. No effect
	if (effect == LightEffect::NONE) {
		st.out   = target;
		st.xenon = false;
		return;
	}

		// 2. The xenon: a start from off
	if (effect == LightEffect::XENON) {
		if (target == 0)                   { st.xenon = false; }
		else if (!st.xenon && st.out == 0) { st.xenon = true; st.xenonMs = now; }

		if (st.xenon) {
			const int32_t level = xenonStart(st, target, now);

			if (level >= 0) { st.out = level; return; }

			st.xenon = false;
			st.out   = target;
			return;
		}
	}

		// 3. The fade (and the xenon, off and between two levels)
	st.out = ramp(st.out, target, dev.fadeMs, dt);
}



/**
 * @brief An external beacon: one step of its pulses towards the state asked.
 *
 * @details Every `pulseMs`, at most one step:
 *   1. a pulse under way ends: the output back at 0, the state assumed one step further;
 *   2. no pulse under way: a new one starts when a pulse of the boot is left, or when the state
 *      assumed is not the one asked.
 *   The state asked is checked again after each pulse: a request that changes on the way is
 *   followed.
 *
 * @param b    The beacon.
 * @param st   Its state assumed, its pulse under way.
 * @param ask  The mode asked: 0 off, 1..; beyond its modes, its last one.
 * @param now  The hour.
 */

static void driveBeacon(const LightBeacon& b, BeaconState& st, int32_t ask, uint32_t now)
{
		// Check: the first call starts its hour
	if (!st.timed) { st.timed = true; st.lastMs = now; }

	if ((now - st.lastMs) < b.pulseMs) { return; }

		// 1. A pulse ends
	if (st.high) {
		st.high   = false;
		st.lastMs = now;
		st.at     = static_cast<uint8_t>((st.at + 1u) % (b.modes + 1u));
		if (st.syncLeft > 0u) { --st.syncLeft; }
		return;
	}

		// 2. A pulse is missing
	const uint8_t target = (ask <= 0) ? 0u : (ask > b.modes) ? b.modes : static_cast<uint8_t>(ask);

	if (st.syncLeft > 0u || st.at != target) {
		st.high   = true;
		st.lastMs = now;
	}
}



// =============================================================================
// 3. API
// =============================================================================

/**
 * @brief Boot: check the table, forget the levels.
 *
 * @details In order: no table; the lamps (a table without its lines, a line without its roles, a
 *   level above 100 %, two lamps on one output); the beacons (a table without its lines, a beacon
 *   without modes or without a length of pulse, an output already taken); then the states, at the
 *   size of the table, all at zero.  A wrong table is not rendered, and is the fault of the module
 *   (LIGHT_FAULT); no table is not a fault.
 */

const char* light_update_init(const LightCfg* board)
{
	s_board   = nullptr;
	s_started = false;
	s_fault   = false;

		// Check: no table, nothing to render
	if (board == nullptr || (board->count == 0u && board->beaconCount == 0u)) { return nullptr; }

	s_fault = true;                                          // until the table is accepted

		// 1. The lines
	if (board->count > 0u && board->dev == nullptr)          { return "no lamps in the table"; }
	if (board->beaconCount > 0u && board->beacon == nullptr) { return "no beacons in the table"; }

	for (uint8_t i = 0u; i < board->count; ++i) {
		const LightDev& dev = board->dev[i];

			// 2. The roles
		if (dev.roleCount > 0u && dev.roles == nullptr) { return "a lamp without its roles"; }

		for (uint8_t r = 0u; r < dev.roleCount; ++r) {
			if (dev.roles[r].percent > 100u)          { return "a level above 100 %"; }
			if (dev.roles[r].role >= LightRole::COUNT) { return "an unknown role"; }
		}

			// 3. One output per lamp
		for (uint8_t j = 0u; j < i; ++j) {
			if (board->dev[j].out == dev.out) { return "two lamps on one output"; }
		}
	}

	for (uint8_t i = 0u; i < board->beaconCount; ++i) {
		const LightBeacon& b = board->beacon[i];

			// 4. A beacon: its modes, its pulse
		if (b.modes == 0u)   { return "a beacon without modes"; }
		if (b.pulseMs == 0u) { return "a beacon without a length of pulse"; }

			// 5. Its output: not a lamp's, not another beacon's
		for (uint8_t j = 0u; j < board->count; ++j) {
			if (board->dev[j].out == b.out) { return "a beacon on the output of a lamp"; }
		}
		for (uint8_t j = 0u; j < i; ++j) {
			if (board->beacon[j].out == b.out) { return "two beacons on one output"; }
		}
	}

		// 6. The states, at the size of the table: grown only when it is bigger
	if (board->count > s_lampCap) {
		delete[] s_lamp;
		s_lamp    = new (std::nothrow) LampState[board->count];
		s_lampCap = (s_lamp != nullptr) ? board->count : 0u;
	}
	if (board->beaconCount > s_beaconCap) {
		delete[] s_beacon;
		s_beacon    = new (std::nothrow) BeaconState[board->beaconCount];
		s_beaconCap = (s_beacon != nullptr) ? board->beaconCount : 0u;
	}
	if (board->count > s_lampCap || board->beaconCount > s_beaconCap) { return "no memory for the states"; }

	for (uint8_t i = 0u; i < board->count; ++i)       { s_lamp[i] = {}; }
	for (uint8_t i = 0u; i < board->beaconCount; ++i) { s_beacon[i] = {}; s_beacon[i].syncLeft = board->beacon[i].syncPulses; }

	s_board = board;
	s_fault = false;
	return nullptr;
}


/**
 * @brief Once per loop.
 *
 * @details In order:
 *   1. The state of the module, on LIGHT_FAULT: its health only, at every loop, even without a
 *      table to render.  Never from the outputs: the indicators would make it flash.
 *   2. The hour, and the time since the previous loop (0 at the first one).
 *   3. The roles that are on (none under LIGHT_OFF).
 *   4. Each lamp: its target, its effect, its output.
 *   5. Each external beacon: the mode asked (`BEACON_MODE`, at least 1, while its role is on;
 *      else off), its pulses, its output.
 */

void light_update(ComBus& bus)
{
		// 1. The state
	combus_set_digital(bus, DigitalComBusID::LIGHT_FAULT, s_fault);

		// Check
	if (s_board == nullptr) { return; }

		// 2. The hour
	const uint32_t now = cb_now_ms();
	const uint32_t dt  = s_started ? (now - s_lastMs) : 0u;

	s_lastMs  = now;
	s_started = true;

		// 3. The roles
	bool on[static_cast<uint8_t>(LightRole::COUNT)];

	rolesOn(bus, on);

		// 4. The lamps
	for (uint8_t i = 0u; i < s_board->count; ++i) {
		const LightDev& dev = s_board->dev[i];

		renderLamp(dev, s_lamp[i], targetOf(dev, on), now, dt);
		combus_set_analog(bus, dev.out, s_lamp[i].out);
	}

		// 5. The external beacons
	const int32_t mode = combus_get_analog(bus, combus::opt::BEACON_MODE);
	const int32_t ask  = on[static_cast<uint8_t>(LightRole::BEACON)] ? ((mode < 1) ? 1 : mode) : 0;

	for (uint8_t i = 0u; i < s_board->beaconCount; ++i) {
		const LightBeacon& b = s_board->beacon[i];

		driveBeacon(b, s_beacon[i], ask, now);
		combus_set_analog(bus, b.out, s_beacon[i].high ? static_cast<int32_t>(CbusMaxVal) : 0);
	}
}

#endif  // HAS_LIGHT_MODULE

// EOF light_render.cpp
