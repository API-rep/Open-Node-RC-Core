/******************************************************************************
 * @file  cb_key.h
 * @brief Block — the ignition key, from the pulses of its button to the request to run.
 *
 * @details The button carries pulses: a short one (released before `longPressMs`) asks to run, at
 *   its release; a long one (reaches `longPressMs`) asks to stop, as soon as it reaches it.  The
 *   block turns them into the lever KEY_ACTIVE, the request to run, that the run-level chain reads
 *   (start, stop).  The machine keeps the state: the remote stores none.  See README.md.
 *
 *   States: OFF → (short pulse) REQUESTED → (the run level starts or runs) ON.  REQUESTED falls
 *   back to OFF when the run level has not taken it within `refusedAfterMs` (an input held, a soft
 *   fault).  ON falls back to OFF on a long pulse, after `idleTimeoutMs` with every input at rest
 *   while RUNNING (the pilot cuts the contact), or when the machine stops (IDLE, SLEEPING,
 *   SHUTDOWN: the request is consumed).  The block reads the run level as it was at the end of
 *   the previous loop: REQUESTED is the state that waits for it.
 *
 *   @code
 *     block: cb_key_update
 *     reads:  { button: KEY_BTN, level: RUNLEVEL, atRest: INPUTS_SAFE_INIT }
 *     writes: { active: KEY_ACTIVE }
 *     cfg: { longPressMs: 3000 }     # a button pressed by a human; 200 ms without a value
 *   @endcode
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. CONFIG, STATE AND IO
// =============================================================================

	/// The pulses a source that emulates a switch makes: up (a short one), down (a long one).
static constexpr uint32_t kKeyEmulatedShortMs = 60u;
static constexpr uint32_t kKeyEmulatedLongMs  = 300u;


/**
 * @brief The threshold of a long pulse, the idle timeout, the time a start may be refused.
 */

struct CbKeyCfg {
	uint32_t longPressMs    = 200u;      ///< A pulse that reaches this is a long one.  200 ms: a source that makes its pulses by logic; a human button declares its own.
	uint32_t idleTimeoutMs  = 120000u;   ///< RUNNING with every input at rest for this time: the pilot cuts the contact (2 min).  0 = off: the machine never stops by itself (a source without a key button, a fixed machine).
	uint32_t refusedAfterMs = 100u;      ///< A request the run level has not taken within this time was refused.
};


/**
 * @brief What the key remembers from one loop to the next.
 */

struct CbKeyState {
	uint8_t  state;        ///< 0 OFF, 1 REQUESTED, 2 ON.
	bool     pressed;      ///< The button was pressed at the previous call.
	bool     longFired;    ///< The current press already gave its long pulse.
	bool     resting;      ///< The inputs are at rest while the machine runs.
	bool     looped;       ///< `lastMs` is valid.
	bool     slowLogged;   ///< The slow loop is logged once.
	uint32_t pressMs;      ///< Start of the current press.
	uint32_t requestMs;    ///< Start of REQUESTED.
	uint32_t restMs;       ///< Start of the rest.
	uint32_t lastMs;       ///< Hour of the previous call.
};


/**
 * @brief What the runner reads for the block and writes back for it.
 */

struct CbKeyIo {
	int32_t button;   ///< The button: 1 pressed.
	int32_t level;    ///< The run level (RunLevel).
	int32_t atRest;   ///< Every input of the pilot is at rest: 1.
	int32_t active;   ///< The request to run: 1.
};



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The key, once per loop: the pulse, the state, then the request to run.
 *
 * @cbblock cb_key_update  cfg=CbKeyCfg  state=CbKeyState  io=CbKeyIo
 * @reads   button level atRest
 * @writes  active
 *
 * @param cfg    The thresholds.
 * @param state  What the key remembers.
 * @param io     The button, the run level, the rest; the request to run.
 */

void cb_key_update(const CbKeyCfg& cfg, CbKeyState& state, CbKeyIo& io);

// EOF cb_key.h
