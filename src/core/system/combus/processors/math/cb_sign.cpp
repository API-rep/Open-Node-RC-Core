/******************************************************************************
 * @file  cb_sign.cpp
 * @brief CbProc functions — direction of a value.
 *****************************************************************************/

#include "cb_sign.h"



// =============================================================================
// 1. PUBLIC API
// =============================================================================

/**
 * @brief Direction of the value on the side output.
 */

void cb_sign_fn(CbProc* proc, int32_t& value, bool& /*claimed*/)
{
	proc->outValue = (value > 0) ? 1 : (value < 0) ? -1 : 0;
}


/**
 * @brief The amount, in the direction of the secondary input.
 */

void cb_apply_sign_fn(CbProc* proc, int32_t& value, bool& /*claimed*/)
{
		// Check for the neutral: nothing moves
	if (proc->inValue == 0) {
		value = 0;
	} else if (proc->inValue < 0) {
		value = -value;
	}
}

// EOF cb_sign.cpp
