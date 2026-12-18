/******************************************************************************
 * @file  cb_sign.h
 * @brief CbProc function — the direction of a value.
 *
 * @details A stick says two things at once: how much, and which way.  `cb_sign_fn` writes the
 *   direction of the pipeline value on its side output, the value passes through.
 *
 *   @code
 *     - sign:
 *         fn: cb_sign_fn
 *         out: DIRECTION_BUS
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>  // CbProc



// =============================================================================
// 1. PUBLIC API
// =============================================================================

/**
 * @brief Direction of the value: +1, 0 or -1 on the side output.  The value passes through.
 *
 * @param proc    CbProc descriptor — `outCh` receives the direction.
 * @param value   Not modified.
 * @param claimed Not modified.
 *
 * @cbproc cb_sign_fn  stateless
 */

void cb_sign_fn(CbProc* proc, int32_t& value, bool& claimed);


// EOF cb_sign.h
