/******************************************************************************
 * @file  allison_6630.h
 * @brief The Allison 6630 ORS gearbox (the A60H articulated hauler): a preset of the traction module.
 *
 * @details Six gears forwards, a torque converter of 1.85.  The exact ratios of the 6630 were not
 *   found: the ones of the former simulation are kept, coherent with this family (4.00 / 2.68 /
 *   2.01 / 1.35 / 1.00 / 0.67), written as the share of the top speed.  Backwards, two gears tuned
 *   on the truck (2026-12-20): the ratios of the 2nd and of the 4th, so that the second reaches
 *   about half the top speed and the truck still climbs a bank backwards (on a model, the ceiling
 *   of the speed is the ceiling of the command of the motor).  The first does not take the ratio of
 *   the 1st: the step to the second would leave the engine below its idle after the shift.
 *****************************************************************************/
#pragma once

#include <core/system/modules/traction/drivetrain.h>   // GearSpec, GearboxSpec



static constexpr GearSpec kAllison6630Gears[] = {
	//  ratio ‰   upRpm   downRpm
	{     168,    1750,     700 },   // 1st: the window starts at the idle, the gear of the start
	{     250,    1750,    1100 },
	{     333,    1800,    1150 },
	{     496,    1800,    1150 },
	{     670,    1850,    1200 },   // 5th: direct
	{    1000,    2100,    1200 },   // 6th: overdrive, up to the governor
};

	/// The first goes up late and the second labours late: the step between them is wide.
static constexpr GearSpec kAllison6630Reverses[] = {
	//  ratio ‰   upRpm   downRpm
	{     250,    1900,     700 },   // R1: the gear of the start backwards
	{     496,    2100,     800 },   // R2: up to the governor
};


static constexpr GearboxSpec kGearboxAllison6630 = {
	.gearCount    = static_cast<uint8_t>(sizeof(kAllison6630Gears) / sizeof(kAllison6630Gears[0])),
	.gears        = kAllison6630Gears,
	.reverseCount = static_cast<uint8_t>(sizeof(kAllison6630Reverses) / sizeof(kAllison6630Reverses[0])),
	.reverses     = kAllison6630Reverses,
	.stallPermil  = 1850,     // the converter: 1.85 at a stall
};

// EOF allison_6630.h
