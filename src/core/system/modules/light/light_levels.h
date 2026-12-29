/******************************************************************************
 * @file  light_levels.h
 * @brief The light module: the run levels where the commands of the lights are on.
 *
 * @details Shared by the blocks of the module.  The chains of the main board switch the
 *   commands of the norm off outside the run levels of the drive: a trailer is another node, it
 *   only reads the plug, never the run level of the truck.
 *   - lit: STARTING, RUNNING, TURNING_OFF;
 *   - IDLE: off, unless a block keeps what was on (a parked vehicle, `keepInIdle`);
 *   - SLEEPING, SHUTDOWN, an unknown level (R3): off.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <defs/machines_defs.h>   // RunLevel



	/// The run level drives the lights: STARTING, RUNNING, TURNING_OFF.
inline bool light_level_lit(int32_t level)
{
	return level == static_cast<int32_t>(RunLevel::STARTING)
	    || level == static_cast<int32_t>(RunLevel::RUNNING)
	    || level == static_cast<int32_t>(RunLevel::TURNING_OFF);
}


	/// The run level lets a light kept in IDLE stay on: IDLE only.
inline bool light_level_parked(int32_t level)
{
	return level == static_cast<int32_t>(RunLevel::IDLE);
}

// EOF light_levels.h
