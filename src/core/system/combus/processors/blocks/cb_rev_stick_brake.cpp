/******************************************************************************
 * @file  cb_rev_stick_brake.cpp
 * @brief Block — a throttle stick pulled against the way the machine goes is a brake.
 *****************************************************************************/

#include "cb_rev_stick_brake.h"

#include <core/system/combus/combus_res.h>          // CbusSide, CbusMaxVal



// =============================================================================
// 1. HELPERS
// =============================================================================

static int8_t signOf(int32_t v)
{
	return (v > 0) ? 1 : (v < 0) ? -1 : 0;
}


static int64_t sizeOf(int32_t v)
{
	return (v < 0) ? -static_cast<int64_t>(v) : v;
}


/** @brief The size of the stick, over the range of the brake bus. */

static int32_t brakeOfStick(int32_t stick)
{
	const int64_t bus = sizeOf(stick) * CbusMaxVal / CbusSide;

	return static_cast<int32_t>(bus > CbusMaxVal ? CbusMaxVal : bus);
}



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The brake of a stick pulled against the machine, with the pedal.
 *
 * @details In order:
 *   1. The way the machine came from, from its direction.
 *   2. The stick at neutral lets the brake go.  Pulled against a moving machine it holds a
 *      brake (an emergency one from `emergencyAt`), except at the speed of the manoeuvres when the
 *      rule is hybrid: there nothing is held, the neutral is never asked.
 *   3. The brake:
 *        - held, an emergency or a machine that has stopped: the whole brake;
 *        - the stick at its extreme against a moving machine, held or not: the whole brake;
 *        - otherwise, a stick against a moving machine: the size of the stick.
 *   4. The greater of that and the pedal.
 */

void cb_rev_stick_brake_update(const CbRevStickBrakeCfg& cfg, CbRevStickBrakeState& state, CbRevStickBrakeIo& io)
{
	const int8_t moves = signOf(io.direction);
	const int8_t asked = signOf(io.stick);

	const bool against  = (moves != 0 && asked != 0 && asked != moves);
	const bool extreme  = (sizeOf(io.stick) >= cfg.emergencyAt);
	const bool optional = cfg.hybrid && (sizeOf(io.speed) <= cfg.manoeuvreUpTo);   // the manoeuvres: no neutral asked

		// 1. The way the machine came from
	if (moves != 0) { state.lastDir = moves; }

		// 2. The neutral lets go; a stick against a moving machine holds a brake
	if (asked == 0) {
		state.held      = false;
		state.emergency = false;
	} else if (against && !optional) {
		state.held = true;

		if (extreme) { state.emergency = true; }
	}

		// 3. The brake that is held
	int32_t reversal = 0;

	if (state.held) {
		reversal = (state.emergency || moves == 0) ? static_cast<int32_t>(CbusMaxVal) : brakeOfStick(io.stick);
	} else if (against) {
		reversal = extreme ? static_cast<int32_t>(CbusMaxVal) : brakeOfStick(io.stick);
	}

		// 4. With the pedal: the greater
	io.brake = (reversal > io.pedal) ? reversal : io.pedal;
}

// EOF cb_rev_stick_brake.cpp
