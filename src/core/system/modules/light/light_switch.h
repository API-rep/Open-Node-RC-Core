/******************************************************************************
 * @file  light_switch.h
 * @brief Block — the light switch: on or off, the level of the beams, the cab light.
 *
 * @details Three buttons, each a press (a rising edge):
 *   - the switch turns the lights on or off, at the level last chosen;
 *   - up and down move the level: position → low beam → high beam.  The cycle stops at both
 *     ends, it never goes through "off".  Lights off, up and down do nothing.
 *   The levels add up, as on a real truck: position = `lights`; low beam = `lights` + `low`;
 *   high beam = the three, with `high`.  The cab light follows the position lights
 *   (`cabWithLights`).
 *
 *   The buttons act at any run level (the switch of the dashboard moves with the contact off);
 *   only the outputs follow the run level (light_levels.h): on in STARTING, RUNNING,
 *   TURNING_OFF; in IDLE the position lights only, if `keepInIdle`; off elsewhere.  A button
 *   already down at the first call is not a press.  At boot: off, at the position level.
 *
 *   @code
 *     block: light_switch_update
 *     reads:  { button: LIGHT_SWITCH_BTN, up: LIGHT_UP_BTN, down: LIGHT_DOWN_BTN, level: RUNLEVEL }
 *     writes: { lights: LIGHTS_BUS, low: LOW_BEAM_BUS, high: HIGH_BEAM_BUS, cab: CAB_LIGHT_BUS }
 *     cfg: {}                        # the defaults: the cab light with the lights, nothing kept in IDLE
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

	/// The levels of the beams, as `LightSwitchState::beam` holds them.
static constexpr uint8_t kLightPosition = 0u;
static constexpr uint8_t kLightLowBeam  = 1u;
static constexpr uint8_t kLightHighBeam = 2u;


/**
 * @brief The cab light, and what stays on in IDLE.
 */

struct LightSwitchCfg {
	bool cabWithLights = true;    ///< The cab light is on with the position lights.
	bool keepInIdle    = false;   ///< In IDLE, the position lights left on stay on (a parked vehicle); the beams and the cab go off.
};


/**
 * @brief The switch, the level, and the buttons seen at the last call.
 */

struct LightSwitchState {
	bool    on;           ///< The lights are on.
	uint8_t beam;         ///< The level: kLightPosition, kLightLowBeam, kLightHighBeam.
	bool    prevButton;   ///< The switch at the last call, for its rising edge.
	bool    prevUp;       ///< Up at the last call.
	bool    prevDown;     ///< Down at the last call.
	bool    started;      ///< The buttons have been seen once: a button already down at the start is not a press.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct LightSwitchIo {
	int32_t button;   ///< The switch: a press turns the lights on or off.
	int32_t up;       ///< A press: the level above.
	int32_t down;     ///< A press: the level below.
	int32_t level;    ///< The run level (RunLevel).
	int32_t lights;   ///< The position lights: 1 on.
	int32_t low;      ///< The low beam: 1 on.
	int32_t high;     ///< The high beam: 1 on.
	int32_t cab;      ///< The cab light: 1 on.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The light switch, once per loop: the presses, then the commands of the lights.
 *
 * @cbblock light_switch_update  cfg=LightSwitchCfg  state=LightSwitchState  io=LightSwitchIo
 * @reads   button  up  down  level
 * @writes  lights  low  high  cab
 *
 * @param cfg    The cab light, what stays on in IDLE.
 * @param state  The switch, the level, the buttons seen last.
 * @param io     The buttons, the run level; the commands of the lights.
 */

void light_switch_update(const LightSwitchCfg& cfg, LightSwitchState& state, LightSwitchIo& io);

// EOF light_switch.h
