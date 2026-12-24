/******************************************************************************
 * @file  cb_rev_stick_brake.h
 * @brief Block — a throttle stick pulled against the way the machine goes is a brake.
 *
 * @details One stick drives a machine both ways.  Pulled back while the machine goes
 *   forward, it is not a reverse gear: it brakes, and the machine only goes the other way once
 *   the stick has been back at neutral (like a hobby speed controller: brake, neutral, reverse).
 *   - The stick goes against the direction of the machine: the brake is the size of the stick.
 *   - Pulled to the extreme (`emergencyAt`), it is an emergency brake: the whole brake, even if
 *     the stick is eased a little.
 *   - Once the machine has stopped, the brake is held in full, as long as the stick is not at
 *     neutral: the machine never starts back by itself.
 *   - At neutral the brake is released; the other way is free at once.
 *   - The neutral is optional at the speed of the manoeuvres (`hybrid`, on by default): up to
 *     `manoeuvreUpTo`, forward and backward.  A pull brakes while the machine moves (the whole
 *     brake at the extreme of the stick, the size of the stick otherwise), and the machine goes the
 *     other way as soon as it has stopped, the emergency included.  Above, the road, the neutral is
 *     required.  The speed that counts is the one at the start of the pull.  `hybrid: false` asks
 *     for the neutral at every speed.
 *   - The brake pedal and this brake never add up: the greater of the two.
 *   The direction is the one the machine HAS (`DIRECTION_BUS`: -1, 0, +1, written at the end of
 *   its traction chain), never the one it is asked: this block never touches the demand, only
 *   the brake.  The way it came from is its own memory: at a stop, the bus says 0.
 *
 *   The buses are bound in the chain, field by field:
 *   @code
 *     processing:
 *       block: cb_rev_stick_brake_update
 *       reads:  { stick: THROTTLE_STICK, direction: DIRECTION_BUS, pedal: BRAKE_BUS, speed: TRACTION_BUS }
 *       writes: { brake: BRAKE_BUS }
 *       cfg: { emergencyAt: 29491, hybrid: true, manoeuvreUpTo: 16384 }   # or cfg: {} for the defaults
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <core/system/combus/combus_res.h>   // CbusSide


// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief The emergency brake, the hybrid neutral rule and the speed of the manoeuvres.
 */

struct CbRevStickBrakeCfg {
	bool     hybrid        = true;                  ///< true = the neutral is optional at the speed of the manoeuvres (emergency included) and required above; false = required at every speed.
	uint16_t emergencyAt   = CbusSide * 9u / 10u;   ///< Size of the stick (0 to `CbusSide`) from which the pull is an emergency brake; default 90 %. A stick that gets harder at the end of its travel may need a lower value.
	uint16_t manoeuvreUpTo = CbusSide / 2u;         ///< The speed of the manoeuvres (0 to `CbusSide`), up to which the neutral is optional; default 50 % of the top speed.
};


/**
 * @brief The way the machine came from, and the brake it is held by.
 */

struct CbRevStickBrakeState {
	int8_t lastDir;     ///< The last way the machine went: -1 or +1; 0 before it has moved.
	bool   held;        ///< A stick pulled against the machine started a brake: held until the stick is at neutral.
	bool   emergency;   ///< That brake is an emergency one.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct CbRevStickBrakeIo {
	int32_t stick;       ///< The throttle stick, signed.
	int32_t direction;   ///< The direction of the machine (a bus `-1, 0, +1`): its sign counts, the other values are reserved.
	int32_t pedal;       ///< The brake bus as the pedal left it, in the units of the bus.
	int32_t speed;       ///< The speed of the wheels, signed (its size counts): above `manoeuvreUpTo` the road, and the neutral rule.
	int32_t brake;       ///< The brake bus: the greater of the pedal and the brake of a reversal.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The brake of a stick pulled against the machine, with the pedal.
 *
 * @cbblock cb_rev_stick_brake_update  cfg=CbRevStickBrakeCfg  state=CbRevStickBrakeState  io=CbRevStickBrakeIo
 * @reads   stick  direction  pedal  speed
 * @writes  brake
 *
 * @param cfg    The stick size of an emergency brake, the hybrid rule, the speed of the manoeuvres.
 * @param state  The way the machine came from and the brake it is held by.
 * @param io     The stick, the direction, the pedal, the speed; the brake it sets.
 */

void cb_rev_stick_brake_update(const CbRevStickBrakeCfg& cfg, CbRevStickBrakeState& state, CbRevStickBrakeIo& io);

// EOF cb_rev_stick_brake.h
