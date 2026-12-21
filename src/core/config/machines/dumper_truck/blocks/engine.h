/******************************************************************************
 * @file  engine.h
 * @brief The engine block of the dumper truck: the gearbox, the engine speed, the load.
 *
 * @details A block holds the `simulation` stage of the chain `engine`.  It never touches the
 *   bus: the runner fills `EngineIo` from the buses its chain binds, calls `engine_update()`,
 *   then writes the fields back.  The wheels, the cruise speed and the brake are those of the
 *   previous loop (the snapshot); the stick is the one of this loop.
 *
 *   What it tells, and what the sound makes of it:
 *   - the gear engaged, 1 to 6, and 0 while a shift is under way (the clutch is open, the pull
 *     is cut): the sound hears the shift, the traction cuts the pull;
 *   - the engine speed in revolutions per minute, never below the idle; it follows its target
 *     with an inertia of its own (`rpmRise`, `rpmFall`): the sound hears the fall of a shift;
 *   - the load, the share of the engine that works, in the units of the bus: the volume, the
 *     knock, the turbo; at 0 with the engine speed high, the engine brake.
 *
 *   The gear: the box follows the gear it wants (`drivetrain_wanted_gear()`): one gear at a time
 *   upwards, straight to the gear wanted downwards, and no new choice of the policy within
 *   `guardMs` of the last shift.  An engine that races, or labours, shifts at once.  At a stop,
 *   the first gear, without a shift.
 *   The engine speed: the one of the gear at the speed of the wheels; at a low speed, the
 *   converter lets it rise with the demand, up to the stall.  During a shift it falls towards
 *   the speed of the new gear.
 *
 *   The figures marked "sound" are the ones only an ear can set: they wait for the sound module.
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief The policy of the box, the shifts, the inertia of the engine.
 */

struct EngineCfg {
	uint16_t policyPermil   = 500u;   ///< Among the playable gears: 0 the lowest (pull), 1000 the highest (economy).
	uint16_t guardMs        = 1500u;  ///< No new choice of the policy within this time after a shift.
	uint16_t shiftUpMs      = 400u;   ///< The cut of the pull of an upshift. Sound.
	uint16_t shiftDownMs    = 250u;   ///< The cut of the pull of a downshift. Sound.
	uint16_t rpmStepMs      = 20u;    ///< Period of one step of the engine speed.
	uint16_t rpmRise        = 60u;    ///< Engine speed gained per step, at most. Sound.
	uint16_t rpmFall        = 40u;    ///< Engine speed lost per step, at most. Sound.
	uint16_t holdLoadPermil = 300u;   ///< The load at a steady speed, a share of the demand. Sound.
	uint16_t stopBand       = 655u;   ///< A speed of this size or less counts as stopped.
};


/**
 * @brief The gear, the shift under way, the engine speed.
 */

struct EngineState {
	int32_t  gear;          ///< The gear engaged, 1 to 6, valid once started.
	int32_t  shiftTo;       ///< The gear a shift under way goes to.
	uint32_t shiftStartMs;  ///< Start of the shift under way.
	uint32_t lastShiftMs;   ///< End of the last shift, valid once `shifted`.
	int32_t  rpm;           ///< The engine speed.
	uint32_t lastStepMs;    ///< Hour of the last step of the engine speed.
	bool     shifting;      ///< A shift is under way.
	bool     shifted;       ///< A shift has been made: `lastShiftMs` is valid.
	bool     started;       ///< The first call has set the gear and the engine speed.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct EngineIo {
	int32_t stick;    ///< The throttle stick, signed: the demand of this loop.
	int32_t wheels;   ///< The speed of the wheels, signed (the previous loop).
	int32_t cruise;   ///< The speed the cruise control holds, signed; 0 = off (the previous loop).
	int32_t brake;    ///< The brake bus (the previous loop): braking, nothing is asked of the engine.
	int32_t rpm;      ///< The engine speed, in revolutions per minute.
	int32_t gear;     ///< The gear engaged; 0 during a shift.
	int32_t load;     ///< The share of the engine that works, in the units of the bus.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The gearbox, the engine speed and the load of the dumper truck.
 *
 * @cbblock engine_update  cfg=EngineCfg  state=EngineState  io=EngineIo
 * @reads   stick  wheels  cruise  brake
 * @writes  rpm  gear  load
 *
 * @param cfg    The policy, the shifts, the inertia of the engine.
 * @param state  The gear, the shift under way, the engine speed.
 * @param io     The stick, the wheels, the cruise, the brake; the engine speed, the gear, the load.
 */

void engine_update(const EngineCfg& cfg, EngineState& state, EngineIo& io);

// EOF engine.h
