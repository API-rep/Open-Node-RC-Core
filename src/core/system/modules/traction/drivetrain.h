/******************************************************************************
 * @file  drivetrain.h
 * @brief The drivetrain of a machine: its engine, its gearbox, its sub-gears, as a profile.
 *
 * @details Pure functions, without state: the blocks of the traction module (`traction_update`,
 *   `engine_update`, `cruise_update`, `subgear_update`) share them, each one at its own place in
 *   the stack.  The figures are not here: a profile gathers an engine, a gearbox and a set of
 *   sub-gears, presets of `src/core/config/drivetrain/`, and a chain names the profile of its
 *   machine type in its configuration (`drivetrain: Drivetrain::VOLVO_A60H`).
 *
 *   Units: a speed is in the units of the bus, one side (`CbusSide`) being the top speed; an
 *   engine speed is in revolutions per minute; a share is in per mille (1000 = all of it).
 *
 *   - The gears: each one has a ratio, the share of the top speed the wheels reach at the
 *     engine speed of the top speed (the top gear: 1000).  The engine speed in a gear is the
 *     speed of the wheels over that share.  Each gear has its window: below `downRpm` the
 *     engine labours, above `upRpm` it races.  Backwards, gears of their own, chosen by the sign
 *     of the speed.
 *   - The torque: the share of the peak torque at an engine speed, from the curve of the engine:
 *     rising from the idle to the peak, flat, falling to the rated speed, then to nothing at the
 *     governor.
 *   - The converter: at a low speed it multiplies the torque (its stall ratio at a stop), up to
 *     the speed where the first gear couples.
 *   - The sub-gears: a ceiling of the speed and a gentler pull, for the slow work.
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. THE PROFILES
// =============================================================================

/**
 * @brief The drivetrains the presets define: a chain names the one of its machine type.
 *
 * @details One value per profile of `src/core/config/drivetrain/drivetrains.cpp`.  A table for
 *   now (decided on 2026-12-23): another mechanism if the project grows.
 */

enum class Drivetrain : uint8_t {
	VOLVO_A60H = 0,   ///< The Volvo A60H: a D16 engine, an Allison gearbox with a converter.
};


	/// The most gears a gearbox may have, forwards or backwards.
static constexpr uint8_t kMaxGears = 8u;


/**
 * @brief An engine: its speeds and the shape of its torque.
 */

struct EngineSpec {
	int32_t  idleRpm;          ///< At rest.
	int32_t  peakRpm;          ///< The start of the peak torque.
	int32_t  peakEndRpm;       ///< The end of the flat of the peak torque.
	int32_t  ratedRpm;         ///< The rated speed.
	int32_t  governorRpm;      ///< The governor: no torque beyond.
	int32_t  stallRpm;         ///< Against a converter that holds the wheels, the stick at its full.
	uint16_t idlePermil;       ///< The torque at the idle, a share of the peak.
	uint16_t ratedPermil;      ///< The torque at the rated speed, a share of the peak.
	int32_t  handMinRpm;       ///< By hand, a gear is accepted down to this engine speed...
	int32_t  handMaxRpm;       ///< ...and up to this one: wider than the windows of the automatic.
	int32_t  handLabourRpm;    ///< By hand, below it the engine labours: a gear down all the same.
};


/**
 * @brief One gear: its ratio and its window.
 */

struct GearSpec {
	uint16_t ratioPermil;   ///< The share of the top speed reached at the engine speed of the top speed.
	uint16_t upRpm;         ///< Above it, the engine races: the next gear.
	uint16_t downRpm;       ///< Below it, the engine labours: a lower gear.
};


/**
 * @brief A gearbox: its gears forwards and backwards, its converter.
 */

struct GearboxSpec {
	uint8_t         gearCount;      ///< Forward gears, at most `kMaxGears`.
	const GearSpec* gears;          ///< The forward gears, the first first.
	uint8_t         reverseCount;   ///< Reverse gears, at most `kMaxGears`.
	const GearSpec* reverses;       ///< The reverse gears, the first first.
	uint16_t        stallPermil;    ///< The multiplication of the converter at a stop (1000 = no converter).
};


/**
 * @brief One sub-gear: a ceiling of the speed, a gentler pull.
 */

struct SubGearSpec {
	uint16_t maxSpeedPermil;   ///< The ceiling of the speed, a share of the top speed.
	uint16_t pullPermil;       ///< The share of the pull left.
};


/**
 * @brief The sub-gears of the slow work.
 */

struct SubGearSet {
	uint8_t            count;   ///< Sub-gears, 0 for none.
	const SubGearSpec* subs;    ///< The sub-gears, the slowest first.
};


/**
 * @brief A drivetrain: an engine, a gearbox, sub-gears, and how they meet the wheels.
 */

struct DrivetrainProfile {
	const EngineSpec*  engine;
	const GearboxSpec* gearbox;
	const SubGearSet*  subGears;
	int32_t            rpmAtTop;   ///< The engine speed at the top speed, in the top gear.
};


/**
 * @brief The profile named `id` (`src/core/config/drivetrain/drivetrains.cpp`); the first one for
 *   an unknown value.
 */
const DrivetrainProfile& drivetrain_profile(Drivetrain id);



// =============================================================================
// 2. THE GEARS AND THE SUB-GEARS
// =============================================================================

/** @brief The gears in the way of `speed`: the forward ones forwards and at a stop, the reverse ones backwards. */
int32_t            drivetrain_gear_count(const DrivetrainProfile& p, int32_t speed);

/** @brief The gear `gear` in the way of `speed` (1 to its count); the first for any other value. */
const GearSpec&    drivetrain_gear(const DrivetrainProfile& p, int32_t gear, int32_t speed);

/** @brief The sub-gear `sub` (1 to the count of the sub-gears); nullptr for none (0) or another value. */
const SubGearSpec* drivetrain_sub_gear(const DrivetrainProfile& p, int32_t sub);



// =============================================================================
// 3. THE PURE FUNCTIONS
// =============================================================================

/**
 * @brief The engine speed in a gear, with the wheels at `speed` (signed or not).
 * @return The revolutions per minute, not bounded: the caller compares it with the window.
 */
int32_t drivetrain_rpm(const DrivetrainProfile& p, int32_t gear, int32_t speed);


/**
 * @brief The share of the peak torque at an engine speed, in per mille.
 */
int32_t drivetrain_torque_permil(const DrivetrainProfile& p, int32_t rpm);


/**
 * @brief The multiplication of the converter at the wheels' `speed`, in per mille (1000 = none).
 */
int32_t drivetrain_converter_permil(const DrivetrainProfile& p, int32_t speed);


/**
 * @brief The gear the box wants, from the speed of the wheels and the demand.
 *
 * @details The playable gears are those whose engine speed sits in their window.  The policy
 *   picks one of them: 0 the lowest (the engine high, the most pull), 1000 the highest (the
 *   engine low, the most economy).  A demand at its extreme (the kick-down) asks for the lowest.
 *   Without any playable gear (a stop, or the wheels beyond every window), the gear whose
 *   window is the closest.
 *
 * @param p            The profile.
 * @param speed        The speed of the wheels, signed or not.
 * @param demandPermil The share of the demand, 0 to 1000.
 * @param policyPermil The policy, 0 to 1000.
 * @return The gear, 1 to the count of the gears in the way of `speed`.
 */
int32_t drivetrain_wanted_gear(const DrivetrainProfile& p, int32_t speed, int32_t demandPermil, int32_t policyPermil);

// EOF drivetrain.h
