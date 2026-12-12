/******************************************************************************
 * @file  chain_runner.cpp
 * @brief The stack of the chains of the machine, loop after loop.
 *****************************************************************************/

#include "chain_runner.h"

#include <combus.h>          // AnalogComBusID, DigitalComBusID (generated)
#include <combus_chains.h>   // the sections of each stage (generated)

#include <core/system/combus/processors/proc_chain.h>  // proc_chain_update(), the snapshot
#include <defs/machines_defs.h>                         // RunLevel


	/// Level of this loop: false = minimal, true = simulation.
static bool s_sim = false;

	/// The buses as they were at the end of the previous loop.
static CbSnapshot s_prev = {};



// =============================================================================
// 1. PUBLIC API
// =============================================================================

/**
 * @brief Stage 0: the snapshot.
 */

void chains_begin(ComBus& bus)
{
	proc_chain_snapshot(bus, s_prev);
}


/**
 * @brief Stage 2: the level of this loop, then the processing sections.
 *
 * @details In order:
 *   1. The level, from the switch of the cockpit.
 *   2. A fresh simulation state when the `sim` level is entered.
 *   3. The processing sections.
 */

void chains_processing_update(ComBus& bus)
{
		// 1. Level
#if defined(HAS_SIM_PROC)
	const bool sim = bus.digitalBus[static_cast<uint8_t>(DigitalComBusID::SIM_ENABLE_CTRL)].value;
#else
	const bool sim = false;
#endif

		// 2. Fresh state on entering the simulation
	if (sim && !s_sim) {
		combus_simulation_reset();
	}
	s_sim = sim;

		// 3. Processing sections: the chains, then the modules
	proc_chain_update(kProcessingChains, kProcessingChainCount, bus, &s_prev);
	proc_module_update(kProcessingModules, kProcessingModuleCount, bus, &s_prev);
}


/**
 * @brief Stage 3: the simulation sections, at the `sim` level only.
 *
 * @details In order:
 *   1. Nothing at the `minimal` level: the bus holds the value of the processing.
 *   2. The machine is not running: the simulation starts again from zero.
 *   3. The simulation sections.
 */

void chains_simulation_update(ComBus& bus)
{
		// 1. Level
	if (!s_sim) { return; }

		// 2. Not running: no state survives
	const uint16_t runLevel = bus.analogBus[static_cast<uint8_t>(AnalogComBusID::RUNLEVEL)].value;
	if (runLevel != static_cast<uint16_t>(RunLevel::RUNNING)) {
		combus_simulation_reset();
	}

		// 3. Simulation sections: the chains, then the modules
	proc_chain_update(kSimulationChains, kSimulationChainCount, bus, &s_prev);
	proc_module_update(kSimulationModules, kSimulationModuleCount, bus, &s_prev);
}


uint8_t chains_active_module_count(void)
{
	return static_cast<uint8_t>(kProcessingModuleCount + (s_sim ? kSimulationModuleCount : 0u));
}


uint8_t chains_active_processing_count(void)
{
	return kProcessingChainCount;
}


uint8_t chains_active_count(void)
{
	return static_cast<uint8_t>(kProcessingChainCount + (s_sim ? kSimulationChainCount : 0u));
}


const CbChain& chains_active(uint8_t i)
{
		// The processing sections first, then the simulation ones
	if (i < kProcessingChainCount) { return kProcessingChains[i]; }

	return kSimulationChains[i - kProcessingChainCount];
}


bool chains_sim_level(void) { return s_sim; }

// EOF chain_runner.cpp
