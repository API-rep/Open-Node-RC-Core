/******************************************************************************
 * @file  drivetrains.cpp
 * @brief The table of the drivetrains: each value of `Drivetrain`, its engine, its gearbox, its sub-gears.
 *
 * @details A preset of an engine or of a gearbox is written once (`engines/`, `gearboxes/`) and
 *   assembled here into the profile a machine type names in its chains.  A new machine adds its
 *   value to `Drivetrain` (`src/core/system/modules/traction/drivetrain.h`) and its row here.
 *****************************************************************************/

#include <core/system/modules/traction/drivetrain.h>

#include "engines/volvo_d16.h"
#include "gearboxes/allison_6630.h"



// =============================================================================
// 1. THE SUB-GEARS
// =============================================================================

	/// The slow work of the A60H: 20, 30 and 40 % of the top speed, a pull eased in proportion.
	///   60 % in the third was too fast on the truck (2026-12-24).
static constexpr SubGearSpec kSubGearsA60H[] = {
	//  maxSpeed ‰   pull ‰
	{        200,      300 },
	{        300,      500 },
	{        400,      800 },
};

static constexpr SubGearSet kSubGearSetA60H = {
	.count = static_cast<uint8_t>(sizeof(kSubGearsA60H) / sizeof(kSubGearsA60H[0])),
	.subs  = kSubGearsA60H,
};



// =============================================================================
// 2. THE PROFILES
// =============================================================================

	/// One row per value of `Drivetrain`, in its order.
static constexpr DrivetrainProfile kDrivetrains[] = {
	// Drivetrain::VOLVO_A60H: 55 km/h in the sixth, the D16 at 1900 rpm
	{ .engine = &kEngineVolvoD16, .gearbox = &kGearboxAllison6630, .subGears = &kSubGearSetA60H, .rpmAtTop = 1900 },
};


const DrivetrainProfile& drivetrain_profile(Drivetrain id)
{
	const uint8_t index = static_cast<uint8_t>(id);

	// Check
	if (index >= sizeof(kDrivetrains) / sizeof(kDrivetrains[0])) { return kDrivetrains[0]; }

	return kDrivetrains[index];
}

// EOF drivetrains.cpp
