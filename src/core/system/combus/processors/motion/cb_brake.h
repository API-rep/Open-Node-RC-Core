/******************************************************************************
 * @file  cb_brake.h
 * @brief CbProc functions — braking pipeline (brake-input normalize / reverse-brake /
 *        dynamic ramp deceleration).
 *
 * @details Three functions for the three dedicated procs.  See
 *   the structures of this header for the full design rationale.
 *
 *   Typical chain placement (inside kThrottleProcs):
 *   @code
 *     // After cb_sym_ramp_fn + cb_dir_fn:
 *     { .name="b-in",   .inCh=BRAKE_BUS,    .fn=cb_brake_fn,  .state=&gBrakeState          },
 *     { .name="brake",  .inCh=THROTTLE_BUS, .fn=cb_rev_brake_fn, .cfg=&kBrakeCfg,
 *                       .outCh=BRAKE_BUS,                         .state=&gBrakeState          },
 *     // ... cb_center_fn, cb_abs_fn, cb_scale_fn ... (no brake-sub needed)
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>  // CbProc, CbProcFn
#include <stdint.h>
#include <core/system/combus/processors/motion/cb_ramp.h>  // CbRampCfg (dynRampCfg)


// =============================================================================
// 1. CONFIG STRUCTS
// =============================================================================

/**
 * @brief Static configuration for cb_brake_fn / cb_rev_brake_fn.
 *
 * @details Assigned to `CbProc::cfg` of the "brake" proc (cb_rev_brake_fn);
 *   the "l2" proc shares `CbBrakeState` only (no cfg needed).
 */
struct CbBrakeCfg {
	uint16_t    maxBrake;          ///< Maximum merged brake force [0..CbusNeutral].
								   ///<   CbusNeutral = full stop at maximum opposing deflection.
	uint16_t    reverseHoldMs;     ///< Duration (ms) maxBrake is held after reverse-brake disengages. 0 = no hold.
	CbRampCfg*  dynRampCfg;        ///< Mutable ramp dynCfg — extBrakeSteps updated each cycle.  nullptr = disabled.
	uint16_t    maxBrakeStep;      ///< extBrakeSteps ceiling: value written at full brake force (0..CbusNeutral).
	uint8_t     brakeScalePct;        ///< Brake-input contribution scale (0..100 %).
								   ///<   100 = full deflection reaches maxBrake.
								   ///<    50 = full deflection reaches maxBrake / 2.
	uint8_t     revBrakeScalePct;  ///< Reverse-brake magnitude multiplier (100 = 1×, 150 = 1.5×).
								   ///<   Applied before final clamp to maxBrake.
	uint16_t    revBrakeDeadBand = 0u; ///< Minimum revBrake force required to arm revBraking state.
								   ///<   Prevents false hold triggers from stick noise or brief
								   ///<   neutral crossings when the user simply returns to neutral.
								   ///<   Typical: pctToCbus(5).  0 = any deflection arms (original behaviour).
};

// =============================================================================
// 2. STATE STRUCT
// =============================================================================

/**
 * @brief Mutable runtime state shared by cb_brake_fn and cb_rev_brake_fn.
 *
 * @details Zero-initialised by default construction.
 *   cb_brake_fn  writes brakeVal each cycle.
 *   cb_rev_brake_fn reads brakeVal (scaled by brakeScalePct) and writes holdActive / holdStartMs / revBraking.
 */
struct CbBrakeState {
	uint16_t brakeVal    = 0u;     ///< Normalized brake-input cached by cb_brake_fn (0..CbusNeutral).
	uint32_t holdStartMs = 0u;     ///< millis() when the post-brake hold started (meaningful while holdActive).
	bool     holdActive  = false;  ///< True while the post-brake hold window is open.
	bool     revBraking  = false;  ///< True while reverse-brake is actively engaged.
};


// =============================================================================
// 3. PUBLIC API
// =============================================================================

/**
 * @brief Brake-input normalizer — cache BRAKE_BUS into CbBrakeState::brakeVal.
 *
 * @details Reads `proc->inValue` (BRAKE_BUS, 0..analogBusMaxVal).
 *   Normalizes to 0..CbusNeutral via `>> 1`.
 *   Observer: does NOT modify `value` or `claimed`.
 *
 * @param proc   CbProc descriptor — `state` cast to `CbBrakeState*`.
 *               `inCh` = BRAKE_BUS.  `cfg` not used.
 * @param value   Not modified.
 * @param claimed Not modified.
 * @param owner   Not used.
 *
 * @cbproc cb_brake_fn  state=CbBrakeState
 */
void cb_brake_fn(CbProc* proc, uint16_t& value, bool& claimed);

/**
 * @brief Reverse-brake merger — compute and commit BRAKE_BUS.
 *
 * @details Reads `value` (post-ramp bipolar, vehicle speed proxy) and
 *   `proc->inValue` (THROTTLE_BUS, raw stick).  Computes reverse-brake
 *   force proportional to opposing stick deflection, merges with
 *   CbBrakeState::brakeVal (set by cb_brake_fn this same cycle, scaled
 *   by CbBrakeCfg::brakeScalePct), applies post-brake hold timer, clamps to
 *   CbBrakeCfg::maxBrake.  Also dynamically interpolates dynRampCfg->brakeSteps
 *   so the ramp decelerates faster while brake is held.
 *   Writes result to `proc->outValue`; runner commits to `outCh` = BRAKE_BUS.
 *   Observer: does NOT modify `value` or `claimed`.
 *
 * @param proc   CbProc descriptor — `cfg` = `CbBrakeCfg*`, `state` = `CbBrakeState*`.
 *               `inCh` = THROTTLE_BUS.  `outCh` = BRAKE_BUS.
 * @param value   Not modified (post-ramp position, used as vehicle speed proxy).
 * @param claimed Not modified.
 * @param owner   Not used.
 *
 * @cbproc cb_rev_brake_fn  cfg=CbBrakeCfg  state=CbBrakeState
 */
void cb_rev_brake_fn(CbProc* proc, uint16_t& value, bool& claimed);

// EOF cb_brake.h
