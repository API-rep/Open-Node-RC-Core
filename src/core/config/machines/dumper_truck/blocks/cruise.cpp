/******************************************************************************
 * @file  cruise.cpp
 * @brief The cruise control of the dumper truck: the speed it holds, at the simulation stage.
 *****************************************************************************/

#include "cruise.h"
#include "drivetrain.h"   // drivetrain_sub_gear()

#include <defs/machines_defs.h>   // RunLevel

#include <core/system/combus/combus_res.h>   // CbusSide



// =============================================================================
// 1. HELPERS
// =============================================================================

static int32_t signOf(int32_t v)
{
	return (v > 0) ? 1 : (v < 0) ? -1 : 0;
}


static int32_t sizeOf(int32_t v)
{
	return (v < 0) ? -v : v;
}


/** @brief The speed held moved by `steps` steps in its way, never below one step nor beyond the top. */

static int32_t movedBy(const CruiseCfg& cfg, int32_t held, int32_t steps)
{
	const int32_t step = static_cast<int32_t>(static_cast<int64_t>(CbusSide) * cfg.stepPermil / 1000);
	int32_t       size = sizeOf(held) + steps * step;

	if (size < step)     { size = step; }
	if (size > CbusSide) { size = CbusSide; }

	return signOf(held) * size;
}


/** @brief A speed brought down to a share of the top speed, its way kept. */

static int32_t cappedAt(int32_t speed, uint16_t maxPermil)
{
	const int32_t ceiling = static_cast<int32_t>(static_cast<int64_t>(CbusSide) * maxPermil / 1000);

	return (sizeOf(speed) > ceiling) ? signOf(speed) * ceiling : speed;
}



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The speed the cruise control holds.
 *
 * @details In order:
 *   1. The machine is not RUNNING, or the sub-gear mode changes: off, the last speed forgotten.
 *   2. The fronts of the buttons.
 *   3. A held speed lets go: the brake, the stick against it, the wheels the other way, a stop.
 *      A stop forgets the last speed.
 *   4. By hand, on the road and in a sub-gear alike: SET takes the speed of the moment; on/off
 *      lets go, or resumes the last speed in the way of the wheels (the speed of the moment
 *      without one); up and down move the speed held by a step, and when it is off they switch
 *      it on at the speed of the moment a step away (SET+, SET-).
 *   5. In a sub-gear, the speed held and the last one never go beyond its ceiling: a lower
 *      sub-gear brings them down, a higher one never raises them.
 */

void cruise_update(const CruiseCfg& cfg, CruiseState& state, CruiseIo& io)
{
	const bool    inSub  = (io.sub > 0);
	const int32_t band   = static_cast<int32_t>(cfg.stopBand);
	const bool    moving = (sizeOf(io.wheels) > band);

		// 1. Not RUNNING, or the sub-gear mode changes
	if (io.level != static_cast<int32_t>(RunLevel::RUNNING) || inSub != state.inSub) {
		state.held = 0;
		state.last = 0;
	}
	state.inSub = inSub;

		// 2. The fronts of the buttons
	const bool toggle = (io.toggle != 0) && !state.prevToggle;
	const bool update = (io.update != 0) && !state.prevUpdate;
	const bool up     = (io.up != 0)     && !state.prevUp;
	const bool down   = (io.down != 0)   && !state.prevDown;

	state.prevToggle = (io.toggle != 0);
	state.prevUpdate = (io.update != 0);
	state.prevUp     = (io.up != 0);
	state.prevDown   = (io.down != 0);

		// 3. A held speed lets go
	if (state.held != 0) {
		const int32_t way      = signOf(state.held);
		const bool    braked   = (io.brake >= static_cast<int32_t>(cfg.cancelBrake));
		const bool    against  = (sizeOf(io.stick) > cfg.stickBand) && (signOf(io.stick) != way);
		const bool    reversed = moving && (signOf(io.wheels) != way);
		const bool    stopped  = !moving;

		if (braked || against || reversed || stopped) { state.held = 0; }
	}
	if (!moving) { state.last = 0; }

		// 4. Hold the speed, by hand
	if (io.level == static_cast<int32_t>(RunLevel::RUNNING)) {
		if (update) {
			if (moving) { state.held = io.wheels; }
		} else if (toggle) {
			if (state.held != 0) {
				state.held = 0;
			} else if (moving) {
				const bool resume = (state.last != 0) && (signOf(state.last) == signOf(io.wheels));

				state.held = resume ? state.last : io.wheels;
			}
		} else if (up || down) {
			const int32_t steps = (up ? 1 : 0) - (down ? 1 : 0);

			if (state.held != 0) { state.held = movedBy(cfg, state.held, steps); }
			else if (moving)     { state.held = movedBy(cfg, io.wheels, steps); }    // off: SET+ or SET-
		}

		if (state.held != 0) { state.last = state.held; }
	}

		// 5. Under the ceiling of a sub-gear
	const SubGearSpec* sub = drivetrain_sub_gear(io.sub);

	if (sub != nullptr) {
		state.held = cappedAt(state.held, sub->maxSpeedPermil);
		state.last = cappedAt(state.last, sub->maxSpeedPermil);
	}

	io.held = state.held;
}

// EOF cruise.cpp
