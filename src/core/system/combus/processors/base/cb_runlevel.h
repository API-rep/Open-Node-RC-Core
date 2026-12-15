/******************************************************************************
 * @file  cb_runlevel.h
 * @brief CbProc — RunLevel setters (continuous + edge-triggered variants), hold and timeout.
 *
 * @details Two setter functions are provided, both sharing the same
 *   `CbRunlevelCfg` (high/low/claim) but differing in WHEN they write:
 *
 *   - cb_runlevel_fn (continuous / stateless):
 *       Writes `value` to `cfg->high` or `cfg->low` on EVERY cycle, depending
 *       on the lever state.  No state required.  Use when the lever must
 *       keep the channel pinned to a value as long as the condition holds
 *       (e.g. failsafe: while FAILSAFE_HARD=true, force RUNLEVEL=HALT).
 *
 *   - cb_runlevel_once_fn (edge-triggered / stateful):
 *       Writes `value` ONLY on a transition of the lever (inValue != prevValue).
 *       Requires a `CbRunlevelOnceState` per instance.  Use when the lever
 *       drives a one-shot transition (e.g. KEY_ACTIVE 0→1 → STARTING, then
 *       leave RUNLEVEL alone so the FSM in main.cpp can progress to RUNNING).
 *
 *   A fourth function, cb_runlevel_timeout_fn, is a timer on the run level: while its lever
 *   stays true (and the run level is `from`, when one is given), it writes `to` once `timeoutMs` has passed.  It is the
 *   idle timeout of a machine (RUNNING to IDLE while the inputs of the operator are at rest).
 *
 *   A third function, cb_runlevel_hold_fn, writes nothing: while the current
 *   run level is the held one (`CbRunlevelHoldCfg::hold`), it claims the
 *   chain, so no later proc can leave it.  Placed first in the runlevel
 *   chain with `hold = HALT`, it makes HALT a state left only by a reboot.
 *
 *   Both variants manipulate the pipeline `value` directly (read-modify-write
 *   pattern), NOT via a side-effect call to `combus_set_analog()`.
 *
 *   Behaviour (shared by both variants, applied only when the variant decides
 *   to act):
 *     - cfg->from set AND value != cfg->from        → no write, no claim
 *     - lever == true  AND cfg->high.has_value()  → value = cfg->high.value()
 *     - lever == false AND cfg->low.has_value()   → value = cfg->low.value()
 *     - if cfg->claim == true AND a write occurred → claimed = true
 *     - if the corresponding branch is std::nullopt → no write, no claim
 *
 *   Typical usage in a dedicated runlevel chain (inCh = RUNLEVEL, outCh = RUNLEVEL):
 *   @code
 *     // failsafe instance — continuous: forces HALT while FAILSAFE_HARD=true
 *     { .inCh = FAILSAFE_HARD, .fn = cb_runlevel_fn,
 *       .cfg = { .high = RunLevel::HALT, .low = std::nullopt, .claim = true } }
 *     // runlevel instance — edge-triggered: KEY_ACTIVE 0→1 → STARTING (once)
 *     { .inCh = KEY_ACTIVE, .fn = cb_runlevel_once_fn,
 *       .cfg = { .high = RunLevel::STARTING, .low = RunLevel::TURNING_OFF, .claim = false } }
 *   @endcode
 ******************************************************************************/
#pragma once

#include <optional>
#include <defs/machines_defs.h>         // RunLevel
#include <struct/combus_proc_struct.h>   // CbProc


// =============================================================================
// 1. CONFIG
// =============================================================================

/**
 * @brief Static configuration for the RunLevel setter processors.
 *
 * @details `high` and `low` are independent — either may be std::nullopt to
 *   disable that branch.  When the lever selects a branch whose value is
 *   nullopt, the proc performs no write and does not claim the chain.
 */
struct CbRunlevelCfg {
	std::optional<RunLevel> high;   ///< Value to write when lever == true.  nullopt = no write.
	std::optional<RunLevel> low;    ///< Value to write when lever == false. nullopt = no write.
	bool                     claim; ///< Claim the chain when a write actually occurred.
	std::optional<RunLevel> from = std::nullopt;   ///< Acts only while the run level is this one.  nullopt = any.
};

/**
 * @brief Static configuration for the RunLevel hold processor.
 */
struct CbRunlevelHoldCfg {
	RunLevel hold;   ///< Run level held: once reached, the chain is claimed every cycle.
};

/**
 * @brief Static configuration for the RunLevel timeout processor.
 */
struct CbRunlevelTimeoutCfg {
	uint32_t                timeoutMs;                  ///< How long the lever must stay true, in ms.
	RunLevel                to;                         ///< The run level written when the time is over.
	std::optional<RunLevel> from = std::nullopt;        ///< The run level the time counts in.  nullopt = any.
};


