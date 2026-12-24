/******************************************************************************
 * @file  cb_scale.h
 * @brief CbProc function — linear domain rescale.
 *
 * @details `cb_scale_fn()` rescales the logical `value` from [0..inMax] to [outMin..outMax]:
 *   `value = outMin + value × (outMax − outMin) / inMax`, on 64 bits.  A negative value
 *   keeps its sign (a signed stick scales to a signed output, mirrored around outMin).  No
 *   clamping here: the chain bounds the result when it writes the bus.
 *   cfg = &CbScaleCfg, state = nullptr.  Does NOT set `claimed`.
 *
 *   Typical use, the engine of the dumper (engine.cbchain): the stick, its size, then the
 *   engine speed.
 *   @code
 *     - abs:       { fn: cb_abs_fn }
 *     - throttle:  { fn: cb_scale_fn, cfg: { inMax: CbusSide, outMax: CbusMaxVal } }
 *     - rpm:       { fn: cb_scale_fn, cfg: { inMax: CbusMaxVal, outMin: 700, outMax: 2100 } }
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>  // CbProc, CbProcFn
#include <stdint.h>


// =============================================================================
// 1. CONFIG STRUCT
// =============================================================================

/**
 * @brief Configuration for `cb_scale_fn` — linear domain rescale.
 *
 * @details `value = outMin + value × (outMax − outMin) / inMax`.
 *   When `outMin == 0` the formula reduces to the original `value × outMax / inMax`.
 *   cfg = &CbScaleCfg, state = nullptr.
 */
struct CbScaleCfg {
	uint16_t inMax;          ///< Input range ceiling (e.g. CbusSide after cb_abs_fn); 0 is taken as 1.
	uint16_t outMax;         ///< Output range ceiling (e.g. the governor, 2100 rpm).
	uint16_t outMin = 0u;    ///< Output at an input of 0 (e.g. the idle, 700 rpm).
};


// =============================================================================
// 2. PUBLIC API
// =============================================================================

/**
 * @brief Linear scale — assigned to `CbProc::fn`.
 *
 * @param proc    CbProc descriptor — `cfg` cast to `const CbScaleCfg*`.
 * @param value   In/Out: value to rescale.
 * @param claimed Not modified.
 * @param chainOwner  Not used.
 *
 * @cbproc cb_scale_fn  cfg=CbScaleCfg  stateless
 */
void cb_scale_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_scale.h
