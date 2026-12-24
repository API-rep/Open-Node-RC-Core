/******************************************************************************
 * @file  cb_scale.cpp
 * @brief CbProc function — linear domain rescale.
 *****************************************************************************/

#include "cb_scale.h"


// =============================================================================
// 1. PROC FUNCTION
// =============================================================================

/**
 * @brief Linear scale — see cb_scale.h for contract.
 *
 * @details On 64 bits: the product of a value and a range cannot overflow.  The sign of the
 *   value is kept (a signed stick scales to a signed output); the chain bounds the result
 *   when it writes the bus.
 */

void cb_scale_fn(CbProc* proc, int32_t& value, bool& /*claimed*/)
{
	const CbScaleCfg* cfg   = static_cast<const CbScaleCfg*>(proc->cfg);
	const int64_t     range = static_cast<int64_t>(cfg->outMax) - static_cast<int64_t>(cfg->outMin);
	const int64_t     inMax = (cfg->inMax != 0u) ? static_cast<int64_t>(cfg->inMax) : 1;

	value = static_cast<int32_t>(static_cast<int64_t>(cfg->outMin) + static_cast<int64_t>(value) * range / inMax);
}

// EOF cb_scale.cpp
