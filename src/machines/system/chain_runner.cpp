/******************************************************************************
 * @file  chain_runner.cpp
 * @brief The chains of the machine, stage by stage, at the level that drives.
 *****************************************************************************/

#include "chain_runner.h"

#include <combus.h>          // DigitalComBusID (generated)
#include <combus_chains.h>   // the chains of each stage and level (generated)

#include <core/system/combus/processors/proc_chain.h>  // proc_chain_update()


	/// Level of this loop: false = minimal, true = simulation.
static bool s_sim = false;



// =============================================================================
// 1. PUBLIC API
// =============================================================================

/**
 * @brief Stage 1: the level of this loop, then the input chains.
 *
 * @details In order:
 *   1. The level, from the switch of the cockpit.
 *   2. A fresh state for the chains of a level being entered.
 *   3. The input chains.
 */

void chains_input_update(ComBus& bus)
{
		// 1. Level
#if defined(HAS_SIM_PROC)
	const bool sim = bus.digitalBus[static_cast<uint8_t>(DigitalComBusID::SIM_ENABLE_CTRL)].value;
#else
	const bool sim = false;
#endif

		// 2. Fresh state on a change
	if (sim != s_sim) {
		combus_chains_reset(sim);
		s_sim = sim;
	}

		// 3. Input chains
	proc_chain_update(s_sim ? kInputSimChains : kInputMinimalChains,
	                  s_sim ? kInputSimChainCount : kInputMinimalChainCount, bus);
}


/**
 * @brief Stage 2: the machine chains.
 */

void chains_machine_update(ComBus& bus)
{
	proc_chain_update(s_sim ? kMachineSimChains : kMachineMinimalChains,
	                  s_sim ? kMachineSimChainCount : kMachineMinimalChainCount, bus);
}


uint8_t chains_active_input_count(void)
{
	return s_sim ? kInputSimChainCount : kInputMinimalChainCount;
}


uint8_t chains_active_count(void)
{
	return static_cast<uint8_t>(chains_active_input_count()
	                          + (s_sim ? kMachineSimChainCount : kMachineMinimalChainCount));
}


const CbChain& chains_active(uint8_t i)
{
	const uint8_t inputs = chains_active_input_count();

		// The input stage first, then the machine stage
	if (i < inputs) { return (s_sim ? kInputSimChains : kInputMinimalChains)[i]; }

	return (s_sim ? kMachineSimChains : kMachineMinimalChains)[i - inputs];
}


bool chains_sim_level(void) { return s_sim; }

// EOF chain_runner.cpp
