/******************************************************************************
 * @file  light_beacon.cpp
 * @brief Block — the rotating beacon: on or off by its button, and the mode it asks.
 *
 * @details The behaviour is in light_beacon.h.
 *****************************************************************************/

#include "light_beacon.h"



/**
 * @brief The beacon, once per loop.
 *
 * @details In order:
 *   1. The toggle, as light_toggle_update(): the press, the run level, `keepInIdle`.
 *   2. The mode: `mode` while the beacon is on, 0 when it is off.
 */

void light_beacon_update(const LightBeaconCfg& cfg, LightBeaconState& st, LightBeaconIo& io)
{
		// 1. The toggle
	const LightToggleCfg toggleCfg { .keepInIdle = cfg.keepInIdle };
	LightToggleIo        toggleIo  { .button = io.button, .level = io.level, .light = 0 };

	light_toggle_update(toggleCfg, st.toggle, toggleIo);

		// 2. The mode
	io.light = toggleIo.light;
	io.mode  = (io.light != 0) ? static_cast<int32_t>(cfg.mode) : 0;
}

// EOF light_beacon.cpp
