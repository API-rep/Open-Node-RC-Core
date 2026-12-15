/******************************************************************************
 * @file  cb_runlevel.h
 * @brief Processors that read or write the run level (STARTING, RUNNING, IDLE, HALT...).
 *
 * @details Five processors, all working on the pipeline `value` of a chain
 *   (read-modify-write, never a side call to `combus_set_analog()`).  They are
 *   built to sit in the run-level chain (`inCh` = lever, chain value = RUNLEVEL),
 *   except the release one, which sits in the chain of a lever.
 *
 *   | Processor               | What it does                                              |
 *   |-------------------------|-----------------------------------------------------------|
 *   | cb_runlevel_fn          | While the lever is true (false), forces a run level.      |
 *   | cb_runlevel_once_fn     | Same, but only at the moment the lever changes.           |
 *   | cb_runlevel_hold_fn     | Freezes the run level once a given one is reached.        |
 *   | cb_runlevel_timeout_fn  | Moves to another run level after a delay (idle timeout).  |
 *   | cb_runlevel_release_fn  | Puts a lever (the key) back to 0 in some run levels.      |
 *
 *   Rules of the two setters (`cb_runlevel_fn`, `cb_runlevel_once_fn`):
 *     - cfg->from set AND value != cfg->from        → no write, no claim
 *     - lever == true  AND cfg->high.has_value()  → value = cfg->high.value()
 *     - lever == false AND cfg->low.has_value()   → value = cfg->low.value()
 *     - cfg->claim == true AND a write occurred   → claimed = true
 *     - the chosen branch is std::nullopt         → no write, no claim
 *
 *   Typical usage in the run-level chain (inCh = RUNLEVEL, outCh = RUNLEVEL):
 *   @code
 *     // failsafe — continuous: forces HALT while FAILSAFE_HARD=true
 *     { .inCh = FAILSAFE_HARD, .fn = cb_runlevel_fn,
 *       .cfg = { .high = RunLevel::HALT, .low = std::nullopt, .claim = true } }
 *     // start — once: KEY_ACTIVE 0→1 → STARTING
 *     { .inCh = KEY_ACTIVE, .fn = cb_runlevel_once_fn,
 *       .cfg = { .high = RunLevel::STARTING, .low = std::nullopt, .claim = false } }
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
 * @brief Config of the setters: run level to write per lever state.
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
 * @brief Config of the hold: run level to freeze.
 */
struct CbRunlevelHoldCfg {
	RunLevel hold;   ///< Run level held: once reached, the chain is claimed every cycle.
};

/**
 * @brief Config of the release: run levels that reset the lever.
 */
struct CbRunlevelReleaseCfg {
	uint16_t levels;   ///< The run levels that release the lever: bit n is `RunLevel` n (IDLE = bit 0).
};

/**
 * @brief Config of the timeout: delay, target level, level it counts in.
 */
struct CbRunlevelTimeoutCfg {
	uint32_t                timeoutMs;                  ///< How long the lever must stay true, in ms (no lever channel: always true).
	RunLevel                to;                         ///< The run level written when the time is over.
	std::optional<RunLevel> from = std::nullopt;        ///< The run level the time counts in.  nullopt = any.
};


// =============================================================================
// 2. STATE (edge-triggered and timeout variants)
// =============================================================================

/**
 * @brief State of the once setter: previous lever value.
 *
 * @details Zero-init is valid — `prevValue = 0` means "no prior lever state".
 *   Assign one instance per CbProc that uses `cb_runlevel_once_fn`.
 */
struct CbRunlevelOnceState {
	uint16_t prevValue = 0u;   ///< Previous lever reading (0 or non-zero).
};

/**
 * @brief State of the timeout: delay running or not, and its start.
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
 * @brief Forces a run level while the lever holds (level trigger).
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
 * @brief Forces a run level once, on a lever edge (edge trigger).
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
 * @brief Freezes the run level once it is reached (HALT).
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
 * @brief Changes the run level after a delay (idle timeout).
 *
 * @details The time counts while the lever (`proc->inValue`; always true when the step has no
 *   `inCh`) is true AND the pipeline `value`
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


/**
 * @brief Resets a lever in some run levels (key consumed).
 *
 * @details The secondary input is the run level (`inCh` = RUNLEVEL).  While it is one of
 *   `cfg->levels`, the pipeline `value` (the lever of the chain, the key) is put back to 0.  Never
 *   claims the chain.  A lever that has just been raised in the same cycle is not touched: the
 *   processor that raised it claims the chain, and this one comes after it.
 *
 * @param proc     CbProc descriptor.  `cfg` = CbRunlevelReleaseCfg*, `inCh` = RUNLEVEL.  No state.
 * @param value    Pipeline value (in/out) — set to 0 while the run level is one of the set.
 * @param claimed  Not modified.
 *
 * @cbproc cb_runlevel_release_fn  cfg=CbRunlevelReleaseCfg  stateless
 */
void cb_runlevel_release_fn(CbProc* proc, int32_t& value, bool& claimed);


// EOF cb_runlevel.h