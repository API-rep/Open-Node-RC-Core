/******************************************************************************
 * @file  light_flasher.cpp
 * @brief Block — the flasher: the automatic indicators, the hazards on a soft fault, their rhythm.
 *
 * @details The behaviour is in light_flasher.h.
 *****************************************************************************/

#include "light_flasher.h"
#include "light_levels.h"   // light_level_lit(), light_level_parked()

#include <core/system/combus/combus_res.h>           // CbusSide
#include <core/system/combus/processors/cb_time.h>  // cb_now_ms()



// =============================================================================
// 1. HELPERS
// =============================================================================

	/// A share of a side of the steering, in the units of the bus.
static int32_t shareOfSide(uint16_t permil)
{
	return static_cast<int32_t>(static_cast<int64_t>(CbusSide) * permil / 1000);
}


/**
 * @brief The automatic indicator: the side held beyond `onPermil` for `holdMs`, until under `offPermil`.
 *
 * @param cfg       The thresholds, the hold, the side.
 * @param st        The side, the side that waits.
 * @param steering  The steering, signed.
 * @param now       The hour of this call.
 */

static void autoIndicator(const LightFlasherCfg& cfg, LightFlasherState& st, int32_t steering, uint32_t now)
{
	const int32_t s    = cfg.inverted ? -steering : steering;
	const int32_t size = (s < 0) ? -s : s;
	const uint8_t way  = (s > 0) ? kFlasherRight : kFlasherLeft;

		// On: back under the lower threshold, it stops
	if (st.side != kFlasherNone) {
		if (size < shareOfSide(cfg.offPermil)) {
			st.side      = kFlasherNone;
			st.candidate = kFlasherNone;
		}
		return;
	}

		// Off: beyond the threshold, the side waits for the hold
	if (size < shareOfSide(cfg.onPermil)) {
		st.candidate = kFlasherNone;
		return;
	}
	if (st.candidate != way) {
		st.candidate   = way;
		st.candidateMs = now;
	}
	if ((now - st.candidateMs) >= cfg.holdMs) { st.side = st.candidate; }
}


/**
 * @brief The indicator by hand: the presses, then its cancel after the turn.
 *
 * @param cfg  The thresholds, the side.
 * @param st   The side by hand, the turn, the buttons seen last.
 * @param io   The steering, the buttons.
 */

static void manualIndicator(const LightFlasherCfg& cfg, LightFlasherState& st, const LightFlasherIo& io)
{
	const bool left       = (io.leftBtn != 0);
	const bool right      = (io.rightBtn != 0);
	const bool pressLeft  = st.started && left  && !st.prevLeft;
	const bool pressRight = st.started && right && !st.prevRight;

	st.prevLeft  = left;
	st.prevRight = right;
	st.started   = true;

		// The presses: the same side off, the other side on
	if (pressLeft || pressRight) {
		const uint8_t asked = pressLeft ? kFlasherLeft : kFlasherRight;

		st.manual = (st.manual == asked) ? kFlasherNone : asked;
		st.turned = false;
	}
	if (st.manual == kFlasherNone) { return; }

		// The cancel after the turn: beyond onPermil towards its side, then back under offPermil
	const int32_t s      = cfg.inverted ? -io.steering : io.steering;
	const int32_t toward = (st.manual == kFlasherRight) ? s : -s;
	const int32_t size   = (s < 0) ? -s : s;

	if (toward >= shareOfSide(cfg.onPermil)) { st.turned = true; }
	if (st.turned && size < shareOfSide(cfg.offPermil)) {
		st.manual = kFlasherNone;
		st.turned = false;
	}
}



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The flasher, once per loop.
 *
 * @details In order:
 *   1. The hazards: a soft fault with `runAtFailsafe`, in IDLE or a level of the drive.
 *   2. The indicators, in a level of the drive only (elsewhere they are forgotten): by hand
 *      unless AUTO, the buttons always read for their edges; automatic unless MANUAL.
 *   3. The rhythm: it starts at the first call that blinks, with a flash.
 *   4. The commands: the hazards light both sides, over the side by hand, over the automatic one.
 */

void light_flasher_update(const LightFlasherCfg& cfg, LightFlasherState& st, LightFlasherIo& io)
{
	const uint32_t now = cb_now_ms();
	const bool     lit = light_level_lit(io.level);

		// 1. The hazards
	const bool hazards = cfg.runAtFailsafe && (io.soft != 0) && (lit || light_level_parked(io.level));

		// 2. The indicators
	manualIndicator(cfg, st, io);
	if (lit && cfg.indicators != FlasherMode::MANUAL) {
		autoIndicator(cfg, st, io.steering, now);
	} else {
		st.side      = kFlasherNone;
		st.candidate = kFlasherNone;
	}
	if (!lit || cfg.indicators == FlasherMode::AUTO) {
		st.manual = kFlasherNone;
		st.turned = false;
	}

		// 3. The rhythm
	const uint8_t side     = (st.manual != kFlasherNone) ? st.manual : st.side;
	const bool    blinking = hazards || (side != kFlasherNone);

	if (blinking && !st.blinking) { st.phaseMs = now; }
	st.blinking = blinking;

	const bool flash = blinking && (cfg.periodMs == 0u || ((now - st.phaseMs) % cfg.periodMs) < cfg.onMs);

		// 4. The commands
	io.left    = (flash && (hazards || side == kFlasherLeft))  ? 1 : 0;
	io.right   = (flash && (hazards || side == kFlasherRight)) ? 1 : 0;
	io.hazards = hazards ? 1 : 0;
}

// EOF light_flasher.cpp
