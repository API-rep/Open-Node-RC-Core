/******************************************************************************
 * @file  cb_key.cpp
 * @brief Block — the ignition key, from the pulses of its button to the request to run.
 *
 * @details The behaviour is in cb_key.h and README.md.
 *****************************************************************************/

#include "cb_key.h"

#include <core/system/combus/processors/cb_time.h>   // cb_now_ms()
#include <core/system/debug/logging/debug.h>         // sys_log_warn
#include <defs/machines_defs.h>                      // RunLevel


	/// The states of the key, as `CbKeyState::state` holds them.
static constexpr uint8_t kOff       = 0u;
static constexpr uint8_t kRequested = 1u;
static constexpr uint8_t kOn        = 2u;

	/// The pulses of a press.
enum class KeyPulse : uint8_t { NONE, SHORT, LONG };


	/// A press released before the threshold is a short pulse; one that reaches it, a long pulse.
static KeyPulse readPulse(const CbKeyCfg& cfg, CbKeyState& st, bool pressed, uint32_t now) {
	KeyPulse pulse = KeyPulse::NONE;

		// Check for a new press
	if (pressed && !st.pressed) {
		st.pressMs   = now;
		st.longFired = false;
	}

		// Long: the threshold is reached, the button still held
	if (pressed && !st.longFired && (now - st.pressMs) >= cfg.longPressMs) {
		st.longFired = true;
		pulse        = KeyPulse::LONG;
	}

		// Short: released before the threshold
	if (!pressed && st.pressed && !st.longFired) {
		pulse = KeyPulse::SHORT;
	}

	st.pressed = pressed;
	return pulse;
}


	/// The run level takes the request: it starts or runs.
static bool runs(int32_t level) {
	return level == static_cast<int32_t>(RunLevel::STARTING) || level == static_cast<int32_t>(RunLevel::RUNNING);
}


	/// The state, from the pulse and from the run level.
static void nextState(const CbKeyCfg& cfg, CbKeyState& st, KeyPulse pulse, const CbKeyIo& io, uint32_t now) {

		// A long pulse stops, from any state
	if (pulse == KeyPulse::LONG) {
		st.state = kOff;
		return;
	}

	switch (st.state) {

		case kOff:
			if (pulse == KeyPulse::SHORT) {
				st.state     = kRequested;
				st.requestMs = now;
			}
			break;

		case kRequested:
			if (runs(io.level)) {
				st.state   = kOn;
				st.resting = false;
			} else if ((now - st.requestMs) >= cfg.refusedAfterMs) {
				st.state = kOff;                                  // refused: an input held, a soft fault
			}
			break;

		default:  // kOn
				// The machine has stopped: the request is consumed
			if (!runs(io.level)) {
				st.state = kOff;
				break;
			}
				// The pilot has left every input at rest: he cuts the contact (0: never)
			if (cfg.idleTimeoutMs != 0u && io.atRest != 0 && io.level == static_cast<int32_t>(RunLevel::RUNNING)) {
				if (!st.resting) {
					st.resting = true;
					st.restMs  = now;
				}
				if ((now - st.restMs) >= cfg.idleTimeoutMs) {
					st.state = kOff;
				}
			} else {
				st.resting = false;
			}
			break;
	}
}


	/// The key, once per loop.
void cb_key_update(const CbKeyCfg& cfg, CbKeyState& st, CbKeyIo& io) {
	const uint32_t now = cb_now_ms();

		// 1. The loop: a loop longer than a short pulse may lose one
	if (st.looped && (now - st.lastMs) > kKeyEmulatedShortMs && !st.slowLogged) {
		sys_log_warn("[KEY] loop of %u ms, longer than a short pulse (%u ms): a pulse may be lost\n",
		             static_cast<unsigned>(now - st.lastMs), static_cast<unsigned>(kKeyEmulatedShortMs));
		st.slowLogged = true;
	}
	st.looped = true;
	st.lastMs = now;

		// 2. The pulse, 3. the state, 4. the request to run
	const KeyPulse pulse = readPulse(cfg, st, io.button != 0, now);
	nextState(cfg, st, pulse, io, now);
	io.active = (st.state != kOff) ? 1 : 0;
}

// EOF cb_key.cpp
