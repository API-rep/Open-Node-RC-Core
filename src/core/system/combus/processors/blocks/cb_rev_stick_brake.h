/******************************************************************************
 * @file  cb_rev_stick_brake.h
 * @brief Block — a throttle stick pulled against the way the machine goes is a brake.
 *
 * @details One stick drives a machine both ways.  Pulled back while the machine goes
 *   forward, it is not a reverse gear yet: it brakes, until the machine has stopped, and
 *   a little longer, before the way is allowed to change.
 *   - The stick goes against the direction of the machine: the brake is the size of the
 *     stick, as long as it does.
 *   - The machine has stopped and the stick asks the other way: the brake is held until the
 *     machine has been stopped for `holdMs`; then the new way is taken, the brake is released.
 *   - The brake pedal and this brake never add up: the greater of the two.
 *   The direction is the one the machine HAS (`DIRECTION_BUS`: -1, 0, +1, written at the end of
 *   its traction chain), never the one it is asked: this block never touches the demand, only
 *   the brake.  The way it came from is its own memory: at a stop, the bus says 0.
 *
 *   The buses are bound in the chain, field by field:
 *   @code
 *     processing:
 *       block: cb_rev_stick_brake_update
 *       reads:  { stick: THROTTLE_STICK, direction: DIRECTION_BUS@prev, pedal: BRAKE_BUS }
 *       writes: { brake: BRAKE_BUS }
 *       cfg: { holdMs: 400 }
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief How long the machine must have been stopped before it may go the other way.
 */

struct CbRevStickBrakeCfg {
	uint16_t holdMs;      ///< Time stopped before the new way is allowed, in ms.
};


/**
 * @brief The way the machine came from, and since when it is stopped.
 */

struct CbRevStickBrakeState {
	int8_t   lastDir;         ///< The last way the machine went: -1 or +1; 0 before it has moved.
	bool     wasStopped;      ///< The machine was stopped at the last call.
	uint32_t stoppedSinceMs;  ///< Start of the stop, valid while `wasStopped`.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct CbRevStickBrakeIo {
	int32_t stick;       ///< The throttle stick, signed.
	int32_t direction;   ///< The direction of the machine (a bus `-1, 0, +1`): its sign counts, the other values are reserved.
	int32_t pedal;       ///< The brake bus as the pedal left it, in the units of the bus.
	int32_t brake;       ///< The brake bus: the greater of the pedal and the brake of a reversal.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The brake of a stick pulled against the machine, with the pedal.
 *
 * @cbblock cb_rev_stick_brake_update  cfg=CbRevStickBrakeCfg  state=CbRevStickBrakeState  io=CbRevStickBrakeIo
 * @reads   stick  direction  pedal
 * @writes  brake
 *
 * @param cfg    The time to wait at a stop.
 * @param state  The way the machine came from and its stop window.
 * @param io     The stick, the direction, the pedal; the brake it sets.
 */

void cb_rev_stick_brake_update(const CbRevStickBrakeCfg& cfg, CbRevStickBrakeState& state, CbRevStickBrakeIo& io);

// EOF cb_rev_stick_brake.h
