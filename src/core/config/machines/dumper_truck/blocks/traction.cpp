/******************************************************************************
 * @file  traction.cpp
 * @brief The traction block of the dumper truck: the wheels, at the simulation stage.
 *****************************************************************************/

#include "traction.h"

#include <core/system/combus/combus_res.h>           // CbusMaxVal
#include <core/system/combus/processors/cb_time.h>  // cb_now_ms()


	/// Steps made at once after a long gap: the time is not caught up beyond.
static constexpr uint32_t kMaxSteps = 8u;



// =============================================================================
// 1. HELPERS
// =============================================================================

static int32_t signOf(int32_t v)
{
	return (v > 0) ? 1 : (v < 0) ? -1 : 0;
}


static int32_t sizeOf(int32_t v)
{
	return (v < 0) ? -v : v;
}


/** @brief `speed` moves towards `to` by `step` at most, and stops there. */

static int32_t approach(int32_t speed, int32_t to, int32_t step)
{
	if (sizeOf(to - speed) <= step) { return to; }

	return speed + signOf(to - speed) * step;
}


/**
 * @brief One step of inertia.
 *
 * @details The demand asks for more in the way the wheels already go (or they stand): they
 *   gain `accel`.  Otherwise they lose `slow`, towards the demand when it is the same way,
 *   towards zero when it is the other, and cross zero only on the next step.
 */

static int32_t step(int32_t speed, int32_t target, int32_t accel, int32_t slow)
{
	const bool more = (speed == 0) || (signOf(target) == signOf(speed) && sizeOf(target) > sizeOf(speed));

	if (more) { return approach(speed, target, accel); }

	return approach(speed, (signOf(target) == signOf(speed)) ? target : 0, slow);
}



// =============================================================================
// 2. THE BLOCK
// =============================================================================

/**
 * @brief The wheels follow the demand with inertia.
 *
 * @details In order:
 *   1. The brake cuts the demand in proportion: the bus at its maximum asks for a stop.
 *   2. The first call takes the demand as the speed: the machine that enters the simulation
 *      does not jump.
 *   3. The steps of inertia that the time allows (a window: flag and start), the mass dividing them;
 *      the brake adds to the speed lost.
 *   4. The wheels get the speed; the direction is the one they go, 0 within the stop band.
 */

void traction_update(const TractionCfg& cfg, TractionState& state, TractionIo& io)
{
	const uint32_t now = cb_now_ms();

		// 1. The brake cuts the demand
	const int32_t brake  = (io.brake < 0) ? 0 : (io.brake > CbusMaxVal) ? CbusMaxVal : io.brake;
	const int32_t target = static_cast<int32_t>(static_cast<int64_t>(io.demand) * (CbusMaxVal - brake) / CbusMaxVal);

		// 2. The first call
	if (!state.started) {
		state.started    = true;
		state.speed      = target;
		state.lastStepMs = now;
	}

		// 3. The steps of inertia
	const uint32_t period = (cfg.stepMs != 0u) ? cfg.stepMs : 1u;
	uint32_t       steps  = (now - state.lastStepMs) / period;

	if (steps > kMaxSteps) { steps = kMaxSteps; state.lastStepMs = now; }
	else                   { state.lastStepMs += steps * period; }

	const int64_t mass  = (cfg.massPct != 0u) ? cfg.massPct : 100u;
	const int32_t accel = static_cast<int32_t>(static_cast<int64_t>(cfg.accelStep) * 100 / mass);
	const int32_t coast = static_cast<int32_t>(static_cast<int64_t>(cfg.coastStep) * 100 / mass);
	const int32_t slow  = coast + static_cast<int32_t>(static_cast<int64_t>(cfg.brakeStep) * brake / CbusMaxVal * 100 / mass);

	for (uint32_t i = 0u; i < steps; ++i) {
		state.speed = step(state.speed, target, accel, slow);
	}

		// 4. The wheels, and the way they go
	io.wheels = state.speed;

	const int32_t band = static_cast<int32_t>(cfg.stopBand);

	io.direction = (state.speed > band) ? 1 : (state.speed < -band) ? -1 : 0;
}

// EOF traction.cpp
