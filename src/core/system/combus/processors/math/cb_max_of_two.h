/******************************************************************************
 * @file  cb_max_of_two.h
 * @brief CbProc function — the greater of the value and the secondary input.
 *
 * @details Two commands of the same kind that must not add up: a brake pedal and the brake
 *   of a reversal, a throttle and a cruise speed.  The pipeline holds one, the secondary
 *   input the other, the result is the greater.
 *
 *   @code
 *     - with_pedal:
 *         fn: cb_max_of_two_fn
 *         in: BRAKE_BUS
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>  // CbProc



// =============================================================================
// 1. PUBLIC API
// =============================================================================

/**
 * @brief The greater of the value and the secondary input.
 *
 * @param proc    CbProc descriptor — `inCh` carries the other value.
 * @param value   In: one value.  Out: the greater of it and `inValue`.
 * @param claimed Not modified.
 *
 * @cbproc cb_max_of_two_fn  stateless
 */

void cb_max_of_two_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_max_of_two.h
