/******************************************************************************
 * @file  subgear.cpp
 * @brief The sub-gears of the traction module: the slow work, at the simulation stage.
 *****************************************************************************/

#include "subgear.h"
#include "drivetrain.h"



// =============================================================================
// 1. THE BLOCK
// =============================================================================

/**
 * @brief The sub-gear of the slow work.
 *
 * @details In order:
 *   1. The fronts of the buttons.
 *   2. The button of the mode, at a stop: on (the first sub-gear) or off.
 *   3. In the mode: up and down, within 1 to the count of the drivetrain.
 */

void subgear_update(const SubGearCfg& cfg, SubGearState& state, SubGearIo& io)
{
	const SubGearSet* set   = drivetrain_profile(cfg.drivetrain).subGears;
	const int32_t     count = (set != nullptr) ? set->count : 0;

		// 1. The fronts of the buttons
	const bool mode = (io.mode != 0) && !state.prevMode;
	const bool up   = (io.up   != 0) && !state.prevUp;
	const bool down = (io.down != 0) && !state.prevDown;

	state.prevMode = (io.mode != 0);
	state.prevUp   = (io.up   != 0);
	state.prevDown = (io.down != 0);

		// 2. The mode, at a stop
	if (mode && io.direction == 0 && count > 0) {
		state.sub = (state.sub > 0) ? 0 : 1;
	}

		// 3. Up and down, in the mode
	if (state.sub > 0) {
		if (up   && state.sub < count) { ++state.sub; }
		if (down && state.sub > 1)             { --state.sub; }
	}

	io.sub = state.sub;
}

// EOF subgear.cpp
