/******************************************************************************
 * @file  cb_center.h
 * @brief CbProc function — signed center deviation (value − neutral).
 *
 * @details `cb_center_fn()` recenters a raw unsigned ComBus value around a
 *   neutral point, producing a signed-packed uint16_t:
 *   `value = (uint16_t)(int16_t)(value − cfg->neutral)`
 *
 *   Positive result = FWD side, negative = REV side (two's complement).
 *   Does NOT set `claimed`.  cfg = &CbCenterCfg, state = nullptr.
 *
 *   Typical use: first proc in a TRACTION_BUS → ENGINE_RPM_BUS pipeline:
 *   @code
 *     { .fn = cb_center_fn, .cfg = &kCenter }   // signed deviation
 *     { .fn = cb_abs_fn,    .cfg = nullptr  }   // magnitude
 *     { .fn = cb_scale_fn,  .cfg = &kScale  }   // rescale to RPM
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>  // CbProc, CbProcFn
#include <stdint.h>
#include "core/system/combus/combus_res.h"   // CbusNeutral


// =============================================================================
// 1. CONFIG STRUCT
// =============================================================================

/**
 * @brief Configuration for `cb_center_fn` — neutral reference for signed deviation.
 *
 * @details `value = (uint16_t)(int16_t)(value − cfg->neutral)`.
 *   Defaults to CbusNeutral = 32767 (standard ComBus bipolar center).
 *   cfg = &CbCenterCfg, state = nullptr.
 */
struct CbCenterCfg {
	uint16_t neutral = CbusNeutral;  ///< Center reference (default = CbusNeutral = 32767).
};


// =============================================================================
// 2. PUBLIC API
// =============================================================================

/**
 * @brief Signed center deviation — assigned to `CbProc::fn`.
 *
 * @param proc    CbProc descriptor — `cfg` cast to `const CbCenterCfg*`.
 * @param value   In: unsigned ComBus [0..CbusMaxVal].  Out: signed packed int16.
 * @param claimed Not modified.
 * @param chainOwner  Not used.
 *
 * @cbproc cb_center_fn  cfg=CbCenterCfg  stateless
 */
void cb_center_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_center.h
