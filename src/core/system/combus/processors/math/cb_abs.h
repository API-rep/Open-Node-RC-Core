/******************************************************************************
 * @file  cb_abs.h
 * @brief CbProc function — absolute value of the logical value, its sign on the side output.
 *
 * @details `cb_abs_fn()` takes the logical `value` (signed for a centred channel: the
 *   chain has already taken off its neutral), computes its absolute value, and writes
 *   the magnitude back.  cfg = nullptr, state = nullptr.
 *   Does NOT set `claimed`.
 *
 *   Sign side effect (direction flag) via:
 *   - `proc->outValue` = 1 (FWD/positive or zero) or 0 (REV/negative)
 *   - `proc->outCh` = side output; runner commits after fn
 *     (nullopt = no side effect).
 *
 *   Typical use, the engine of the dumper (engine.cbchain): the size of the stick,
 *   then its scale.
 *   @code
 *     - abs:       { fn: cb_abs_fn }
 *     - throttle:  { fn: cb_scale_fn, cfg: { inMax: CbusSide, outMax: CbusMaxVal } }
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>  // CbProc, CbProcFn


// =============================================================================
// 1. PUBLIC API
// =============================================================================

/**
 * @brief Absolute value with sign side effect — assigned to `CbProc::fn`.
 *
 * @param proc    CbProc descriptor — cfg = nullptr.
 *                `outCh` = optional digital channel for sign side effect.
 * @param value   In: the logical value, signed.  Out: its magnitude.
 * @param claimed Not modified.
 * @param chainOwner  Not used.
 *
 * @cbproc cb_abs_fn  stateless
 */
void cb_abs_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_abs.h
