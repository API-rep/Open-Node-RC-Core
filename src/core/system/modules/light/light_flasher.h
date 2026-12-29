/******************************************************************************
 * @file  light_flasher.h
 * @brief Block — the flasher: the automatic indicators, the hazards on a soft fault, their rhythm.
 *
 * @details The only generator of the rhythm of the node: the truck, its boards and the trailer
 *   blink in step, since the indicator channels carry the rhythm itself.
 *   - **The indicators by hand**: a press of a side turns its indicator on, a press of the same
 *     side turns it off, a press of the other side switches.  It cancels by itself after the
 *     turn, as on a real truck: the steering beyond `onPermil` towards its side, then back under
 *     `offPermil`.  Over the automatic indicators.  A button already down at the first call is
 *     not a press.
 *   - **The automatic indicators**: the steering held beyond `onPermil` of a
 *     side for `holdMs` starts the indicator of that side; back under `offPermil`, it stops.  The
 *     lower threshold keeps the indicator from beating around a single one.
 *   `indicators` picks the modes: AUTO, MANUAL, or BOTH (the default: the automatic ones until
 *   a press).  They run in STARTING, RUNNING, TURNING_OFF only (light_levels.h); elsewhere they
 *   are forgotten.  The positive steering is the right side, unless `inverted`.
 *   - **The hazards**: a soft fault (`FAILSAFE_SOFT`) blinks both indicators, over the automatic
 *     ones, and raises `hazards`.  The soft fault sends the machine to IDLE: the hazards run in
 *     IDLE too, and off in SLEEPING and SHUTDOWN.  `runAtFailsafe` false: no hazards.
 *   - **The rhythm**: `periodMs` and `onMs` (1.5 Hz, half on, by default).  The first flash is
 *     immediate when the flasher starts.
 *   - **The links that carry it**: `linkJitterPermil`, the delay a link may add to an edge, checked
 *     at boot on the main board (light_flasher_links.h).
 *
 *   @code
 *     block: light_flasher_update
 *     reads:  { steering: STEERING_BUS, leftBtn: INDICATOR_LEFT_BTN, rightBtn: INDICATOR_RIGHT_BTN,
 *               soft: FAILSAFE_SOFT, level: RUNLEVEL }
 *     writes: { left: INDICATOR_LEFT_BUS, right: INDICATOR_RIGHT_BUS, hazards: HAZARDS_BUS }
 *     cfg: {}                        # the defaults: 40 % for 300 ms, back under 20 %, 1.5 Hz
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

	/// The side of the automatic indicator, as `LightFlasherState::side` and `::candidate` hold it.
static constexpr uint8_t kFlasherNone  = 0u;
static constexpr uint8_t kFlasherLeft  = 1u;
static constexpr uint8_t kFlasherRight = 2u;


/**
 * @brief The modes of the indicators a machine takes.
 */

enum class FlasherMode : uint8_t {
	AUTO   = 0,   ///< The automatic indicators only: the buttons do nothing.
	MANUAL = 1,   ///< The indicators by hand only.
	BOTH   = 2,   ///< The automatic indicators, and by hand over them.
};


/**
 * @brief The thresholds of the steering, the rhythm, the side, the hazards.
 */

struct LightFlasherCfg {
	uint16_t    onPermil      = 400u;                ///< The steering beyond this share of a side starts its indicator (40 %).
	uint16_t    offPermil     = 200u;                ///< Back under this share, the indicator stops (20 %).
	uint16_t    holdMs        = 300u;                ///< The steering held this long beyond `onPermil` starts the indicator.
	uint16_t    periodMs      = 667u;                ///< One flash and one pause (1.5 Hz, 90 per minute: the road norm).
	uint16_t    onMs          = 333u;                ///< The flash, within the period (half of it).
	bool        inverted      = false;               ///< The positive steering is the left side.
	bool        runAtFailsafe = true;                ///< A soft fault turns the hazards on.
	FlasherMode indicators    = FlasherMode::BOTH;   ///< The modes of the indicators: AUTO, MANUAL, BOTH.

		// The links that carry the rhythm (light_flasher_links.h)
	uint16_t    linkJitterPermil = 250u;             ///< The delay a link may add to an edge, at most, in ‰ of the shortest phase (25 %).
};


/**
 * @brief The side that blinks, the side that waits, the start of the rhythm.
 */

struct LightFlasherState {
	uint8_t  manual;         ///< The indicator by hand on: kFlasherNone, kFlasherLeft, kFlasherRight.
	bool     turned;         ///< The steering went beyond `onPermil` towards the side by hand: back under `offPermil`, it cancels.
	bool     prevLeft;       ///< The left button at the last call, for its rising edge.
	bool     prevRight;      ///< The right button at the last call.
	bool     started;        ///< The buttons have been seen once: a button already down at the start is not a press.
	uint8_t  side;           ///< The automatic indicator on: kFlasherNone, kFlasherLeft, kFlasherRight.
	uint8_t  candidate;      ///< The side beyond `onPermil`, waiting for `holdMs`.
	uint32_t candidateMs;    ///< Since when, valid while `candidate`.
	uint32_t phaseMs;        ///< The start of the rhythm, valid while `blinking`.
	bool     blinking;       ///< The flasher ran at the last call.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct LightFlasherIo {
	int32_t steering;   ///< The steering, signed and centred.
	int32_t leftBtn;    ///< A press: the left indicator by hand on, or off.
	int32_t rightBtn;   ///< A press: the right indicator by hand on, or off.
	int32_t soft;       ///< The soft fault: 1.
	int32_t level;      ///< The run level (RunLevel).
	int32_t left;       ///< The left indicator, with its rhythm: 1 lit.
	int32_t right;      ///< The right indicator, with its rhythm: 1 lit.
	int32_t hazards;    ///< The hazards are on: 1.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The flasher, once per loop: the hazards, the indicators by hand and automatic, then the rhythm.
 *
 * @cbblock light_flasher_update  cfg=LightFlasherCfg  state=LightFlasherState  io=LightFlasherIo
 * @reads   steering  leftBtn  rightBtn  soft  level
 * @writes  left  right  hazards
 *
 * @param cfg    The thresholds, the rhythm, the side, the hazards, the modes of the indicators.
 * @param state  The side by hand, the automatic side and the one that waits, the start of the rhythm.
 * @param io     The steering, the buttons, the soft fault, the run level; the indicators and the hazards.
 */

void light_flasher_update(const LightFlasherCfg& cfg, LightFlasherState& state, LightFlasherIo& io);

// EOF light_flasher.h
