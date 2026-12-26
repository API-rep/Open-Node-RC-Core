/******************************************************************************
 * @file  cb_timeout.h
 * @brief CbProc — writes a value once a condition has held for a given time.
 *
 * @details One processor, `cb_timeout_fn`, for every "after X minutes of this, do that":
 *   the sleep timeout (IDLE becomes SLEEPING after 15 min).  It works on the pipeline `value` of
 *   its chain:
 *
 *   - the time counts while the lever is true (`proc->inValue`; no `inCh` = always true) AND the
 *     pipeline `value` is `from` (any value when `from` is not given);
 *   - a lever that falls, or a `value` that is no longer `from`, restarts the time from zero;
 *   - nothing counts when `value` is already `to`;
 *   - when `timeoutMs` has passed, `value` becomes `to`;
 *   - `timeoutMs` at 0 turns the timeout off: nothing ever counts (a machine that must never
 *     fall asleep by itself, a conveyor).
 *
 *   `to` and `from` are plain values.  To name a run level in a config, cast it:
 *   `.to = static_cast<int32_t>(RunLevel::SLEEPING)`.
 *
 *   @code
 *     // a lever that falls after 2 min of rest
 *     { .inCh = INPUTS_SAFE_INIT, .fn = cb_timeout_fn,
 *       .cfg = { .timeoutMs = 120000, .to = 0 } }
 *     // sleep timeout, in the run-level chain: IDLE for 15 min → SLEEPING
 *     { .fn = cb_timeout_fn,
 *       .cfg = { .timeoutMs = 900000, .to = static_cast<int32_t>(RunLevel::SLEEPING),
 *                .from = static_cast<int32_t>(RunLevel::IDLE) } }
 *   @endcode
 ******************************************************************************/
#pragma once

#include <optional>
#include <struct/combus_proc_struct.h>   // CbProc


// =============================================================================
// 1. CONFIG
// =============================================================================

/**
 * @brief Config of the timeout: delay, value to write, value it counts in.
 */
struct CbTimeoutCfg {
	uint32_t               timeoutMs;                  ///< How long the condition must hold, in ms.  0 = off: never.
	int32_t                to;                         ///< The value written when the time is over.
	std::optional<int32_t> from = std::nullopt;        ///< The value of the chain the time counts in.  nullopt = any.
};


// =============================================================================
// 2. STATE
// =============================================================================

/**
 * @brief State of the timeout: delay running or not, and its start.
 *
 * @details Zero-init is valid: no window is open.  One instance per CbProc.
 */
struct CbTimeoutState {
	bool     counting = false;   ///< The window is open: the lever is true and the value is `from`.
	uint32_t startMs  = 0u;      ///< Start of the window, valid while `counting`.
};


// =============================================================================
// 3. PUBLIC API
// =============================================================================

/**
 * @brief Writes a value after a delay.
 *
 * @details The time counts while the lever is true AND the pipeline `value` is `cfg->from`
 *   (any value when `from` is not given).  A change of either restarts it from zero.  Nothing
 *   counts when `value` is already `cfg->to`.  When `timeoutMs` has passed, `value` becomes
 *   `cfg->to`.  Never claims the chain.  The window is a flag and a start (`cb_now_ms()`), safe
 *   across the wrap of `millis()`.
 *
 * @param proc     CbProc descriptor.  `cfg` = CbTimeoutCfg*, `state` = CbTimeoutState*.
 * @param value    Pipeline value (in/out) — set to `cfg->to` when the time is over.
 * @param claimed  Not modified.
 *
 * @cbproc cb_timeout_fn  cfg=CbTimeoutCfg  state=CbTimeoutState
 */
void cb_timeout_fn(CbProc* proc, int32_t& value, bool& claimed);


// EOF cb_timeout.h
