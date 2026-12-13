/******************************************************************************
 * @file  sim_switch.h
 * @brief The switch of the level of the dumper truck: simulation or not, only with every control at zero.
 *
 * @details A press of the button switches the simulation on, the next one off, as before, but
 *   a press is taken only while the whole machine is at rest:
 *   - the throttle, steering, dump sticks and the brake pedal are at neutral (within `restBand`);
 *   - the machine has stopped (its direction is 0).
 *   A press made at any other time is lost.  The level changes from one regime to the other
 *   (the wheels are driven by the stick, or by their inertia), so nothing is moving when it does.
 *
 *   @code
 *     block: sim_switch_update
 *     reads:  { button: DIRECT_DRIVE_BTN, throttle: THROTTLE_STICK, steering: STEERING_STICK,
 *               dump: DUMP_STICK, pedal: BRAKE_STICK, direction: DIRECTION_BUS@prev }
 *     writes: { level: SIM_ENABLE_CTRL }
 *     cfg: {}
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief How far from neutral a control still counts as zero.
 */

struct SimSwitchCfg {
	uint16_t restBand = 655u;   ///< Zero band of a stick or the pedal, in the units of the bus (2 % of one side).
};


/**
 * @brief The level, and the button seen at the last call.
 */

struct SimSwitchState {
	bool on;        ///< The simulation is on.
	bool prevBtn;   ///< The button at the last call, for its rising edge.
	bool started;   ///< The button has been seen once: a button already down at the start is not a press.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct SimSwitchIo {
	int32_t button;      ///< The switch button (a digital bus).
	int32_t throttle;    ///< The throttle stick, signed.
	int32_t steering;    ///< The steering stick, signed.
	int32_t dump;        ///< The dump stick, signed.
	int32_t pedal;       ///< The brake pedal, signed (0 at rest).
	int32_t direction;   ///< The direction of the machine (a bus `-1, 0, +1`): 0 = stopped.
	int32_t level;       ///< The level that drives: 0 = minimal, 1 = simulation.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The switch of the level.
 *
 * @cbblock sim_switch_update  cfg=SimSwitchCfg  state=SimSwitchState  io=SimSwitchIo
 * @reads   button  throttle  steering  dump  pedal  direction
 * @writes  level
 *
 * @param cfg    The zero band.
 * @param state  The level and the button seen last.
 * @param io     The button, the controls and the direction; the level it sets.
 */

void sim_switch_update(const SimSwitchCfg& cfg, SimSwitchState& state, SimSwitchIo& io);

// EOF sim_switch.h
