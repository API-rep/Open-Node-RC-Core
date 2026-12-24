/******************************************************************************
 * @file  engine.cpp
 * @brief The engine block of the traction module: the gearbox, the engine speed, the load.
 *****************************************************************************/

#include "engine.h"
#include "drivetrain.h"

#include <core/system/combus/combus_res.h>           // CbusSide, CbusMaxVal
#include <core/system/combus/processors/cb_time.h>  // cb_now_ms()


	/// Steps made at once after a long gap: the time is not caught up beyond.
static constexpr uint32_t kMaxSteps = 8u;

	/// Below this brake, the machine is not braking (2 % of the bus).
static constexpr int32_t kBrakingFrom = CbusMaxVal / 50;



// =============================================================================
// 1. HELPERS
// =============================================================================

static int32_t sizeOf(int32_t v)
{
	return (v < 0) ? -v : v;
}


static int32_t approach(int32_t from, int32_t to, int32_t rise, int32_t fall)
{
	if (to > from) { return (to - from <= rise) ? to : from + rise; }

	return (from - to <= fall) ? to : from - fall;
}


/** @brief The share of a size of the bus, 0 to 1000. */

static int32_t permilOf(int32_t size)
{
	const int32_t p = static_cast<int32_t>(static_cast<int64_t>(sizeOf(size)) * 1000 / CbusSide);

	return (p > 1000) ? 1000 : p;
}


/**
 * @brief A gear asked by hand is accepted: its engine speed at the wheels' `speed` stays within
 *   the limits of the engine by hand (the first has no floor), wider than the windows of the
 *   policy.
 */

static bool acceptedByHand(const DrivetrainProfile& p, int32_t gear, int32_t speed)
{
	// Check
	if (gear < 1 || gear > drivetrain_gear_count(p, speed)) { return false; }

	const int32_t rpm = drivetrain_rpm(p, gear, speed);

	return (rpm <= p.engine->handMaxRpm) && (gear == 1 || rpm >= p.engine->handMinRpm);
}


/**
 * @brief The next gear, or the gear itself when the box keeps it.
 *
 * @details By hand: the gear asked, except at the extremes of the engine, beyond the governor
 *   one gear up, below its labour speed by hand one gear down; the gear asked follows.  In the
 *   automatic: an engine out of the window of its gear shifts at once (racing one gear up,
 *   labouring straight down to the gear wanted); otherwise the policy, out of the guard: one gear
 *   up, or straight down.  The gears are those of the way the wheels go.
 */

static int32_t nextGear(const EngineCfg& cfg, const DrivetrainProfile& p, EngineState& state, int32_t wheels, int32_t demand, uint32_t now)
{
	const int32_t   gear   = state.gear;
	const int32_t   rpm    = drivetrain_rpm(p, gear, wheels);
	const GearSpec& spec   = drivetrain_gear(p, gear, wheels);
	const int32_t   count  = drivetrain_gear_count(p, wheels);

		// By hand: the gear asked, which follows the protection
	if (state.manual != 0) {
		if      (rpm > p.engine->governorRpm && gear < count)  { state.manual = gear + 1; }
		else if (gear > 1 && rpm < p.engine->handLabourRpm)    { state.manual = gear - 1; }

		if (state.manual > count) { state.manual = count; }

		return state.manual;
	}

	const int32_t wanted = drivetrain_wanted_gear(p, wheels, demand, cfg.policyPermil);

	if (rpm > spec.upRpm && gear < count) { return gear + 1; }
	if (gear > 1 && rpm < spec.downRpm)   { return (wanted < gear) ? wanted : gear - 1; }

	const bool guarded = state.shifted && (now - state.lastShiftMs < cfg.guardMs);

	if (guarded)       { return gear; }
	if (wanted > gear) { return gear + 1; }

	return wanted;
}



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The gearbox, the engine speed and the load.
 *
 * @details In order:
 *   1. The demand: the greater of the stick and of the cruise speed; nothing while braking.
 *   2. The first call: the gear wanted, its engine speed.
 *   3. A shift under way that has lasted its time: the new gear is engaged.
 *   4. The arrows, on the road (in a sub-gear they choose the sub-gear): a press asks for the
 *      next gear by hand, if it is playable (refused, the manual mode on the gear engaged); a
 *      long press goes back to the automatic.  Never during a shift.
 *   5. Otherwise, at a stop the first gear (the manual mode lasts, in the first); on the move
 *      the next gear, a shift if it changes.
 *   6. The target of the engine speed: the one of the gear (the new one during a shift), raised by
 *      the converter with the demand up to the stall, never below the idle nor beyond the governor.
 *   7. The steps of the engine speed that the time allows.
 *   8. The load: nothing during a shift or without demand; the demand while the wheels gain
 *      speed; a share of it at a steady speed.  The gear asked by hand goes out.
 */

