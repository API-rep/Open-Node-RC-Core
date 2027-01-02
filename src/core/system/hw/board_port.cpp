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
 *   2. the natures, in both directions.
 */

const char* board_port_problem(const PortDemand& demand, const BoardPort& port)
{
		// 1. The capability
	if (demand.portCap != PortCap::NONE && (port.portCaps & demand.portCap) == 0u) {
		return "its port cannot deliver it";
	}

		// 2. The natures
	if (demand.inputPower == SignalPower::LOGIC && port.signalPower == SignalPower::POWER) {
		return "a logic device on a power output: its voltage";
	}
	if (demand.inputPower == SignalPower::POWER && port.signalPower == SignalPower::LOGIC) {
		return "a power device on a logic signal: its current";
	}

	return nullptr;
}

// EOF board_port.cpp
