/******************************************************************************
 * @file  light_toggle.cpp
 * @brief Block — a light on or off by a button: the beacon, the work lights.
 *
 * @details The behaviour is in light_toggle.h.
 *****************************************************************************/

#include "light_toggle.h"
#include "light_levels.h"   // light_level_lit(), light_level_parked()



/**
 * @brief A light on or off, once per loop.
 *
 * @details In order:
 *   1. The rising edge of the button; at the first call, a button already down is not a press.
 *   2. A press turns the light on or off.
 *   3. The command: the run level lets it on, or IDLE with `keepInIdle`.
 */

void light_toggle_update(const LightToggleCfg& cfg, LightToggleState& st, LightToggleIo& io)
{
	const bool button = (io.button != 0);

		// 1. The rising edge, 2. the light
	if (st.started && button && !st.prevBtn) { st.on = !st.on; }
	st.prevBtn = button;
	st.started = true;

		// 3. The command, through the run level
	const bool lit    = light_level_lit(io.level);
	const bool parked = cfg.keepInIdle && light_level_parked(io.level);

	io.light = (st.on && (lit || parked)) ? 1 : 0;
}

// EOF light_toggle.cpp
