/******************************************************************************
 * @file  light_beacon.h
 * @brief Block — the rotating beacon: on or off by its button, and the mode it asks.
 *
 * @details The button is the toggle of light_toggle.h (a press on, the next one off, the run
 *   level, `keepInIdle`).  The block also writes the mode the beacons take, `BEACON_MODE`:
 *   `mode` while the beacon is on, 0 when it is off.  Each light module brings its own beacons
 *   to that mode, so that the beacons of a truck and of its trailer turn in the same mode.  The
 *   gesture that changes the mode comes later, with the real protocol of the beacon.
 *
 *   @code
 *     block: light_beacon_update
 *     reads:  { button: BEACON_BTN, level: RUNLEVEL }
 *     writes: { light: BEACON_BUS, mode: BEACON_MODE }
 *     cfg: {}                        # the defaults: mode 1, nothing kept in IDLE
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include "light_toggle.h"   // LightToggleState



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

/**
 * @brief The mode asked, and what stays on in IDLE.
 */

struct LightBeaconCfg {
	uint8_t mode       = 1u;      ///< The mode asked while the beacon is on (1 = the first mode of the beacons).
	bool    keepInIdle = false;   ///< In IDLE, the beacon left on stays on (a parked machine).
};


/**
 * @brief The toggle of the beacon.
 */

struct LightBeaconState {
	LightToggleState toggle;   ///< The beacon on or off, the button seen last.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct LightBeaconIo {
	int32_t button;   ///< A press turns the beacon on or off.
	int32_t level;    ///< The run level (RunLevel).
	int32_t light;    ///< The command of the beacon: 1 on.
	int32_t mode;     ///< The mode the beacons take: 0 off, 1..N the mode asked.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The beacon, once per loop: the toggle, then its mode.
 *
 * @cbblock light_beacon_update  cfg=LightBeaconCfg  state=LightBeaconState  io=LightBeaconIo
 * @reads   button  level
 * @writes  light  mode
 *
 * @param cfg    The mode asked, what stays on in IDLE.
 * @param state  The toggle of the beacon.
 * @param io     The button, the run level; the command and the mode.
 */

void light_beacon_update(const LightBeaconCfg& cfg, LightBeaconState& state, LightBeaconIo& io);

// EOF light_beacon.h
