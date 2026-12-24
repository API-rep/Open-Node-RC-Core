/******************************************************************************
 * @file  cb_expo.h
 * @brief CbProc function — exponential curve, as on an RC transmitter.
 *
 * @details `cb_expo_fn()` softens the start of a travel and keeps its end:
 *   `value = x × (1 − e) + x × |x| / range × e`, with `e = expoPermil / 1000`, on 64 bits.
 *   - 0 ‰: linear, the value is unchanged.
 *   - 1000 ‰: quadratic, half the travel gives a quarter.
 *   - The ends stay in place: 0 gives 0, `range` gives `range`.
 *   - A negative value keeps its sign: the curve is the same on both sides of a centred stick.
 *   cfg = &CbExpoCfg, state = nullptr.  Does NOT set `claimed`.
 *
 *   Typical use, the brake pedal of the dumper (brake.cbchain): a light touch brakes a little,
 *   the full travel brakes in full.
 *   @code
 *     - abs:    { fn: cb_abs_fn }
 *     - curve:  { fn: cb_expo_fn, cfg: { expoPermil: 700 } }
 *     - scale:  { fn: cb_scale_fn, cfg: { inMax: CbusSide, outMax: CbusMaxVal } }
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>      // CbProc, CbProcFn
#include <core/system/combus/combus_res.h>  // CbusSide
#include <stdint.h>


// =============================================================================
// 1. CONFIG STRUCT
// =============================================================================

/**
 * @brief Configuration for `cb_expo_fn` — exponential curve.
 *
 * @details `value = x × (1 − e) + x × |x| / range × e`, with `e = expoPermil / 1000`.
 *   cfg = &CbExpoCfg, state = nullptr.
 */
struct CbExpoCfg {
	uint16_t expoPermil;          ///< The share of the curve, in ‰: 0 = linear, 1000 = quadratic; above 1000 is taken as 1000.
	uint16_t range = CbusSide;    ///< The end of the travel, which stays in place (e.g. CbusSide for a stick); 0 is taken as 1.
};


// =============================================================================
// 2. PUBLIC API
// =============================================================================

/**
 * @brief Exponential curve — assigned to `CbProc::fn`.
 *
 * @param proc    CbProc descriptor — `cfg` cast to `const CbExpoCfg*`.
 * @param value   In/Out: value to curve.
 * @param claimed Not modified.
 *
 * @cbproc cb_expo_fn  cfg=CbExpoCfg  stateless
 */
void cb_expo_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_expo.h
