/******************************************************************************
 * @file  subgear.h
 * @brief The sub-gears of the traction module: the slow work, at the simulation stage.
 *
 * @details A block holds the `simulation` stage of the chain `subgear`.  It never touches the
 *   bus: the runner fills `SubGearIo` from the buses its chain binds, calls `subgear_update()`,
 *   then writes the fields back.  The direction is the one of the previous loop (the snapshot).
 *
 *   It writes the sub-gear: 0 for none, 1 to 3 for the slow work.  The traction spreads the
 *   stick under the ceiling of the sub-gear and eases the pull; the cruise control works by
 *   hand, as on the road, under the same ceiling.
 *   - Its button switches the mode on (the first sub-gear) or off, only at a stop: the mode
 *     never changes under a machine that moves.
 *   - In the mode, the gear buttons (right and left on the PS4) choose the sub-gear, 1 to 3,
 *     at any time; out of the mode they belong to the gearbox by hand.
 *   - Out of RUNNING the stage is reset: the mode is off at the next start.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include "drivetrain.h"   // Drivetrain



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief The drivetrain: its sub-gears.
 */

struct SubGearCfg {
	Drivetrain drivetrain = Drivetrain::VOLVO_A60H;   ///< The profile, for the count of its sub-gears (drivetrain.h).
};


/**
 * @brief The sub-gear, and the buttons as the last loop saw them.
 */

struct SubGearState {
	int32_t sub;        ///< 0 = none, 1 to the count of the sub-gears.
	bool    prevMode;   ///< The button of the mode, at the last loop.
	bool    prevUp;     ///< The button up, at the last loop.
	bool    prevDown;   ///< The button down, at the last loop.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct SubGearIo {
	int32_t mode;        ///< The button that switches the mode on and off.
	int32_t up;          ///< The button up.
	int32_t down;        ///< The button down.
	int32_t direction;   ///< The direction of the machine: -1, 0, +1 (the previous loop).
	int32_t sub;         ///< The sub-gear: 0 = none, 1 to the count of the sub-gears.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The sub-gear of the slow work.
 *
 * @cbblock subgear_update  cfg=SubGearCfg  state=SubGearState  io=SubGearIo
 * @reads   mode  up  down  direction
 * @writes  sub
 *
 * @param cfg    The drivetrain.
 * @param state  The sub-gear, the buttons of the last loop.
 * @param io     The buttons, the direction; the sub-gear.
 */

void subgear_update(const SubGearCfg& cfg, SubGearState& state, SubGearIo& io);

// EOF subgear.h
