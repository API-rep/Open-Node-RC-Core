/******************************************************************************
 * @file  cb_max_of_two.cpp
 * @brief CbProc function — the greater of the value and the secondary input.
 *****************************************************************************/

#include "cb_max_of_two.h"



// =============================================================================
// 1. PUBLIC API
// =============================================================================

/**
 * @brief The greater of the value and the secondary input.
 */

void cb_max_of_two_fn(CbProc* proc, int32_t& value, bool& /*claimed*/)
{
	if (proc->inValue > value) { value = proc->inValue; }
}

// EOF cb_max_of_two.cpp
