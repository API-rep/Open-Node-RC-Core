/******************************************************************************
 * @file  cb_two_speed.cpp
 * @brief Block — two emulated speeds, low and high, for a machine with no mechanical gearbox.
 *****************************************************************************/

#include "cb_two_speed.h"

#include <core/system/combus/combus_res.h>   // CbusSide



// =============================================================================
// 1. THE BLOCK
// =============================================================================

/**
 * @brief The two emulated speeds.
 *
 * @details In order:
 *   1. The speed of the wheels, in thousandths of the top speed.
 *   2. The first call takes the gear of that speed.
 *   3. Low goes to high above `lowUpTo`; high goes back to low `hysteresis` below it.
 */

void cb_two_speed_update(const CbTwoSpeedCfg& cfg, CbTwoSpeedState& state, CbTwoSpeedIo& io)
{
	const int64_t size  = (io.speed < 0) ? -static_cast<int64_t>(io.speed) : io.speed;
	const int32_t speed = static_cast<int32_t>(size * 1000 / CbusSide);

	const int32_t low   = static_cast<int32_t>(cfg.lowUpTo);
	const int32_t back  = (low > static_cast<int32_t>(cfg.hysteresis)) ? low - static_cast<int32_t>(cfg.hysteresis) : 0;

		// 2. The first call
	if (state.gear == 0u) { state.gear = (speed > low) ? 2u : 1u; }

		// 3. The change
	if (state.gear == 1u && speed > low)  { state.gear = 2u; }
	if (state.gear == 2u && speed < back) { state.gear = 1u; }

	io.gear = state.gear;
}

// EOF cb_two_speed.cpp
