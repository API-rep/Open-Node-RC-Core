/******************************************************************************
 * @file  traction.cpp
 * @brief The traction block of the dumper truck: the wheels, at the simulation stage.
 *****************************************************************************/

#include "traction.h"

#include <core/system/combus/combus_res.h>   // CbusMaxVal



// =============================================================================
// 1. THE BLOCK
// =============================================================================

/**
 * @brief The wheels follow the demand, cut by the brake.
 *
 * @details In order:
 *   1. The brake cuts the demand in proportion: the bus at its maximum stops the wheels.
 *   2. The direction is the one the wheels go, 0 within the stop band.
 */

void traction_update(const TractionCfg& cfg, TractionIo& io)
{
		// 1. The brake cuts the demand
	const int64_t left = static_cast<int64_t>(CbusMaxVal) - (io.brake > CbusMaxVal ? CbusMaxVal : io.brake);

	io.wheels = static_cast<int32_t>(static_cast<int64_t>(io.demand) * left / CbusMaxVal);

		// 2. The direction the wheels go
	const int32_t band = static_cast<int32_t>(cfg.stopBand);

	io.direction = (io.wheels > band) ? 1 : (io.wheels < -band) ? -1 : 0;
}

// EOF traction.cpp
