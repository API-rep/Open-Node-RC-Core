/******************************************************************************
 * @file  board_port.cpp
 * @brief The ports of a board: the check common to every device.
 *****************************************************************************/

#include "board_port.h"



// =============================================================================
// 1. API
// =============================================================================

/**
 * @brief What is wrong between a demand and a port, or nullptr.
 *
 * @details Steps:
 *   1. the capability asked, when there is one;
 *   2. the natures, in both directions;
 *   3. the power source.
 */

const char* portProblem(const PortDemand& demand, const BoardPort& port)
{
		// 1. The capability
	if (demand.cap != PortCap::NONE && (port.caps & demand.cap) == 0u) {
		return "its port cannot deliver it";
	}

		// 2. The natures
	if (demand.level == PortLevel::LOGIC && port.level == PortLevel::POWER) {
		return "a logic device on a power output: its voltage";
	}
	if (demand.level == PortLevel::POWER && port.level == PortLevel::LOGIC) {
		return "a power device on a logic signal: its current";
	}

		// 3. The power source
	if (demand.needsPowerSource && !port.hasPowerSource) {
		return "its port carries no power source";
	}

	return nullptr;
}

// EOF board_port.cpp
