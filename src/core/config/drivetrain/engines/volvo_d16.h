/******************************************************************************
 * @file  volvo_d16.h
 * @brief The Volvo D16 engine (the A60H articulated hauler): a preset of the traction module.
 *
 * @details Its speeds and the shape of its torque: rated near 1800 to 1900 rpm, the peak torque
 *   near 1100 to 1200, a governor at 2100 (Volvo CE data, research of 2026-12-19).  The limits by
 *   hand and the stall were set on the truck (2026-12-21).
 *****************************************************************************/
#pragma once

#include <core/system/modules/traction/drivetrain.h>   // EngineSpec



static constexpr EngineSpec kEngineVolvoD16 = {
	.idleRpm       = 700,
	.peakRpm       = 1150,
	.peakEndRpm    = 1400,
	.ratedRpm      = 1800,
	.governorRpm   = 2100,
	.stallRpm      = 1600,    // against the converter that holds the wheels, the stick at its full
	.idlePermil    = 600,     // 60 % of the peak torque at the idle
	.ratedPermil   = 850,     // 85 % at the rated speed
	.handMinRpm    = 1000,    // by hand: a gear accepted from 1000...
	.handMaxRpm    = 2000,    // ...to 2000 rpm
	.handLabourRpm = 800,     // by hand, below it a gear down all the same
};

// EOF volvo_d16.h
