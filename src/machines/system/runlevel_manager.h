/******************************************************************************
 * @file  runlevel_manager.h
 * @brief The run level of a machine: the rules that keep it safe.
 *
 * @details The seed of the run level manager (doc/WIP - RunLevel manager.md): for now, the one
 *   rule that does not depend on the machine, HALT is final.  The tracking of the run level and the
 *   reactions to it are still in the state machine of main.cpp, and will move here.
 *****************************************************************************/
#pragma once

#include <defs/machines_defs.h>   // RunLevel



// =============================================================================
// 1. HALT IS FINAL
// =============================================================================

/**
 * @brief HALT is one-way: once the run level was HALT, only a reboot leaves it.
 *
 * @details Called once per loop by the state machine of main.cpp, before it reacts to the run
 *   level: whatever a chain wrote over HALT (a key edge, a soft fault), the machine stays in HALT.
 *
 * @param last  The run level of the previous loop.
 * @param cur   The run level on the bus now.
 *
 * @return HALT if the previous loop was in HALT, `cur` otherwise.
 */

inline RunLevel runlevel_after_halt(RunLevel last, RunLevel cur)
{
	return (last == RunLevel::HALT) ? RunLevel::HALT : cur;
}

// EOF runlevel_manager.h
