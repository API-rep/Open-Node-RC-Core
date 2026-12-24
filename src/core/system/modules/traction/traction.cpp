/******************************************************************************
 * @file  traction.cpp
 * @brief The traction block of the traction module: the wheels, at the simulation stage.
 *****************************************************************************/

#include "traction.h"
#include "drivetrain.h"

#include <core/system/combus/combus_res.h>           // CbusSide, CbusMaxVal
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
// 2. THE PULL
// =============================================================================

/**
 * @brief The speed gained per step: the engine through its gear, before the mass.
 *
 * @details `accelStep` is the pull of the sixth at the peak torque.  It is multiplied by the
 *   gear (the share of the sixth over the share of the gear), by the torque at the engine speed,
 *   by the converter at a low speed, by the demand (never below a quarter) and by the pull of a
 *   sub-gear.  None during a shift.  The demand is the one asked, before the ceiling of a
 *   sub-gear: the ceiling bounds the speed, never the foot on the pedal.
 */

static int64_t pullOf(const TractionCfg& cfg, const TractionIo& io, int32_t speed, int32_t asked, const SubGearSpec* sub)
{
	const DrivetrainProfile& p = drivetrain_profile(cfg.drivetrain);

	// Check
	if (io.gear < 1 || io.gear > drivetrain_gear_count(p, speed)) { return 0; }

	int64_t pull = static_cast<int64_t>(cfg.accelStep) * 1000 / drivetrain_gear(p, io.gear, speed).ratioPermil;

	pull = pull * drivetrain_torque_permil(p, io.rpm) / 1000;
	pull = pull * drivetrain_converter_permil(p, speed) / 1000;

	int64_t demand = static_cast<int64_t>(sizeOf(asked)) * 1000 / CbusSide;

	if (demand > 1000) { demand = 1000; }
	if (demand < 250)  { demand = 250; }

	pull = pull * demand / 1000;

	if (sub != nullptr) { pull = pull * sub->pullPermil / 1000; }

	return pull;
}


/**
 * @brief The free wheel per step, the engine brake added: the whole of it at the ratio 0,
 *   nothing in the top gear, none during a shift.
 */

static int64_t coastOf(const TractionCfg& cfg, const TractionIo& io, int32_t speed)
{
	const DrivetrainProfile& p     = drivetrain_profile(cfg.drivetrain);
	int64_t                  coast = cfg.coastStep;

	if (io.gear >= 1 && io.gear <= drivetrain_gear_count(p, speed)) {
		const int64_t lowness = 1000 - drivetrain_gear(p, io.gear, speed).ratioPermil;   // 0 in the top gear

		coast = coast * (1000 + static_cast<int64_t>(cfg.engineBrakePermil) * lowness / 1000) / 1000;
	}

	return coast;
}



// =============================================================================
// 3. THE BLOCK
// =============================================================================

/**
 * @brief The wheels follow the target with inertia and the pull of the engine.
 *
 * @details In order:
 *   1. The target: the demand, or the cruise speed when it is greater in its way.  In a
 *      sub-gear the stick spans the speed up to the ceiling (the whole stick: the ceiling), and
 *      nothing goes beyond it.  The demand of the pull is the stick itself, the whole of it.
 *   2. The brake cuts the target in proportion, and the demand of the pull as much: the bus at
 *      its maximum asks for a stop.
 *   3. The first call takes the target as the speed: the machine that enters the simulation
 *      does not jump.
 *   4. The steps of inertia that the time allows (a window: flag and start): the pull of the
 *      engine to go faster, the free wheel and the engine brake to slow down, the brake added,
 *      the mass dividing them.
 *   5. The wheels get the speed; the direction is the one they go, 0 within the stop band.
 */

void traction_update(const TractionCfg& cfg, TractionState& state, TractionIo& io)
{
	const uint32_t now = cb_now_ms();

		// 1. The target
	const SubGearSpec* sub     = drivetrain_sub_gear(drivetrain_profile(cfg.drivetrain), io.sub);
	const int32_t      ceiling = (sub != nullptr) ? static_cast<int32_t>(static_cast<int64_t>(CbusSide) * sub->maxSpeedPermil / 1000) : CbusSide;

	int32_t target = static_cast<int32_t>(static_cast<int64_t>(io.demand) * ceiling / CbusSide);   // the stick spans the speed up to the ceiling
	int32_t asked  = io.demand;                                                                     // the demand of the pull: the stick, the whole of it

	if (io.cruise != 0 && (target == 0 || signOf(target) == signOf(io.cruise)) && sizeOf(io.cruise) > sizeOf(target)) {
		target = io.cruise;
		asked  = io.cruise;
	}

	if (sizeOf(target) > ceiling) { target = signOf(target) * ceiling; }

		// 2. The brake cuts the target, and the demand of the pull as much
	const int32_t brake = (io.brake < 0) ? 0 : (io.brake > CbusMaxVal) ? CbusMaxVal : io.brake;

	target = static_cast<int32_t>(static_cast<int64_t>(target) * (CbusMaxVal - brake) / CbusMaxVal);
	asked  = static_cast<int32_t>(static_cast<int64_t>(asked)  * (CbusMaxVal - brake) / CbusMaxVal);

		// 3. The first call
	if (!state.started) {
		state.started    = true;
		state.speed      = target;
		state.lastStepMs = now;
	}

		// 4. The steps of inertia
	const uint32_t period = (cfg.stepMs != 0u) ? cfg.stepMs : 1u;
	uint32_t       steps  = (now - state.lastStepMs) / period;

	if (steps > kMaxSteps) { steps = kMaxSteps; state.lastStepMs = now; }
	else                   { state.lastStepMs += steps * period; }

	const int64_t mass  = (cfg.massPct != 0u) ? cfg.massPct : 100u;
	const int32_t accel = static_cast<int32_t>(pullOf(cfg, io, state.speed, asked, sub) * 100 / mass);
	const int32_t coast = static_cast<int32_t>(coastOf(cfg, io, state.speed) * 100 / mass);
	const int32_t slow  = coast + static_cast<int32_t>(static_cast<int64_t>(cfg.brakeStep) * brake / CbusMaxVal * 100 / mass);

	for (uint32_t i = 0u; i < steps; ++i) {
		state.speed = step(state.speed, target, accel, slow);
	}

		// 5. The wheels, and the way they go
	io.wheels = state.speed;

	const int32_t band = static_cast<int32_t>(cfg.stopBand);

	io.direction = (state.speed > band) ? 1 : (state.speed < -band) ? -1 : 0;
}

// EOF traction.cpp
