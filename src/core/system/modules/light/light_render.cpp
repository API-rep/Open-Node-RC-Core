/******************************************************************************
 * @file  light_render.cpp
 * @brief The render of the lights: the table of the lamps of a board, turned into a level per lamp.
 *
 * @details The behaviour is in light_render.h.
 *****************************************************************************/

#if defined(HAS_LIGHT_RENDER)

#include "light_render.h"
#include "light_levels.h"   // light_level_lit(), light_level_parked()

#include <core/system/combus/combus_access.h>        // combus_get_analog(), combus_set_analog()
#include <core/system/combus/combus_res.h>           // CbusMaxVal
#include <core/system/combus/processors/cb_time.h>  // cb_now_ms()



// =============================================================================
// 1. STATE
// =============================================================================

	/// The level of one lamp, and its effect under way.
struct LampState {
	int32_t  out;          ///< the level written last, 0..CbusMaxVal
	bool     xenon;        ///< a xenon start under way
	uint32_t xenonMs;      ///< its start
};

	/// The table given at boot; nullptr: nothing to render.
static const LightBoard* s_board = nullptr;

static LampState s_lamp[kLightDevMax];

	/// The hour of the previous loop: the length of a ramp step.
static uint32_t s_lastMs  = 0u;
static bool     s_started = false;



// =============================================================================
// 2. HELPERS
// =============================================================================

	/// A percent of the full scale, in the units of the bus.
static int32_t ofScale(uint32_t percent)
{
	return static_cast<int32_t>(static_cast<int64_t>(CbusMaxVal) * percent / 100);
}


	/// A digital channel of the bus.
static bool digitalOn(const ComBus& bus, DigitalComBusID ch)
{
	return bus.digitalBus[static_cast<uint8_t>(ch)].value;
}


/**
 * @brief Which roles are on, at this loop.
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

		// Check: everything off outside the drive and IDLE
	if (!drive && !parked) { return; }

		// 1. The commands of the norm
	on[static_cast<uint8_t>(LightRole::POSITION)]        = digitalOn(bus, DigitalComBusID::LIGHTS_BUS);
	on[static_cast<uint8_t>(LightRole::LOW_BEAM)]        = digitalOn(bus, DigitalComBusID::LOW_BEAM_BUS);
	on[static_cast<uint8_t>(LightRole::HIGH_BEAM)]       = digitalOn(bus, DigitalComBusID::HIGH_BEAM_BUS);
	on[static_cast<uint8_t>(LightRole::INDICATOR_LEFT)]  = digitalOn(bus, DigitalComBusID::INDICATOR_LEFT_BUS);
	on[static_cast<uint8_t>(LightRole::INDICATOR_RIGHT)] = digitalOn(bus, DigitalComBusID::INDICATOR_RIGHT_BUS);
	on[static_cast<uint8_t>(LightRole::FOG_REAR)]        = digitalOn(bus, DigitalComBusID::FOG_REAR_BUS);
	on[static_cast<uint8_t>(LightRole::BEACON)]          = digitalOn(bus, DigitalComBusID::BEACON_BUS);
	on[static_cast<uint8_t>(LightRole::WORK)]            = digitalOn(bus, DigitalComBusID::WORK_LIGHTS_BUS);
	on[static_cast<uint8_t>(LightRole::CAB)]             = digitalOn(bus, DigitalComBusID::CAB_LIGHT_BUS);

		// Check: the stop and the reverse in the levels of the drive only
	if (!drive) { return; }

		// 2. The drive
	const int32_t brakeOn = static_cast<int32_t>(static_cast<int64_t>(CbusMaxVal) * s_board->brakeOnPermil / 1000);

	on[static_cast<uint8_t>(LightRole::STOP)]    = combus_get_analog(bus, AnalogComBusID::BRAKE_BUS) > brakeOn;
	on[static_cast<uint8_t>(LightRole::REVERSE)] = combus_get_analog(bus, AnalogComBusID::DIRECTION_BUS) < 0;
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



// =============================================================================
// 3. API
// =============================================================================

/**
 * @brief Boot: check the table, forget the levels.
 *
 * @details In order: no table, too many lamps, a line without its roles, a level above 100 %,
 *   two lamps on one output.  A wrong table is not rendered.
 */

const char* light_update_init(const LightBoard* board)
{
	s_board   = nullptr;
	s_started = false;

	for (uint8_t i = 0u; i < kLightDevMax; ++i) { s_lamp[i] = {}; }

		// Check: no table, nothing to render
	if (board == nullptr || board->count == 0u) { return nullptr; }

		// 1. The size
	if (board->dev == nullptr)       { return "no lamps in the table"; }
	if (board->count > kLightDevMax) { return "too many lamps"; }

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

	s_board = board;
	return nullptr;
}


/**
 * @brief Once per loop.
 *
 * @details In order:
 *   1. The hour, and the time since the previous loop (0 at the first one).
 *   2. The roles that are on.
 *   3. Each lamp: its target, its effect, its output.
 */

void light_update(ComBus& bus)
{
		// Check
	if (s_board == nullptr) { return; }

		// 1. The hour
	const uint32_t now = cb_now_ms();
	const uint32_t dt  = s_started ? (now - s_lastMs) : 0u;

	s_lastMs  = now;
	s_started = true;

		// 2. The roles
	bool on[static_cast<uint8_t>(LightRole::COUNT)];

	rolesOn(bus, on);

		// 3. The lamps
	for (uint8_t i = 0u; i < s_board->count; ++i) {
		const LightDev& dev = s_board->dev[i];

		renderLamp(dev, s_lamp[i], targetOf(dev, on), now, dt);
		combus_set_analog(bus, dev.out, s_lamp[i].out);
	}
}

#endif  // HAS_LIGHT_RENDER

// EOF light_render.cpp