void engine_update(const EngineCfg& cfg, EngineState& state, EngineIo& io)
{
	const uint32_t           now  = cb_now_ms();
	const int32_t            band = static_cast<int32_t>(cfg.stopBand);
	const DrivetrainProfile& p    = drivetrain_profile(cfg.drivetrain);
	const EngineSpec&        e    = *p.engine;

		// 1. The demand
	const bool    braking = (io.brake >= kBrakingFrom);
	const int32_t asked   = (sizeOf(io.stick) > sizeOf(io.cruise)) ? sizeOf(io.stick) : sizeOf(io.cruise);
	const int32_t demand  = braking ? 0 : permilOf(asked);

		// 2. The first call
	if (!state.started) {
		state.started    = true;
		state.gear       = drivetrain_wanted_gear(p, io.wheels, demand, cfg.policyPermil);
		state.rpm        = e.idleRpm;
		state.lastStepMs = now;
	}

		// 3. A shift that has lasted its time
	if (state.shifting) {
		const uint32_t lasts = (state.shiftTo > state.gear) ? cfg.shiftUpMs : cfg.shiftDownMs;

		if (now - state.shiftStartMs >= lasts) {
			state.gear        = state.shiftTo;
			state.shifting    = false;
			state.shifted     = true;
			state.lastShiftMs = now;
		}
	}

		// 4. The arrows, by hand on the road
	const bool upHeld    = (io.up != 0);
	const bool downHeld  = (io.down != 0);
	const bool upPress   = upHeld && !state.prevUp;
	const bool downPress = downHeld && !state.prevDown;

	if (upPress || downPress) {
		state.pressMs  = now;
		state.longDone = false;
	}
	const bool longPress = (upHeld || downHeld) && !state.longDone && (now - state.pressMs) >= cfg.longPressMs;

	if (longPress) { state.longDone = true; }

	state.prevUp   = upHeld;
	state.prevDown = downHeld;

	if (io.sub == 0) {
		if (longPress) {
			state.manual = 0;                                                     // back to the automatic
		} else if ((upPress || downPress) && !state.shifting) {
			const int32_t to = state.gear + (upPress ? 1 : 0) - (downPress ? 1 : 0);

			if (acceptedByHand(p, to, io.wheels)) { state.manual = to; }
			else if (state.manual == 0)        { state.manual = state.gear; }     // refused: the manual mode, on the gear engaged
		}
	}

		// 5. The next gear
	if (!state.shifting) {
		if (sizeOf(io.wheels) <= band) {
			state.gear = 1;
			if (state.manual != 0) { state.manual = 1; }                           // the manual mode lasts, in the first
		} else {
			const int32_t next = nextGear(cfg, p, state, io.wheels, demand, now);

			if (next != state.gear) {
				state.shifting     = true;
				state.shiftTo      = next;
				state.shiftStartMs = now;
			}
		}
	}

		// 6. The target of the engine speed
	const int32_t gear   = state.shifting ? state.shiftTo : state.gear;
	int32_t       target = drivetrain_rpm(p, gear, io.wheels);

	if (!state.shifting) {
		const int32_t flare = e.idleRpm + (e.stallRpm - e.idleRpm) * demand / 1000;

		if (flare > target) { target = flare; }
	}
	if (target < e.idleRpm)     { target = e.idleRpm; }
	if (target > e.governorRpm) { target = e.governorRpm; }

		// 7. The steps of the engine speed
	const uint32_t period = (cfg.rpmStepMs != 0u) ? cfg.rpmStepMs : 1u;
	uint32_t       steps  = (now - state.lastStepMs) / period;

	if (steps > kMaxSteps) { steps = kMaxSteps; state.lastStepMs = now; }
	else                   { state.lastStepMs += steps * period; }

	for (uint32_t i = 0u; i < steps; ++i) {
		state.rpm = approach(state.rpm, target, cfg.rpmRise, cfg.rpmFall);
	}

		// 8. The load
	int32_t load = 0;

	if (!state.shifting && demand > 0) {
		const bool gaining = (asked > sizeOf(io.wheels) + band);

		load = gaining ? demand : demand * cfg.holdLoadPermil / 1000;
	}

	io.rpm  = state.rpm;
	io.gear = state.shifting ? 0 : state.gear;
	io.load = static_cast<int32_t>(static_cast<int64_t>(load) * CbusMaxVal / 1000);
	io.ctrl = state.manual;
}

// EOF engine.cpp
