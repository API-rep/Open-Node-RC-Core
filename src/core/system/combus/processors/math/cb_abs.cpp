/******************************************************************************
 * @file  cb_abs.cpp
 * @brief CbProc function — absolute value of the logical value, its sign on the side output.
 *****************************************************************************/

#include "cb_abs.h"


// =============================================================================
// 1. PROC FUNCTION
// =============================================================================

/** @brief Absolute value with sign side effect — see cb_abs.h for contract. */
void cb_abs_fn(CbProc* proc, int32_t& value, bool& /*claimed*/)
{
	proc->outValue = (value >= 0) ? 1 : 0;        // runner commits to outCh
	value          = (value >= 0) ? value : -value;
}

// EOF cb_abs.cpp
