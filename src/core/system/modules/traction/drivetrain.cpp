/******************************************************************************
 * @file  drivetrain.cpp
 * @brief The drivetrain of a machine: the functions of its profile.
 *
 * @details The profiles themselves are presets: `src/core/config/drivetrain/`.
 *****************************************************************************/

#include "drivetrain.h"

#include <core/system/combus/combus_res.h>   // CbusSide



static int32_t sizeOf(int32_t v)
{
	return (v < 0) ? -v : v;
}



// =============================================================================
// 1. THE GEARS
// =============================================================================

int32_t drivetrain_gear_count(const DrivetrainProfile& p, int32_t speed)
{
	return (speed < 0) ? p.gearbox->reverseCount : p.gearbox->gearCount;
}


const GearSpec& drivetrain_gear(const DrivetrainProfile& p, int32_t gear, int32_t speed)
{
	const GearSpec* table = (speed < 0) ? p.gearbox->reverses : p.gearbox->gears;

	// Check
	if (gear < 1 || gear > drivetrain_gear_count(p, speed)) { return table[0]; }

	return table[gear - 1];
}


const SubGearSpec* drivetrain_sub_gear(const DrivetrainProfile& p, int32_t sub)
{
	// Check
	if (p.subGears == nullptr || sub < 1 || sub > p.subGears->count) { return nullptr; }

	return &p.subGears->subs[sub - 1];
}



// =============================================================================
// 2. THE ENGINE
// =============================================================================

int32_t drivetrain_rpm(const DrivetrainProfile& p, int32_t gear, int32_t speed)
{
	const int64_t ratio = drivetrain_gear(p, gear, speed).ratioPermil;

	return static_cast<int32_t>(static_cast<int64_t>(sizeOf(speed)) * p.rpmAtTop * 1000 / (static_cast<int64_t>(CbusSide) * ratio));
}


/**
 * @brief The share of the peak torque, from the curve of the engine.
 *
 * @details Straight lines between its points: its share at the idle, the peak from `peakRpm`
 *   to `peakEndRpm`, its share at the rated speed, nothing at the governor.
 */

int32_t drivetrain_torque_permil(const DrivetrainProfile& p, int32_t rpm)
{
	struct Point { int32_t rpm; int32_t permil; };
	const EngineSpec& e = *p.engine;
	const Point       curve[] = {
		{ e.idleRpm,     e.idlePermil  },
		{ e.peakRpm,     1000          },
		{ e.peakEndRpm,  1000          },
		{ e.ratedRpm,    e.ratedPermil },
		{ e.governorRpm, 0             },
	};
	constexpr int32_t kPoints = static_cast<int32_t>(sizeof(curve) / sizeof(curve[0]));

	// Check
	if (rpm <= curve[0].rpm)           { return curve[0].permil; }
	if (rpm >= curve[kPoints - 1].rpm) { return 0; }

	for (int32_t i = 1; i < kPoints; ++i) {
		if (rpm <= curve[i].rpm) {
			const Point& a = curve[i - 1];
			const Point& b = curve[i];

			return a.permil + (b.permil - a.permil) * (rpm - a.rpm) / (b.rpm - a.rpm);
		}
	}

	return 0;
}


/**
 * @brief The converter: its stall ratio at a stop, down to none where the first gear reaches
 *   the peak torque.
 */

int32_t drivetrain_converter_permil(const DrivetrainProfile& p, int32_t speed)
{
	const int32_t stall   = p.gearbox->stallPermil;
	const int32_t coupled = static_cast<int32_t>(
		static_cast<int64_t>(p.engine->peakRpm) * CbusSide * p.gearbox->gears[0].ratioPermil
		/ (static_cast<int64_t>(p.rpmAtTop) * 1000));

	const int32_t s = sizeOf(speed);

	if (stall <= 1000 || coupled <= 0 || s >= coupled) { return 1000; }

	return stall - (stall - 1000) * s / coupled;
}



// =============================================================================
// 3. THE GEAR THE BOX WANTS
// =============================================================================

/**
 * @brief The gear the box wants.
 *
 * @details In order:
 *   1. The playable gears: the engine speed in the window (the first has no floor: a start).
 *   2. None: the highest gear that does not race, or the last one.
 *   3. The kick-down: the demand at 90 % or more asks for the lowest playable gear.
 *   4. The policy: its share of the way from the lowest playable gear to the highest.
 */

int32_t drivetrain_wanted_gear(const DrivetrainProfile& p, int32_t speed, int32_t demandPermil, int32_t policyPermil)
{
	const int32_t gears = drivetrain_gear_count(p, speed);
	int32_t       playable[kMaxGears];
	int32_t       count = 0;

		// 1. The playable gears
	for (int32_t g = 1; g <= gears && count < kMaxGears; ++g) {
		const int32_t   rpm  = drivetrain_rpm(p, g, speed);
		const GearSpec& spec = drivetrain_gear(p, g, speed);
		const bool      high = (rpm > spec.upRpm);
		const bool      low  = (g > 1) && (rpm < spec.downRpm);

		if (!high && !low) { playable[count++] = g; }
	}

		// 2. None
	if (count == 0) {
		for (int32_t g = gears; g >= 1; --g) {
			if (drivetrain_rpm(p, g, speed) <= drivetrain_gear(p, g, speed).upRpm) { return g; }
		}
		return gears;
	}

		// 3. The kick-down
	if (demandPermil >= 900) { return playable[0]; }

		// 4. The policy
	const int32_t policy = (policyPermil < 0) ? 0 : (policyPermil > 1000) ? 1000 : policyPermil;

	return playable[((count - 1) * policy + 500) / 1000];
}

// EOF drivetrain.cpp
