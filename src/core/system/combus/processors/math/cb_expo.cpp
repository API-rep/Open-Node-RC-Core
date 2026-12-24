/******************************************************************************
 * @file  cb_expo.cpp
 * @brief CbProc function — exponential curve, as on an RC transmitter.
 *****************************************************************************/

#include "cb_expo.h"


// =============================================================================
// 1. PROC FUNCTION
// =============================================================================

/**
 * @brief Exponential curve — see cb_expo.h for contract.
 *
 * @details In order:
 *   1. The share of the curve, bounded to 1000 ‰, and the range, never 0.
 *   2. The linear part and the quadratic part, on 64 bits: x × |x| cannot overflow.
 *      `x × |x|` keeps the sign of x, so both sides of a centred stick get the same curve.
 */

void cb_expo_fn(CbProc* proc, int32_t& value, bool& /*claimed*/)
{
	const CbExpoCfg* cfg = static_cast<const CbExpoCfg*>(proc->cfg);

		// 1. The share and the range
	const int64_t expo  = (cfg->expoPermil > 1000u) ? 1000 : static_cast<int64_t>(cfg->expoPermil);
	const int64_t range = (cfg->range != 0u) ? static_cast<int64_t>(cfg->range) : 1;

		// 2. The linear part and the quadratic part
	const int64_t x    = value;
	const int64_t size = (x < 0) ? -x : x;

	value = static_cast<int32_t>((x * (1000 - expo) + x * size / range * expo) / 1000);
}

// EOF cb_expo.cpp
