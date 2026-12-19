/******************************************************************************
 * @file  cb_sign.cpp
 * @brief CbProc function — direction of a value.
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


// EOF cb_sign.cpp
