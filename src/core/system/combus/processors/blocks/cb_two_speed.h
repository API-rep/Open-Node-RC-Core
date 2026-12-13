/******************************************************************************
 * @file  cb_two_speed.h
 * @brief Block — two emulated speeds, low and high, for a machine with no mechanical gearbox.
 *
 * @details The base simulation of a machine type: two speeds that share the same zero, the
 *   first for 0 to `lowUpTo` thousandths of the top speed, the second for 0 to the top speed.
 *   Nothing is simulated of the change: the stick always covers the whole range, the wheels
 *   follow it by their inertia alone, and the gear is only a label that follows the speed of
 *   the wheels (low up to `lowUpTo`, high above it, back to low `hysteresis` below it, so that
 *   it does not hunt).  The change is silent: it shows on the dashboard, and in the brake, which
 *   reads the gear to know if the stick must come back to neutral after an emergency (low is
 *   for manoeuvres, high is for the road).
 *
 *   A machine with a real manual gearbox does not use this block: its gear comes from an input.
 *
 *   @code
 *     processing:
 *       block: cb_two_speed_update
 *       reads:  { speed: TRACTION_BUS@prev }
 *       writes: { gear: GEAR_BUS }
 *       cfg: {}                      # low up to 20 %, a hysteresis of 2 %
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief Where the low gear ends, and the hysteresis of the change.
 */

struct CbTwoSpeedCfg {
	uint16_t lowUpTo    = 200u;   ///< The low gear goes up to this speed, in thousandths of the top speed (20 %).
	uint16_t hysteresis = 20u;    ///< How far below `lowUpTo` the speed must fall to go back to low, in thousandths.
};


/**
 * @brief The gear.
 */

struct CbTwoSpeedState {
	uint8_t gear;      ///< 1 = low, 2 = high; 0 before the first call.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct CbTwoSpeedIo {
	int32_t speed;   ///< The speed of the wheels, signed, in the units of the traction bus (only its size counts).
	int32_t gear;    ///< The gear: 1 low, 2 high.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The two emulated speeds.
 *
 * @cbblock cb_two_speed_update  cfg=CbTwoSpeedCfg  state=CbTwoSpeedState  io=CbTwoSpeedIo
 * @reads   speed
 * @writes  gear
 *
 * @param cfg    Where the low gear ends, the hysteresis.
 * @param state  The gear.
 * @param io     The speed of the wheels; the gear.
 */

void cb_two_speed_update(const CbTwoSpeedCfg& cfg, CbTwoSpeedState& state, CbTwoSpeedIo& io);

// EOF cb_two_speed.h
