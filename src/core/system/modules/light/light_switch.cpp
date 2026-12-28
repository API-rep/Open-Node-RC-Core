/******************************************************************************
 * @file  light_switch.cpp
 * @brief Block — the light switch: on or off, the level of the beams, the cab light.
 *
 * @details The behaviour is in light_switch.h.
 *****************************************************************************/

#include "light_switch.h"
#include "light_levels.h"   // light_level_lit(), light_level_parked()



/**
 * @brief The light switch, once per loop.
 *
 * @details In order:
 *   1. The rising edges of the buttons; at the first call, a button already down is not a press.
 *   2. The switch turns the lights on or off; lights on, up and down move the level, stopped at
 *      both ends.
 *   3. The commands: the levels add up; the run level lets them on, or the position lights only
 *      in IDLE with `keepInIdle`.
 */

void light_switch_update(const LightSwitchCfg& cfg, LightSwitchState& st, LightSwitchIo& io)
{
	const bool button = (io.button != 0);
	const bool up     = (io.up != 0);
	const bool down   = (io.down != 0);

		// 1. The rising edges
	const bool pressButton = st.started && button && !st.prevButton;
	const bool pressUp     = st.started && up     && !st.prevUp;
	const bool pressDown   = st.started && down   && !st.prevDown;

	st.prevButton = button;
	st.prevUp     = up;
	st.prevDown   = down;
	st.started    = true;

		// 2. The switch, then the level
	if (pressButton) { st.on = !st.on; }
	if (st.on) {
		if (pressUp   && st.beam < kLightHighBeam) { ++st.beam; }
		if (pressDown && st.beam > kLightPosition) { --st.beam; }
	}

		// 3. The commands, through the run level
	const bool lit    = st.on && light_level_lit(io.level);
	const bool parked = st.on && cfg.keepInIdle && light_level_parked(io.level);

	io.lights = (lit || parked) ? 1 : 0;
	io.low    = (lit && st.beam >= kLightLowBeam)  ? 1 : 0;
	io.high   = (lit && st.beam >= kLightHighBeam) ? 1 : 0;
	io.cab    = (lit && cfg.cabWithLights)         ? 1 : 0;
}

// EOF light_switch.cpp
