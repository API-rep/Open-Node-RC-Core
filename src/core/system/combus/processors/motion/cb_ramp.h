/******************************************************************************
 * @file  cb_ramp.h
 * @brief CbProc functions — inertia ramps (bipolar and unipolar variants).
 *
 * @details Two variants, both on the logical value of the chain:
 *   - `cb_sym_ramp_fn()` — bipolar, signed around 0, the neutral of a centred channel.
 *     "Symmetric" refers to the bipolar axis, not to the accel/brake rates
 *     (see `CbRampCfg::accelDownSteps` for asymmetric reverse acceleration).
 *   - `cb_uni_ramp_fn()` — unipolar, on a magnitude where 0 = stopped; a negative
 *     target is a stop.  Direction is not encoded in the value — the caller must
 *     track it separately (e.g. DIRECTION_BUS).
 *
 *   The function:
 *   - Reads `value` (target already seeded from CbChain::inCh before proc 0).
 *   - Advances `state->currentPos` toward the target by `accelSteps` (moving
 *     away from neutral) or `brakeSteps` (returning toward neutral) each
 *     `rampTimeMs` tick.  Applies `extBrakeSteps` on top when set externally.
 *   - Writes the filtered position back to `value` — CbChain owns the
 *     final bus write after all procs complete.
 *   - Does NOT set `claimed = true`, so downstream procs may still run.
 *
 *   Multi-instance: one step per axis, with its own `CbRampState` (the builder
 *   gives each step its own state; zero-initialised, the first call starts at 0).
 *
 *   In a chain (`.cbchain`), the steering of the dumper:
 *   @code
 *     - ramp:
 *         fn: cb_sym_ramp_fn
 *         cfg: { rampTimeMs: 20, accelSteps: 1638, brakeSteps: CbusNeutral, neutralBand: 0 }
 *   @endcode
 *****************************************************************************/
#pragma once

#include <struct/combus_proc_struct.h>  // CbProc, CbProcFn
#include <stdint.h>


// =============================================================================
// 1. CONFIG STRUCT
// =============================================================================

/**
 * @brief Static configuration for a bipolar inertia ramp CbProc.
 *
 * @details Assigned to `CbProc::cfg` (as `const void*`); cast back to
 *   `const CbRampCfg*` inside `cb_sym_ramp_fn()`.
 *
 *   `cb_sym_ramp_fn` operates symmetrically around 0, the logical neutral of a
 *   centred channel.  Accel and brake step rates may differ.  The steps are sizes
 *   of the logical value (a step of `CbusNeutral` reaches the target in one tick).
 *
 *   Multi-instance: one step per axis that needs inertia (the steering, the dump of
 *   the dumper: `STEERING_STICK` → `STEERING_BUS`, `DUMP_STICK` → `DUMP_BUS`).
 */
struct CbRampCfg {
	uint16_t rampTimeMs;                    ///< Default period between ramp steps (ms).
	uint16_t accelSteps;                    ///< ComBus units per step when moving away from neutral (both directions if accelDownSteps == 0).
	uint16_t accelDownSteps = 0u;           ///< ComBus units per step when moving in the NEGATIVE direction away from neutral.
											///<   0 = symmetric (falls back to accelSteps).
	int16_t extAccelSteps = 0;              ///< Live accel modifier (signed). Written each cycle by a preceding proc.
											///<   Positive = boost; negative = damp.
											///<   cb_sym_ramp_fn applies  max(1, accelSteps + extAccelSteps)
											///<   as the effective acceleration step.
	uint16_t brakeSteps;                    ///< ComBus units per step when moving toward neutral (coasting baseline).
	int16_t extBrakeSteps = 0;              ///< Live brake modifier (signed). Written each cycle by a preceding proc.
											///<   Positive = increase braking; negative = decrease.
											///<   cb_sym_ramp_fn applies  max(1, brakeSteps + extBrakeSteps)
											///<   as the effective deceleration step.
	uint16_t neutralBand;                   ///< Logical units around 0 treated as zero (0 = no dead-band).
	bool     resetRamp = false;             ///< Set by a preceding proc (e.g. on a gear change).
											///<   cb_sym_ramp_fn resets the ramp timer and clears this flag.
											///<   currentPos is preserved — continuity of position across the reset.
};


// =============================================================================
// 2. STATE STRUCT
// =============================================================================

/**
 * @brief Mutable runtime state for a ramp CbProc.
 *
 * @details Written exclusively by the ramp functions.
 *   Zero-initialised by default construction — `started == false` triggers a
 *   self-init at 0 (the neutral, or stopped) on the first call.
 *   Do NOT use `currentPos == 0` as sentinel — 0 is a valid position (the neutral).
 */
struct CbRampState {
	int32_t           currentPos;       ///< Current inertial position, signed: 0 = stopped.
	uint32_t          lastUpdateMs;     ///< millis() timestamp of last ramp step.
	bool              started;          ///< False until the first call has set the start position.
};


// =============================================================================
// 3. PUBLIC API
// =============================================================================

/**
 * @brief Bipolar inertia ramp — assigned to `CbProc::fn`.
 *
 * @details Matches the `CbProcFn` signature.  Self-inits on first call when
 *   `!state->started` (snaps to CbusNeutral, starts the timer).
 *   Reads the target from `value`; writes the filtered position back.
 *   Accel and brake step rates may be different (see `CbRampCfg`).
 *   Does not set `claimed`.
 *
 * @param proc    CbProc descriptor — `cfg` cast to `CbRampCfg*`,
 *                `state` cast to `CbRampState*`.  Neither may be nullptr.
 * @param value   Channel value (in/out) — target on entry; ramped position on return.
 * @param claimed Not modified — downstream procs continue after this one.
 * @param chainOwner  Not used — ramp is self-contained (reads/writes through `value` only).
 *
 * @cbproc cb_sym_ramp_fn  cfg=CbRampCfg  state=CbRampState
 */
void cb_sym_ramp_fn(CbProc* proc, int32_t& value, bool& claimed);

/**
 * @brief Unipolar inertia ramp — magnitude domain [0..CbusMaxVal], 0 = stopped.
 *
 * @details Variant of `cb_sym_ramp_fn` for channels where direction has already
 *   been extracted.  Differences vs bipolar variant:
 *   - Self-init snaps to 0 (stopped), not CbusNeutral.
 *   - `neutralBand`: target snapped to 0 when `target <= neutralBand`
 *     (small deadzone near zero prevents creep on stick release).
 *   - No `accelDownSteps` path — magnitude has no negative direction concept.
 *   - `extBrakeSteps` / `extAccelSteps` modifiers still apply.
 *   - Does not set `claimed`.
 *
 * @param proc    CbProc descriptor — `cfg` cast to `CbRampCfg*`,
 *                `state` cast to `CbRampState*`.  Neither may be nullptr.
 * @param value   Channel value (in/out) — magnitude target on entry; ramped magnitude on return.
 * @param claimed Not modified.
 * @param chainOwner  Not used.
 *
 * @cbproc cb_uni_ramp_fn  cfg=CbRampCfg  state=CbRampState
 */
void cb_uni_ramp_fn(CbProc* proc, int32_t& value, bool& claimed);

// EOF cb_ramp.h
