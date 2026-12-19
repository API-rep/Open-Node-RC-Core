/******************************************************************************
 * @file  cb_scale.h
 * @brief CbProc function — linear domain rescale.
 *
 * @details `cb_scale_fn()` rescales `value` from [0..inMax] to [0..outMax]:
 *   `value = value × outMax / inMax`
 *   No clamping.  cfg = &CbScaleCfg, state = nullptr.
 *   Does NOT set `claimed`.
 *
 *   Typical use: last proc in a TRACTION_BUS → ENGINE_RPM_BUS pipeline:
 *   @code
 *     { .fn = cb_center_fn, .cfg = &kCenter }
 *     { .fn = cb_abs_fn,    .cfg = nullptr  }
 *     { .fn = cb_scale_fn,  .cfg = &kScale  }   // maps [0..CbusNeutral] → [0..maxRpm]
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
	uint16_t inMax;          ///< Input range ceiling (e.g. CbusNeutral after cb_abs_fn).
	uint16_t outMax;         ///< Output range ceiling (e.g. gear[n-1].upShift — init from profile).
	uint16_t outMin = 0u;   ///< Output floor when input == 0 (e.g. idle RPM). 0 = original behaviour.
							 ///<   For traction: set to gear[0].downShift (idle RPM stored in profile).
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
