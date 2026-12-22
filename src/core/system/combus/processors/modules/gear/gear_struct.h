/*!****************************************************************************
 * @file  gear_struct.h
 * @brief The old virtual gearbox: its shift threshold profile, kept for the sound profile.
 *
 * @details What is left of the old gear module (its processors `cb_gear`, `gear_fsm`, archived,
 *   were retired on 2026-12-22: the gearbox of a machine is now its engine block).  Only the
 *   profile stays, read by the sound profile of the dumper (`dumper_truck_sound.cpp`, under
 *   `SOUND_ENABLED`): GearStepCfg / SubGearStepCfg / GearShiftProfile.  The sound will read
 *   `GEAR_BUS` and `ENGINE_RPM_BUS` instead: to be retired with the sound rework
 *   (`doc/deferred_features.md`, SoundDevice).
 *****************************************************************************/
#pragma once

#include <stdint.h>


// =============================================================================
// 1. GEAR SHIFT PROFILE  (shared between FSM and motion presets)
// =============================================================================

/**
 * @brief Threshold and inertia config for one virtual gear.
 *
 * @details `upShift` is the RPM at which the FSM transitions from this gear to
 *   the next.  `downShift` / `downShiftBraking` are the thresholds below which
 *   the FSM drops back one gear (coasting / braking respectively).
 *   Hysteresis requirement: `upShift > downShift` — prevents gear hunting.
 *
 *   `gearRatio` (in ‰) encodes the mechanical gear ratio relative to top gear:
 *   `gearRatio = round(topBoxRatio / thisBoxRatio × 1000)`.
 *   `gear_ratio_fn` applies: `value = value × gearRatio / 1000`.
 *   gear[last].gearRatio = 1000 (direct drive / 1:1 reference).
 *   `maxRpm` of the profile equals the last gear's `upShift` by convention.
 */
struct GearStepCfg {
	int16_t  upShift;           ///< RPM threshold to upshift from this gear (= maxRpm for last gear).
	int16_t  downShift;         ///< RPM threshold to downshift to this gear (coasting).
	int16_t  downShiftBraking;  ///< RPM threshold to downshift to this gear (braking — higher → earlier).
	uint16_t rampTime;          ///< Inertia ramp duration (ms) — written to CbRampCfg::rampTimeMs via dynCfg.
	uint16_t gearRatio;         ///< Gear ratio in ‰ — gear_ratio_fn scales: value × gearRatio / 1000.
};

/**
 * @brief Config for one sub-gear step.
 *
 * @details Index 0 = slowest crawl, index N-1 = fastest crawl.
 *   `maxSpeedPct` caps the wheel speed output via the `subgear-speed` proc.
 *   RPM (sound) flows freely from stick by default.
 *
 */
struct SubGearStepCfg {
	uint16_t rampTime;    ///< Inertia ramp duration (ms) for this sub-gear.
	uint8_t  maxSpeedPct; ///< Wheel speed ceiling as % of full-range max speed (0–100).
};

/**
 * @brief Speed-threshold profile for a virtual N-speed gearbox FSM.
 *
 * @details All speed values are in RPM units.
 *   `gear[n]` covers the (n+1)-th gear (0-based index).
 *   `gear[n].upShift` is the RPM threshold to shift from gear n+1 to n+2.
 *   `gear[gearCount-1].upShift` is the maximum RPM (scaling reference).
 *   Hysteresis requirement: `gear[n].upShift > gear[n].downShift`.
 *
 *   Presets are declared `constexpr` in `simulation_presets.h` and exposed
 *   via vehicle aliases (`*_motion.h`).
 */
struct GearShiftProfile {
	uint8_t               gearCount;    ///< Number of active gears (= std::size(gear[])).
	const GearStepCfg*    gear;         ///< Per-gear config — array[gearCount].
	uint16_t              shiftGuardMs; ///< Minimum interval between consecutive single-step shifts (ms); 0 = disabled.

	uint8_t               subGearCount; ///< Number of sub-gears in gear 1 (0 = sub-gear disabled).
	const SubGearStepCfg* subGear;      ///< Per-sub-gear config — array[subGearCount]; nullptr when subGearCount == 0.

	uint16_t upshiftDampMs    = 1000u;     ///< Duration of ramp freeze on upshift (ms). 0 = disabled.
};

// EOF gear_struct.h
