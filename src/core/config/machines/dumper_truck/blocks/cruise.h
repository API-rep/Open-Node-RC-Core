/******************************************************************************
 * @file  cruise.h
 * @brief The cruise control of the dumper truck: the speed it holds, at the simulation stage.
 *
 * @details A block holds the `simulation` stage of the chain `cruise`.  It never touches the
 *   bus: the runner fills `CruiseIo` from the buses its chain binds, calls `cruise_update()`,
 *   then writes the fields back.  The wheels, the brake and the sub-gear are those of the
 *   previous loop (the snapshot).
 *
 *   It writes the speed to hold, signed (0 = off); the traction drives the wheels to the greater
 *   of it and of the stick, in its way.
 *   - By hand, as on a truck, on the road and in a sub-gear alike: SET takes the speed of the
 *     moment and switches it on; the on/off button lets go, or switches it on again at the last
 *     speed held (the resume), the speed of the moment without one.  Up and down move the speed
 *     held by a step; off, they switch it on at the speed of the moment a step away (SET+, SET-):
 *     the way to slow down without the stick, whose pull lets go.  The stick pushed further goes
 *     faster; released, the machine comes back to the speed held.
 *   - In a sub-gear, the speed held never goes beyond the ceiling: a lower sub-gear brings it
 *     down, a higher one never raises it.  The machine never speeds up by itself.
 *   - It lets go, and never comes back by itself: at the brake (the pedal or the stick pulled
 *     back), the stick against its way, the wheels the other way, a stop, a change of the sub-gear
 *     mode, and as soon as the machine is not RUNNING.  The last speed is forgotten at a stop, out
 *     of RUNNING and at a change of the sub-gear mode: the machine never starts again at an old
 *     speed.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <core/system/combus/combus_res.h>   // CbusMaxVal



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief The bands of the cruise control.
 */

struct CruiseCfg {
	uint16_t stopBand    = 655u;               ///< A speed of this size or less counts as stopped.
	uint16_t stickBand   = 655u;               ///< A stick of this size or less counts as released: beyond it, against the way held, it lets go.
	uint16_t cancelBrake = CbusMaxVal / 20u;   ///< A brake from this value lets go (5 % of the bus).
	uint16_t stepPermil  = 20u;                ///< Up and down move the speed held by this share of the top speed (2 %, about 1 km/h).
};


/**
 * @brief The speed held, and the buttons as the last loop saw them.
 */

struct CruiseState {
	int32_t held;         ///< The speed held, signed; 0 = off.
	int32_t last;         ///< The last speed held on the road, for the resume; 0 = none.
	bool    prevToggle;   ///< The on/off button, at the last loop.
	bool    prevUpdate;   ///< SET, at the last loop.
	bool    prevUp;       ///< Up, at the last loop.
	bool    prevDown;     ///< Down, at the last loop.
	bool    inSub;        ///< The last loop was in a sub-gear.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct CruiseIo {
	int32_t toggle;   ///< The on/off button: lets go, or the resume.
	int32_t update;   ///< SET: the speed of the moment, switched on.
	int32_t up;       ///< Up: the speed held a step higher (off: SET+).
	int32_t down;     ///< Down: the speed held a step lower (off: SET-).
	int32_t stick;    ///< The throttle stick, signed.
	int32_t wheels;   ///< The speed of the wheels, signed (the previous loop).
	int32_t brake;    ///< The brake bus (the previous loop).
	int32_t sub;      ///< The sub-gear, 0 = none (the previous loop).
	int32_t level;    ///< The run level.
	int32_t held;     ///< The speed to hold, signed; 0 = off.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The speed the cruise control holds.
 *
 * @cbblock cruise_update  cfg=CruiseCfg  state=CruiseState  io=CruiseIo
 * @reads   toggle  update  up  down  stick  wheels  brake  sub  level
 * @writes  held
 *
 * @param cfg    The bands, the step of up and down.
 * @param state  The speed held, the last one, the buttons of the last loop.
 * @param io     The buttons, the stick, the wheels, the brake, the sub-gear, the run level; the speed held.
 */

void cruise_update(const CruiseCfg& cfg, CruiseState& state, CruiseIo& io);

// EOF cruise.h
