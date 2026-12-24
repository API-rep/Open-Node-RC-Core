/******************************************************************************
 * @file  traction.h
 * @brief The traction block of the traction module: the wheels, at the simulation stage.
 *
 * @details A block holds the whole `simulation` stage of the chain `traction`, run
 *   after the chains of its stage.  It never touches the bus: the runner fills `TractionIo`
 *   from the buses its chain binds (`reads:`), calls `traction_update()`, then writes the fields
 *   back (`writes:`).
 *
 *   The wheels have inertia, as a heavy machine has.  Their speed moves towards the target,
 *   one step every `stepMs`:
 *   - the target is the demand of the stick, or the speed the cruise control holds when it is
 *     greater in its way; in a sub-gear the stick spans the speed up to the ceiling of the
 *     sub-gear (the whole stick: the ceiling), and nothing goes beyond it;
 *   - the brake cuts the target: the bus at its maximum asks for a stop;
 *   - the target asks for more in the same way: the pull, from the engine (`drivetrain.h`).
 *     `accelStep` in the sixth at the peak torque, multiplied by the gear (a low gear pulls
 *     harder), by the torque at the engine speed, by the converter at a low speed, by the demand
 *     (a part of it pulls less, never below a quarter) and by the pull of a sub-gear.  None during
 *     a shift (the gear is 0): the machine rolls;
 *   - it asks for less, or the other way: the speed falls by `coastStep`, more in a low gear (the
 *     engine brake, `engineBrakePermil` at the first gear), plus up to `brakeStep` as the brake
 *     rises; it crosses zero only to go the other way.
 *   The mass divides the steps: twice the mass, twice the time to move.
 *   The gear and the engine speed are those of the previous loop (the engine chain, the snapshot).
 *   The direction told is the one the wheels go, 0 within the stop band.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include "drivetrain.h"   // Drivetrain



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief The drivetrain, the inertia of the wheels, in the units of the bus (one side is CbusSide).
 */

struct TractionCfg {
	Drivetrain drivetrain = Drivetrain::VOLVO_A60H;   ///< The profile of the engine and of the gearbox (drivetrain.h).
	uint16_t stopBand;    ///< A speed of this size or less counts as stopped.
	uint16_t stepMs;      ///< Period of one step of inertia, in ms.
	uint16_t accelStep;   ///< Speed gained per step in the sixth, at the peak torque and the full demand.
	uint16_t coastStep;   ///< Speed lost per step when the demand asks for less (free wheel, in the sixth).
	uint16_t brakeStep;   ///< More speed lost per step at the full brake.
	uint16_t massPct;     ///< The mass, 100 = 1.0: every step is divided by it.
	uint16_t engineBrakePermil = 1000u;   ///< The engine brake: the free wheel grows by this share in the first gear, less in the higher ones. Sound.
};


/**
 * @brief The speed of the wheels, and when its last step was made.
 */

struct TractionState {
	int32_t  speed;          ///< The speed of the wheels, signed.
	uint32_t lastStepMs;     ///< Hour of the last step, valid once started.
	bool     started;        ///< The first call has taken the demand as the speed.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct TractionIo {
	int32_t demand;      ///< The demand of the stick as the body left it, signed.
	int32_t brake;       ///< The pedal and the brake of a reversal, in the units of the brake bus.
	int32_t gear;        ///< The gear engaged, 1 to N; 0 during a shift (the previous loop).
	int32_t rpm;         ///< The engine speed (the previous loop).
	int32_t cruise;      ///< The speed the cruise control holds, signed; 0 = off (the previous loop).
	int32_t sub;         ///< The sub-gear: 0 = none, 1 to 3 (the previous loop).
	int32_t wheels;      ///< What the wheels get.
	int32_t direction;   ///< The direction the machine goes: -1, 0, +1.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The wheels follow the target with inertia and the pull of the engine; the direction is the one they go.
 *
 * @cbblock traction_update  cfg=TractionCfg  state=TractionState  io=TractionIo
 * @reads   demand  brake  gear  rpm  cruise  sub
 * @writes  wheels  direction
 *
 * @param cfg    The inertia, the engine brake.
 * @param state  The speed of the wheels.
 * @param io     The demand, the brake, the gear, the engine speed, the cruise, the sub-gear; the wheels and the direction.
 */

void traction_update(const TractionCfg& cfg, TractionState& state, TractionIo& io);

// EOF traction.h
