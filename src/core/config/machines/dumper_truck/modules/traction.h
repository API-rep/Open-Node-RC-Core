/******************************************************************************
 * @file  traction.h
 * @brief The traction module of the dumper truck: the wheels, at the simulation stage.
 *
 * @details A module holds the whole `simulation` section of the chain `traction`, run
 *   after the chains of its stage.  It never touches the bus: the runner fills `TractionIo`
 *   from the buses declared below, calls `traction_update()`, then writes the fields back.
 *   For now it is a plain copy of the demand to the wheels, as the minimal level does:
 *   the skeleton the simulation grows into (WIP Traction module, section 6).
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. IO
// =============================================================================

/**
 * @brief What the runner reads for the module and writes back for it.
 */

struct TractionIo {
	int32_t demand;   ///< TRACTION_BUS as the processing left it: the demand of the stick, signed.
	int32_t wheels;   ///< TRACTION_BUS, what the wheels get.
};



// =============================================================================
// 2. THE MODULE
// =============================================================================

/**
 * @brief The wheels follow the demand.
 *
 * @cbmodule traction_update  io=TractionIo
 * @reads    demand=TRACTION_BUS
 * @writes   wheels=TRACTION_BUS
 *
 * @param io  The demand, and the wheels the module sets.
 */

void traction_update(TractionIo& io);

// EOF traction.h
