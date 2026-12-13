/******************************************************************************
 * @file  traction.h
 * @brief The traction block of the dumper truck: the wheels, at the simulation stage.
 *
 * @details A block holds the whole `simulation` stage of the chain `traction`, run
 *   after the chains of its stage.  It never touches the bus: the runner fills `TractionIo`
 *   from the buses its chain binds (`reads:`), calls `traction_update()`, then writes the fields
 *   back (`writes:`).
 *   For now the demand is cut by the brake, as a brake cuts a throttle, and the direction is
 *   told: the skeleton the simulation grows into (WIP Traction, section 6).
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG AND IO
// =============================================================================

/**
 * @brief When the wheels count as stopped.
 */

struct TractionCfg {
	uint16_t stopBand;   ///< A wheel command of this size or less (signed, in the units of the bus) is a stop.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct TractionIo {
	int32_t demand;      ///< The demand of the stick as the body left it, signed.
	int32_t brake;       ///< The pedal and the brake of a reversal, in the units of the brake bus.
	int32_t wheels;      ///< What the wheels get.
	int32_t direction;   ///< The direction the machine goes: -1, 0, +1.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The wheels follow the demand, cut by the brake; the direction is the one they go.
 *
 * @cbblock traction_update  cfg=TractionCfg  io=TractionIo
 * @reads   demand  brake
 * @writes  wheels  direction
 *
 * @param cfg  When the wheels count as stopped.
 * @param io   The demand and the brake; the wheels and the direction the block sets.
 */

void traction_update(const TractionCfg& cfg, TractionIo& io);

// EOF traction.h
