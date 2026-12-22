/******************************************************************************
 * @file  cb_bypass.h
 * @brief CbProc function — conditional bypass gate.
 *
 * @details `cb_bypass_fn()` implements a bypass gate for a CbChain pipeline.
 *
 *   When `proc->inValue[0]` (digital) is nonzero, `claimed` is set to
 *   `true`, skipping all downstream processors.
 *
 *   Optional force value: when `CbProc::cfg` points to `CbBypassCfg` with
 *   `forceValue` set, `value` is overwritten on claim, a logical value like every
 *   value of a chain (signed for a centred channel: 0 is its neutral).
 *   When `cfg = nullptr` or `forceValue = nullopt`, `value` passes through.
 *
 *   In a chain (`.cbchain`):
 *   @code
 *     - hold:                        # a lever claims the chain: nothing behind runs
 *         fn: cb_bypass_fn
 *         in: SOME_LEVER
 *     - park:                        # a lever claims it at a fixed value
 *         fn: cb_bypass_fn
 *         in: SOME_LEVER
 *         cfg: { forceValue: 0 }
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>                  // CbProc, CbProcFn
#include <optional>   // std::optional
#include <stdint.h>


// =============================================================================
// 1. CONFIG STRUCT
// =============================================================================

/**
 * @brief Config for `cb_bypass_fn` — conditional bypass gate.
 *
 * @details `cfg` can be `nullptr` (passthrough mode) or point to this struct.
 *   When `forceValue` is set, `value` is overwritten on claim.
 *   When `forceValue` is nullopt, `value` passes through unchanged.
 *
 *   Examples:
 *     - `cfg = nullptr` : pure claim, value unchanged.
 *     - `cfg = &{ .forceValue = 0 }` : claim + force the logical value 0 (a centred channel: its neutral).
 */
struct CbBypassCfg {
	std::optional<int32_t> forceValue;  ///< If set, the logical value is overwritten on claim (nullopt = passthrough).
	int32_t offsetOnClaim = 0;          ///< Added to the logical value on claim: from the logical value of a centred input to the one of an uncentred output, or back.
};


// =============================================================================
// 2. PUBLIC API
// =============================================================================

/**
 * @brief Conditional bypass gate — assigned to `CbProc::fn`.
 *
 * @details Matches the `CbProcFn` signature.
 *   Sets `claimed = true` when `proc->inValue[0]` is nonzero,
 *   causing all downstream processors to be skipped this cycle.
 *
 *   If `cfg` points to `CbBypassCfg` with `forceValue` set, `value` is
 *   overwritten on claim.  Otherwise, `value` passes through unchanged.
 *
 * @param proc    CbProc descriptor.
 *                `inCh[0]` = condition digital channel (set in config array).
 *                `cfg` = optional `CbBypassCfg*` (nullptr = passthrough mode).
 *                `state` = unused (nullptr).
 * @param value   In: current value.  Out: unchanged OR forceValue (if cfg set).
 * @param claimed Set to `true` when inValue[0] != 0; unchanged otherwise.
 *
 * @cbproc cb_bypass_fn  cfg=CbBypassCfg  stateless
 */
void cb_bypass_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_bypass.h
