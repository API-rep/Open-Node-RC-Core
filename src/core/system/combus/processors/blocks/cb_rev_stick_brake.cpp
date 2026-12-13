/******************************************************************************
 * @file  cb_rev_stick_brake.cpp
 * @brief Block — a throttle stick pulled against the way the machine goes is a brake.
 *****************************************************************************/

#include "cb_rev_stick_brake.h"

#include <core/system/combus/combus_res.h>          // CbusSide, CbusMaxVal
#include <core/system/combus/processors/cb_time.h>  // cb_now_ms()



// =============================================================================
// 1. HELPERS
// =============================================================================

static int8_t signOf(int32_t v)
{
	return (v > 0) ? 1 : (v < 0) ? -1 : 0;
}


/** @brief The size of the stick, over the range of the brake bus. */

static int32_t brakeOfStick(int32_t stick)
{
	const int64_t size = (stick < 0) ? -static_cast<int64_t>(stick) : stick;
	const int64_t bus  = size * CbusMaxVal / CbusSide;

	return static_cast<int32_t>(bus > CbusMaxVal ? CbusMaxVal : bus);
}



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The brake of a stick pulled against the machine, with the pedal.
 *
 * @details In order:
 *   1. The way the machine goes, from its direction; a stop starts a window (flag and start).
 *   2. The stick asks the other way than the machine came from:
 *        - the machine is moving: brake, the size of the stick;
 *        - it has stopped, for less than `holdMs`: keep braking;
 *        - it has stopped long enough: the new way is taken, no brake.
 *   3. The greater of that and the pedal.
 */

void cb_rev_stick_brake_update(const CbRevStickBrakeCfg& cfg, CbRevStickBrakeState& state, CbRevStickBrakeIo& io)
{
	const uint32_t now   = cb_now_ms();
	const int8_t   moves = signOf(io.direction);
	const int8_t   asked = signOf(io.stick);

		// 1. The way the machine goes, and how long it has been stopped
	if (moves != 0) {
		state.lastDir    = moves;
		state.wasStopped = false;
	} else if (!state.wasStopped) {
		state.wasStopped     = true;
		state.stoppedSinceMs = now;
	}

		// 2. A stick against the way the machine came from
	bool brake = false;

	if (asked != 0 && state.lastDir != 0 && asked != state.lastDir) {
		if (moves != 0) {
			brake = true;
		} else if ((now - state.stoppedSinceMs) < static_cast<uint32_t>(cfg.holdMs)) {
			brake = true;
		} else {
			state.lastDir = asked;
		}
	}

		// 3. With the pedal: the greater
	const int32_t reversal = brake ? brakeOfStick(io.stick) : 0;

	io.brake = (reversal > io.pedal) ? reversal : io.pedal;
}

// EOF cb_rev_stick_brake.cpp
