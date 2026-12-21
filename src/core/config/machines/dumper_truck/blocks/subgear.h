/******************************************************************************
 * @file  subgear.h
 * @brief The sub-gears of the dumper truck: the slow work, at the simulation stage.
 *
 * @details A block holds the `simulation` stage of the chain `subgear`.  It never touches the
 *   bus: the runner fills `SubGearIo` from the buses its chain binds, calls `subgear_update()`,
 *   then writes the fields back.  The direction is the one of the previous loop (the snapshot).
 *
 *   It writes the sub-gear: 0 for none, 1 to 3 for the slow work.  The traction caps the speed
 *   and eases the pull; the cruise control holds the speed of itself.
 *   - Its button switches the mode on (the first sub-gear) or off, only at a stop: the mode
 *     never changes under a machine that moves.
 *   - In the mode, the buttons up and down choose the sub-gear, 1 to 3, at any time.
 *   - Out of RUNNING the stage is reset: the mode is off at the next start.
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. STATE AND IO
// =============================================================================

/**
 * @brief The sub-gear, and the buttons as the last loop saw them (the count is the one of the drivetrain).
 */

struct SubGearState {
	int32_t sub;        ///< 0 = none, 1 to 3.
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
	int32_t sub;         ///< The sub-gear: 0 = none, 1 to 3.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The sub-gear of the slow work.
 *
 * @cbblock subgear_update  state=SubGearState  io=SubGearIo
 * @reads   mode  up  down  direction
 * @writes  sub
 *
 * @param state  The sub-gear, the buttons of the last loop.
 * @param io     The buttons, the direction; the sub-gear.
 */

void subgear_update(SubGearState& state, SubGearIo& io);

// EOF subgear.h
