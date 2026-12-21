/******************************************************************************
 * @file  drivetrain.cpp
 * @brief The drivetrain of the dumper truck: its engine, its gearbox, its sub-gears.
 *****************************************************************************/

#include "drivetrain.h"

#include <core/system/combus/combus_res.h>   // CbusSide



// =============================================================================
// 1. THE TABLES
// =============================================================================

	/// The Allison of the A60H: 4.00 / 2.68 / 2.01 / 1.35 / 1.00 / 0.67, as the share of the top speed.
static constexpr GearSpec kGears[kGearCount] = {
	//  ratio ‰   upRpm   downRpm
	{     168,    1750,     700 },   // 1st: the window starts at the idle, the gear of the start
	{     250,    1750,    1100 },
	{     333,    1800,    1150 },
	{     496,    1800,    1150 },
	{     670,    1850,    1200 },   // 5th: direct
	{    1000,    2100,    1200 },   // 6th: overdrive, up to the governor
};

	/// Backwards: the ratios of the 2nd and of the 4th, about 55 % of the top speed at the governor.
	/// The first goes up late and the second labours late: the step between them is wide.
static constexpr GearSpec kReverses[kReverseCount] = {
	//  ratio ‰   upRpm   downRpm
	{     250,    1900,     700 },   // R1: the gear of the start backwards
	{     496,    2100,     800 },   // R2: up to the governor
};

	/// The slow work: 20, 40 and 60 % of the top speed, a pull eased in proportion.
static constexpr SubGearSpec kSubGears[kSubGearCount] = {
	//  maxSpeed ‰   pull ‰
	{        200,      300 },
	{        400,      500 },
	{        600,      800 },
};


static int32_t sizeOf(int32_t v)
{
	return (v < 0) ? -v : v;
}



// =============================================================================
// 2. THE GEARS
// =============================================================================

int32_t drivetrain_gear_count(int32_t speed)
{
	return (speed < 0) ? kReverseCount : kGearCount;
}


const GearSpec& drivetrain_gear(int32_t gear, int32_t speed)
{
	const GearSpec* table = (speed < 0) ? kReverses : kGears;

	// Check
	if (gear < 1 || gear > drivetrain_gear_count(speed)) { return table[0]; }

	return table[gear - 1];
}


const SubGearSpec* drivetrain_sub_gear(int32_t sub)
{
	// Check
	if (sub < 1 || sub > kSubGearCount) { return nullptr; }

	return &kSubGears[sub - 1];
}



// =============================================================================
// 3. THE ENGINE
// =============================================================================

int32_t drivetrain_rpm(int32_t gear, int32_t speed)
{
	const int64_t ratio = drivetrain_gear(gear, speed).ratioPermil;

	return static_cast<int32_t>(static_cast<int64_t>(sizeOf(speed)) * kRpmAtTop * 1000 / (static_cast<int64_t>(CbusSide) * ratio));
}


/**
 * @brief The share of the peak torque, from the curve of the D16.
 *
 * @details Straight lines between its points: 60 % at the idle, the peak from `kPeakRpm` to
 *   `kPeakEndRpm`, 85 % at the rated speed, nothing at the governor.
 */

int32_t drivetrain_torque_permil(int32_t rpm)
{
	struct Point { int32_t rpm; int32_t permil; };
	static constexpr Point kCurve[] = {
		{ kIdleRpm,      600 },
		{ kPeakRpm,     1000 },
		{ kPeakEndRpm,  1000 },
		{ kRatedRpm,     850 },
		{ kGovernorRpm,    0 },
	};
	static constexpr int32_t kPoints = static_cast<int32_t>(sizeof(kCurve) / sizeof(kCurve[0]));

	// Check
	if (rpm <= kCurve[0].rpm)           { return kCurve[0].permil; }
	if (rpm >= kCurve[kPoints - 1].rpm) { return 0; }

	for (int32_t i = 1; i < kPoints; ++i) {
		if (rpm <= kCurve[i].rpm) {
			const Point& a = kCurve[i - 1];
			const Point& b = kCurve[i];

			return a.permil + (b.permil - a.permil) * (rpm - a.rpm) / (b.rpm - a.rpm);
		}
	}

	return 0;
}


/**
 * @brief The converter: 1.85 at a stall, down to none where the first gear reaches the peak torque.
 */

int32_t drivetrain_converter_permil(int32_t speed)
{
	static constexpr int32_t kStallPermil = 1850;
	static const int32_t     kCoupled     = static_cast<int32_t>(
		static_cast<int64_t>(kPeakRpm) * CbusSide * kGears[0].ratioPermil / (static_cast<int64_t>(kRpmAtTop) * 1000));

	const int32_t s = sizeOf(speed);

	if (s >= kCoupled) { return 1000; }

	return kStallPermil - (kStallPermil - 1000) * s / kCoupled;
}



// =============================================================================
// 4. THE GEAR THE BOX WANTS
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

int32_t drivetrain_wanted_gear(int32_t speed, int32_t demandPermil, int32_t policyPermil)
{
	const int32_t gears = drivetrain_gear_count(speed);
	int32_t       playable[kGearCount];
	int32_t       count = 0;

		// 1. The playable gears
	for (int32_t g = 1; g <= gears; ++g) {
		const int32_t   rpm  = drivetrain_rpm(g, speed);
		const GearSpec& spec = drivetrain_gear(g, speed);
		const bool      high = (rpm > spec.upRpm);
		const bool      low  = (g > 1) && (rpm < spec.downRpm);

		if (!high && !low) { playable[count++] = g; }
	}

		// 2. None
	if (count == 0) {
		for (int32_t g = gears; g >= 1; --g) {
			if (drivetrain_rpm(g, speed) <= drivetrain_gear(g, speed).upRpm) { return g; }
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
