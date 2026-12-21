/******************************************************************************
 * @file  drivetrain.h
 * @brief The drivetrain of the dumper truck: its engine, its gearbox, its sub-gears.
 *
 * @details Pure functions, without state: the blocks of the traction (`traction_update`), of
 *   the engine (`engine_update`) and of the cruise control share them, each one at its own place
 *   in the stack.  The figures are those of the Volvo A60H: a Volvo D16 engine and an Allison
 *   gearbox with a torque converter, six forward gears, 55 km/h in the sixth.
 *
 *   Units: a speed is in the units of the bus, one side (`CbusSide`) being the top speed; an
 *   engine speed is in revolutions per minute; a share is in per mille (1000 = all of it).
 *
 *   - The gears: each one has a ratio, the share of the top speed the wheels reach at
 *     `kRpmAtTop` (the sixth: 1000).  The engine speed in a gear is the speed of the wheels over
 *     that share.  Each gear has its window: below `downRpm` the engine labours, above `upRpm` it
 *     races.  Backwards, two gears of their own, chosen by the sign of the speed: the second
 *     reaches about 55 % of the top speed at the governor.
 *   - The torque: the share of the peak torque at an engine speed, from the curve of the D16:
 *     rising from the idle to the peak, flat, then falling to nothing at the governor.
 *   - The converter: at a low speed it multiplies the torque (1.85 at a stall), up to the speed
 *     where the first gear couples.
 *   - The sub-gears: a ceiling of the speed and a gentler pull, for the slow work.
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. THE FIGURES OF THE MACHINE
// =============================================================================

static constexpr uint8_t  kGearCount    = 6u;      ///< Forward gears.
static constexpr uint8_t  kReverseCount = 2u;      ///< Reverse gears.
static constexpr uint8_t  kSubGearCount = 3u;      ///< Sub-gears of the slow work.

static constexpr int32_t  kIdleRpm      = 700;     ///< The engine at rest.
static constexpr int32_t  kPeakRpm      = 1150;    ///< The start of the peak torque.
static constexpr int32_t  kPeakEndRpm   = 1400;    ///< The end of the flat of the peak torque.
static constexpr int32_t  kRatedRpm     = 1800;    ///< The rated speed: 85 % of the peak torque left.
static constexpr int32_t  kGovernorRpm  = 2100;    ///< The governor: no torque beyond.
static constexpr int32_t  kStallRpm     = 1600;    ///< The engine against a converter that holds the wheels.
static constexpr int32_t  kRpmAtTop     = 1900;    ///< The engine at the top speed, in the sixth.

	/// By hand, the limits of the engine, wider than the windows of the policy of the automatic.
static constexpr int32_t  kHandMinRpm    = 1000;   ///< A gear asked by hand is accepted down to this engine speed...
static constexpr int32_t  kHandMaxRpm    = 2000;   ///< ...and up to this one.
static constexpr int32_t  kHandLabourRpm = 800;    ///< By hand, below it the engine labours: a gear down all the same (beyond the governor: a gear up).



// =============================================================================
// 2. THE GEARS AND THE SUB-GEARS
// =============================================================================

/**
 * @brief One gear: its ratio and its window.
 */

struct GearSpec {
	uint16_t ratioPermil;   ///< The share of the top speed reached at `kRpmAtTop`: 1000 in the sixth.
	uint16_t upRpm;         ///< Above it, the engine races: the next gear.
	uint16_t downRpm;       ///< Below it, the engine labours: a lower gear.
};


/**
 * @brief One sub-gear: a ceiling of the speed, a gentler pull.
 */

struct SubGearSpec {
	uint16_t maxSpeedPermil;   ///< The ceiling of the speed, a share of the top speed.
	uint16_t pullPermil;       ///< The share of the pull left.
};


/** @brief The gears in the way of `speed`: `kGearCount` forwards and at a stop, `kReverseCount` backwards. */
int32_t            drivetrain_gear_count(int32_t speed);

/** @brief The gear `gear` in the way of `speed` (1 to its count); the first for any other value. */
const GearSpec&    drivetrain_gear(int32_t gear, int32_t speed);

/** @brief The sub-gear `sub` (1 to `kSubGearCount`); nullptr for none (0) or another value. */
const SubGearSpec* drivetrain_sub_gear(int32_t sub);



// =============================================================================
// 3. THE PURE FUNCTIONS
// =============================================================================

/**
 * @brief The engine speed in a gear, with the wheels at `speed` (signed or not).
 * @return The revolutions per minute, not bounded: the caller compares it with the window.
 */
int32_t drivetrain_rpm(int32_t gear, int32_t speed);


/**
 * @brief The share of the peak torque at an engine speed, in per mille.
 */
int32_t drivetrain_torque_permil(int32_t rpm);


/**
 * @brief The multiplication of the converter at the wheels' `speed`, in per mille (1000 = none).
 */
int32_t drivetrain_converter_permil(int32_t speed);


/**
 * @brief The gear the box wants, from the speed of the wheels and the demand.
 *
 * @details The playable gears are those whose engine speed sits in their window.  The policy
 *   picks one of them: 0 the lowest (the engine high, the most pull), 1000 the highest (the
 *   engine low, the most economy).  A demand at its extreme (the kick-down) asks for the lowest.
 *   Without any playable gear (a stop, or the wheels beyond every window), the gear whose
 *   window is the closest.
 *
 * @param speed        The speed of the wheels, signed or not.
 * @param demandPermil The share of the demand, 0 to 1000.
 * @param policyPermil The policy, 0 to 1000.
 * @return The gear, 1 to the count of the gears in the way of `speed`.
 */
int32_t drivetrain_wanted_gear(int32_t speed, int32_t demandPermil, int32_t policyPermil);

// EOF drivetrain.h
