/******************************************************************************
 * @file  sim_switch.cpp
 * @brief The switch of the level of the dumper truck: simulation or not, only with every control at zero.
 *****************************************************************************/

#include "sim_switch.h"



// =============================================================================
// 1. HELPERS
// =============================================================================

/** @brief The control is within the band around zero. */

static bool atZero(int32_t v, int32_t band)
{
	return (v >= -band) && (v <= band);
}



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The switch of the level.
 *
 * @details In order:
 *   1. A button already down at the first call is not a press.
 *   2. A rising edge, taken only if every control is at zero and the machine has stopped.
 *   3. The level.
 */

void sim_switch_update(const SimSwitchCfg& cfg, SimSwitchState& state, SimSwitchIo& io)
{
	const bool    btn  = (io.button != 0);
	const int32_t band = static_cast<int32_t>(cfg.restBand);

		// 1. The first call
	if (!state.started) {
		state.started = true;
		state.prevBtn = btn;
	}

		// 2. A press at rest
	const bool atRest = atZero(io.throttle, band) && atZero(io.steering, band)
	                 && atZero(io.dump, band)     && atZero(io.pedal, band)
	                 && (io.direction == 0);

	if (btn && !state.prevBtn && atRest) { state.on = !state.on; }

	state.prevBtn = btn;

		// 3. The level
	io.level = state.on ? 1 : 0;
}

// EOF sim_switch.cpp