// =============================================================================
// 2. STATE (edge-triggered and timeout variants)
// =============================================================================

/**
 * @brief Mutable runtime state for the edge-triggered RunLevel setter.
 *
 * @details Zero-init is valid — `prevValue = 0` means "no prior lever state".
 *   Assign one instance per CbProc that uses `cb_runlevel_once_fn`.
 */
struct CbRunlevelOnceState {
	uint16_t prevValue = 0u;   ///< Previous lever reading (0 or non-zero).
};

/**
 * @brief Mutable runtime state for the RunLevel timeout processor.
 *
 * @details Zero-init is valid: no window is open.  One instance per CbProc.
 */
struct CbRunlevelTimeoutState {
	bool     counting = false;   ///< The window is open: the run level is `from` and the lever is true.
	uint32_t startMs  = 0u;      ///< Start of the window, valid while `counting`.
};


// =============================================================================
// 3. PUBLIC API
// =============================================================================

/**
 * @brief Continuous (stateless) RunLevel setter processor function.
 *
 * @details Reads the lever state from `proc->inValue` (injected by the runner
 *   from the configured `inCh`).  Writes `value` to `cfg->high` or `cfg->low`
 *   on EVERY cycle depending on the lever.  Sets `claimed = true` when
 *   `cfg->claim` is true AND a write actually occurred.
 *
 * @param proc     CbProc descriptor.  `cfg` = CbRunlevelCfg*.  No state used.
 * @param value    Pipeline value (in/out) — modified when the selected branch is defined.
 * @param claimed  Set to `true` when `cfg->claim` is true and a write occurred.
 *
 * @cbproc cb_runlevel_fn  cfg=CbRunlevelCfg  stateless
 */
void cb_runlevel_fn(CbProc* proc, int32_t& value, bool& claimed);


/**
 * @brief Edge-triggered (stateful) RunLevel setter processor function.
 *
 * @details Reads the lever state from `proc->inValue`.  Compares it to
 *   `state->prevValue`:
 *     - No transition (inValue == prevValue) → no write, no claim, exit.
 *     - Transition detected (inValue != prevValue) → apply the same logic
 *       as `cb_runlevel_fn` (write cfg->high or cfg->low, claim if requested).
 *   In all cases, `state->prevValue` is updated to `proc->inValue` on exit.
 *
 * @param proc     CbProc descriptor.  `cfg` = CbRunlevelCfg*, `state` = CbRunlevelOnceState*.
 * @param value    Pipeline value (in/out) — modified only on transition.
 * @param claimed  Set to `true` when `cfg->claim` is true and a write occurred.
 *
 * @cbproc cb_runlevel_once_fn  cfg=CbRunlevelCfg  state=CbRunlevelOnceState
 */
void cb_runlevel_once_fn(CbProc* proc, int32_t& value, bool& claimed);


/**
 * @brief RunLevel hold processor function.
 *
 * @details No lever (`inCh` unused).  When the pipeline `value` (seeded from
 *   RUNLEVEL) equals `cfg->hold`, sets `claimed = true`: the remaining procs
 *   are skipped and the run level stays.  Never writes `value`.
 *
 * @param proc     CbProc descriptor.  `cfg` = CbRunlevelHoldCfg*.  No state used.
 * @param value    Pipeline value (in) — read only.
 * @param claimed  Set to `true` when `value` is the held run level.
 *
 * @cbproc cb_runlevel_hold_fn  cfg=CbRunlevelHoldCfg  stateless
 */
void cb_runlevel_hold_fn(CbProc* proc, int32_t& value, bool& claimed);


/**
 * @brief RunLevel timeout processor function.
 *
 * @details The time counts while the lever (`proc->inValue`) is true AND the pipeline `value`
 *   is `cfg->from` (any run level when `from` is not given).  A change of either restarts it from
 *   zero: a lever that falls, or a run level that is not `from` any more (the time never counts in
 *   another level, so a machine that has been at rest for long before it reaches `from` starts a
 *   full time).  Nothing counts when `value` is already `cfg->to`.  When `timeoutMs` has passed,
 *   `value` becomes `cfg->to`.  Never claims the chain.  The window is a flag and a
 *   start (`cb_now_ms()`), safe across the wrap of `millis()`.
 *
 * @param proc     CbProc descriptor.  `cfg` = CbRunlevelTimeoutCfg*, `state` = CbRunlevelTimeoutState*.
 * @param value    Pipeline value (in/out) — set to `cfg->to` when the time is over.
 * @param claimed  Not modified.
 *
 * @cbproc cb_runlevel_timeout_fn  cfg=CbRunlevelTimeoutCfg  state=CbRunlevelTimeoutState
 */
void cb_runlevel_timeout_fn(CbProc* proc, int32_t& value, bool& claimed);


// EOF cb_runlevel.h