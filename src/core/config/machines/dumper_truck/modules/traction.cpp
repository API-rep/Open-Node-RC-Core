/******************************************************************************
 * @file  traction.cpp
 * @brief The traction module of the dumper truck: the wheels, at the simulation stage.
 *****************************************************************************/

#include "traction.h"



// =============================================================================
// 1. THE MODULE
// =============================================================================

/**
 * @brief The wheels follow the demand.
 *
 * @details A plain copy for now: the same as the minimal level, so that putting the
 *   module in place changes nothing on the truck.
 */

void traction_update(TractionIo& io)
{
	io.wheels = io.demand;
}

// EOF traction.cpp
