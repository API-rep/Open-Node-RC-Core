/******************************************************************************
 * @file  cb_timeout.cpp
 * @brief CbProc: writes a value once a condition has held for a given time.
 *
 * @details The behaviour is in cb_timeout.h.
 ******************************************************************************/

#include "cb_timeout.h"

#include <core/system/combus/processors/cb_time.h>   // cb_now_ms()


	/// While the lever is true and the value is `from`, `to` once the time is over.
void cb_timeout_fn(CbProc* proc, int32_t& value, bool& /*claimed*/) {
	const auto* cfg   = static_cast<const CbTimeoutCfg*>(proc->cfg);
	auto*       state = static_cast<CbTimeoutState*>(proc->state);

		// Check: 0 is no timeout at all
	if (cfg->timeoutMs == 0u) {
		state->counting = false;
		return;
	}

		// Check the window: the value (`from`, or any), what there is left to do, and the lever
	const bool inValue = !cfg->from.has_value() || value == cfg->from.value();

	const bool lever = !proc->inCh.has_value() || proc->inValue != 0;

	if (!inValue || value == cfg->to || !lever) {
		state->counting = false;
		return;
	}

	const uint32_t now = cb_now_ms();

	if (!state->counting) {
		state->counting = true;
		state->startMs  = now;
	}

	if ((now - state->startMs) >= cfg->timeoutMs) {
		value           = cfg->to;
		state->counting = false;
	}
}

// EOF cb_timeout.cpp
