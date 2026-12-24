/******************************************************************************
 * @file simulation_presets.h
 * @brief Ready-made GearShiftProfile and CbRampCfg presets.
 *
 * @details The MotionConfig presets are gone: the traction of a machine is its chains
 *   (`.cbchain`) and their blocks.  Only the GearShiftProfile (section 3) and CbRampCfg
 *   (section 4) presets are kept here.
 *****************************************************************************/
#pragma once

#include <iterator>                         // std::size

#include <core/system/combus/processors/modules/gear/gear_struct.h>      // GearShiftProfile, GearStepCfg, SubGearStepCfg
#include <core/system/combus/processors/motion/cb_ramp.h>    // CbRampCfg
#include <core/system/combus/combus_res.h>  // CbusMaxVal, CbusNeutral, pctToCbus


// =============================================================================
// 3. VIRTUAL GEARBOX PRESETS  (GearShiftProfile — speed-threshold shift FSM)
// =============================================================================

/**
 * @brief Virtual 6-speed gearbox preset — Volvo D16J engine (A60H ADT).
 *
 * @details Calibrated against the Volvo D16J operating band (~700–2100 RPM).
 *   Assign via `kDumperTruckGearShift` in `dumper_truck_motion.h`.  Read only by the sound
 *   profile now (`SOUND_ENABLED`): the gearbox of the dumper is the engine block of the traction
 *   module (`core/config/drivetrain/` holds the ratios it uses); to be retired with the
 *   sound rework.
 *
 *   gear[0].downShift = 700 — idle RPM floor (a repurposed field of the old gear FSM).
 *   upShift thresholds from real-vehicle data.
 *   maxRpm = gear[5].upShift = 2100 (D16J ceiling).
 *
 *   Gear ratios (Volvo A60H / D16J-F + Allison AT4500):
 *     4.00 / 2.68 / 2.01 / 1.35 / 1.00 / 0.67
 *   gearRatio ‰ = round(0.67 / boxRatio × 1000):
 *     168 / 250 / 333 / 496 / 670 / 1000
 *
 *   downShiftBraking values are +150 RPM above coasting downShift — tune on hardware.
 *   shiftGuardMs = 0 — guard disabled; downshifts are immediate (guard introduced
 *     un-natural delayed downshifts at deceleration, causing gear 3+ re-entry on restart).
 */
static constexpr GearStepCfg kVolvoD16J_steps[] = {
    //  upShift  downShift  downShiftBraking  rampTime  gearRatio ‰
    {     1750,        700,                0,         5,       168 },  // gear 1 — 4.00:1  downShift = idle RPM floor
    {     1750,       1100,             1250,         9,       250 },  // gear 2 — 2.68:1
    {     1800,       1150,             1300,        22,       333 },  // gear 3 — 2.01:1
    {     1800,       1150,             1300,        49,       496 },  // gear 4 — 1.35:1
    {     1850,       1200,             1350,       114,       670 },  // gear 5 — 1.00:1  (direct)
    {     2100,       1200,             1350,       225,      1000 },  // gear 6 — 0.67:1  (overdrive); upShift = maxRpm
};

///< Sub-gear steps: ramp times and speed ceilings.
///< RPM (sound) flows freely from stick in all steps (MICROSPEED default).
///< maxSpeedPct caps the wheel speed output (subgear-speed proc in TRACTION chain).
///< Cruise-control mode (hold+nudge) is toggled via CbSubGearCruiseCfg in proc dynCfg — not here.
static constexpr SubGearStepCfg kVolvoD16J_subSteps[] = {
    //  rampTime  maxSpeedPct
    {  500,   20 },  // sub-1: slow crawl    — 20 % of max speed
    {  300,   40 },  // sub-2: medium crawl  — 40 % of max speed
    {  150,   60 },  // sub-3: fast crawl    — 60 % of max speed
};

static constexpr GearShiftProfile kGearShift_VolvoD16J {
    .gearCount         = uint8_t(std::size(kVolvoD16J_steps)),
    .gear              = kVolvoD16J_steps,
    .shiftGuardMs      = 0u,
    .subGearCount      = uint8_t(std::size(kVolvoD16J_subSteps)),
    .subGear           = kVolvoD16J_subSteps,
    .upshiftDampMs     = 500u,          ///< Freeze duration — rampTimeMs = UINT16_MAX during this window; tune on hardware.
};


// =============================================================================
// 4. RAMP PRESETS  (CbRampCfg — single-axis inertia ramp for hydraulics / steering)
// =============================================================================

/**
 * @brief Ramp preset for the Volvo A60H dump actuators.
 *
 * @details Conservative: 20 ms period, 1 % per step.
 *   Brake is faster than accel — actuator returns quicker when stick released.
 */
static constexpr CbRampCfg kDump_HeavyRamp {
    .rampTimeMs  = 20u,            ///< 20 ms between steps — smooth, no jerk.
    .accelSteps  = pctToCbus(1),   ///< ~1 % per step extending  (~2 s full travel).
    .brakeSteps  = pctToCbus(2),   ///< ~2 % per step retracting (~1 s full travel).
    .neutralBand = 0u,             ///< No extra dead-band (upstream input device handles it).
};

/**
 * @brief Ramp preset for the Volvo A60H steering actuator.
 *
 * @details Mirrors `kSteer_Electric_heavyRamp` from MotionRamp but as a
 *   CbRampCfg for the cb_ramp proc.  Symmetric at 2 % per step.
 */
static constexpr CbRampCfg kSteer_HeavyRamp {
    .rampTimeMs  = 30u,            ///< 30 ms between steps.
    .accelSteps  = pctToCbus(2),   ///< ~2 % per step in both directions.
    .brakeSteps  = pctToCbus(2),   ///< Symmetric centering rate.
    .neutralBand = 0u,             ///< No extra dead-band (upstream input device handles it).
};


// EOF simulation_presets.h
