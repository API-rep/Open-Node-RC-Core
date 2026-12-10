/******************************************************************************
 * @file  cb_dir.h
 * @brief CbProc function — direction detector (bipolaire value → DRIVE_STATE_BUS).
 *
 * @details `cb_dir_fn()` is a pure observer: it reads the post-ramp bipolaire
 *   `value`, determines direction vs. cfg->neutral, and writes the encoded
 *   result as a side effect.  `value` is NOT modified.
 *
 *   Encoding:
 *   - value > cfg->neutral  → DriveState::kDriveFwd
 *   - value < cfg->neutral  → DriveState::kDriveRev
 *   - value == cfg->neutral → DriveState::kStanding
 *   Result written via `DriveStateBus::encode()` to `proc->outValue`;
 *   the runner then commits it to `proc->outCh` (e.g. DRIVE_STATE_BUS).
 *
 *   Does NOT set `claimed`.  cfg = &CbDirCfg, state = nullptr.
 *
 *   Typical placement: after cb_sym_ramp_fn, before cb_gear_fn:
 *   @code
 *     { .fn = cb_bypass_fn, ... }
 *     { .fn = cb_sym_ramp_fn,   ... }
 *     { .fn = cb_dir_fn,    .outCh = AnalogComBusID::DRIVE_STATE_BUS, ... }
 *     { .fn = cb_gear_fn,   ... }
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
 * @brief Configuration for `cb_dir_fn` — direction detection thresholds.
 *
 * @details Reads a post-ramp bipolaire value, determines direction vs. cfg->neutral,
 *   encodes via DriveStateBus::encode() and writes to proc->outValue.
 *   cfg = &CbDirCfg, state = nullptr.
 */
struct CbDirCfg {
	int32_t neutral = 0;  ///< Pipeline value of a vehicle standing still (0 for a centred channel).
};


// =============================================================================
// 2. PUBLIC API
// =============================================================================

/**
 * @brief Direction detector — assigned to `CbProc::fn`.
 *
 * @param proc    CbProc descriptor — `cfg` cast to `const CbDirCfg*`.
 *                `outCh` = target analog channel (e.g. DRIVE_STATE_BUS).
 * @param value   Read-only — post-ramp bipolaire position; NOT modified.
 * @param claimed Not modified.
 * @param chainOwner  Not used.
 *
 * @cbproc cb_dir_fn  cfg=CbDirCfg  stateless
 */
void cb_dir_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_dir.h
