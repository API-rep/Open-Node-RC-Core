/******************************************************************************
 * @file  light_toggle.h
 * @brief Block — a light on or off by a button: the beacon, the work lights.
 *
 * @details A press of the button (a rising edge) turns the light on, the next one off.  The
 *   button acts at any run level; only the output follows the run level (light_levels.h): on
 *   in STARTING, RUNNING, TURNING_OFF; in IDLE if `keepInIdle`; off elsewhere.  A button already
 *   down at the first call is not a press.  At boot: off.
 *
 *   @code
 *     block: light_toggle_update
 *     reads:  { button: BEACON_BTN, level: RUNLEVEL }
 *     writes: { light: BEACON_BUS }
 *     cfg: {}                        # the default: nothing kept in IDLE
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief What stays on in IDLE.
 */

struct LightToggleCfg {
	bool keepInIdle = false;   ///< In IDLE, the light left on stays on (a beacon on a parked machine).
};


/**
 * @brief The light, and the button seen at the last call.
 */

struct LightToggleState {
	bool on;         ///< The light is on.
	bool prevBtn;    ///< The button at the last call, for its rising edge.
	bool started;    ///< The button has been seen once: a button already down at the start is not a press.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct LightToggleIo {
	int32_t button;   ///< A press turns the light on or off.
	int32_t level;    ///< The run level (RunLevel).
	int32_t light;    ///< The command of the light: 1 on.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief A light on or off, once per loop: the press, then the command.
 *
 * @cbblock light_toggle_update  cfg=LightToggleCfg  state=LightToggleState  io=LightToggleIo
 * @reads   button  level
 * @writes  light
 *
 * @param cfg    What stays on in IDLE.
 * @param state  The light, the button seen last.
 * @param io     The button, the run level; the command of the light.
 */

void light_toggle_update(const LightToggleCfg& cfg, LightToggleState& state, LightToggleIo& io);

// EOF light_toggle.h
