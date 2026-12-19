/******************************************************************************
 * @file  traction.h
 * @brief The traction block of the dumper truck: the wheels, at the simulation stage.
 *
 * @details A block holds the whole `simulation` stage of the chain `traction`, run
 *   after the chains of its stage.  It never touches the bus: the runner fills `TractionIo`
 *   from the buses its chain binds (`reads:`), calls `traction_update()`, then writes the fields
 *   back (`writes:`).
 *
 *   The wheels have inertia, as a heavy machine has.  Their speed moves towards the demand,
 *   one step every `stepMs`:
 *   - the demand asks for more in the same way: the speed grows by `accelStep`;
 *   - it asks for less, or the other way: the speed falls by `coastStep` (free wheel), plus up to
 *     `brakeStep` as the brake rises; it crosses zero only to go the other way;
 *   - the brake also cuts the demand: the bus at its maximum asks for a stop.
 *   The mass divides the steps: twice the mass, twice the time to move.
 *   The direction told is the one the wheels go, 0 within the stop band.
 *   The gearbox, the engine speed and the sub-gears come next (WIP Traction, section 6).
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief The inertia of the wheels, in the units of the bus (one side is CbusSide).
 */

struct TractionCfg {
	uint16_t stopBand;    ///< A speed of this size or less counts as stopped.
	uint16_t stepMs;      ///< Period of one step of inertia, in ms.
	uint16_t accelStep;   ///< Speed gained per step when the demand asks for more.
	uint16_t coastStep;   ///< Speed lost per step when the demand asks for less (free wheel).
	uint16_t brakeStep;   ///< More speed lost per step at the full brake.
	uint16_t massPct;     ///< The mass, 100 = 1.0: every step is divided by it.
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
	int32_t wheels;      ///< What the wheels get.
	int32_t direction;   ///< The direction the machine goes: -1, 0, +1.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The wheels follow the demand with inertia; the direction is the one they go.
 *
 * @cbblock traction_update  cfg=TractionCfg  state=TractionState  io=TractionIo
 * @reads   demand  brake
 * @writes  wheels  direction
 *
 * @param cfg    The inertia.
 * @param state  The speed of the wheels.
 * @param io     The demand and the brake; the wheels and the direction the block sets.
 */

void traction_update(const TractionCfg& cfg, TractionState& state, TractionIo& io);

// EOF traction.h
