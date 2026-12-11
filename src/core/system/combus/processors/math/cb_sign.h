/******************************************************************************
 * @file  cb_sign.h
 * @brief CbProc functions — take the direction out of a value, and give it back.
 *
 * @details A stick says two things at once: how much, and which way.  The cockpit
 *   keeps them apart, as a real machine does: an accelerator and a direction lever.
 *   `cb_sign_fn` writes the direction of the pipeline value on its side output;
 *   `cb_abs_fn` then keeps the amount.  `cb_apply_sign_fn` puts them back together.
 *
 *   @code
 *     { .name = "direction", .fn = cb_sign_fn, .outCh = AnalogComBusID::DIRECTION_CTRL },
 *     { .name = "amount",    .fn = cb_abs_fn },
 *     ...
 *     { .name = "direction", .fn = cb_apply_sign_fn, .inCh = AnalogComBusID::DIRECTION_CTRL },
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


/**
 * @brief Give an amount the direction read on the secondary input.
 *
 * @details A negative input gives `-value`, a positive one `value`, 0 stops: 0.
 *
 * @param proc    CbProc descriptor — `inCh` carries the direction.
 * @param value   In: an amount (positive).  Out: the amount in that direction.
 * @param claimed Not modified.
 *
 * @cbproc cb_apply_sign_fn  stateless
 */

void cb_apply_sign_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_sign.h
