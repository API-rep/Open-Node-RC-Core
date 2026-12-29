/******************************************************************************
 * @file  chain_runner.cpp
 * @brief The stack of the chains of the machine, loop after loop.
 *****************************************************************************/

#include "chain_runner.h"

#include <string.h>          // strcmp()

#include <combus.h>          // AnalogComBusID, DigitalComBusID (generated)
#include <combus_chains.h>   // the chains and the blocks of each stage (generated)

#include <core/system/combus/processors/proc_chain.h>  // proc_chain_update(), the snapshot
#include <core/system/combus/combus_access.h>          // combus_get_analog()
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
 * @brief The level of this loop, then the body of the chains.
 *
 * @details In order:
 *   1. The level, from the switch of the cockpit.
 *   2. A fresh state for the stages of the `sim` level when it is entered.
 *   3. The body: the chains, then the blocks.
 */

void chains_body_update(ComBus& bus)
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

		// 3. Body: the chains, then the blocks
	proc_chain_update(kBodyChains, kBodyChainCount, bus, &s_prev);
	proc_block_update(kBodyBlocks, kBodyBlockCount, bus, &s_prev);
}


/**
 * @brief The `processing` stage, then the `simulation` stage, at the `sim` level only.
 *
 * @details In order:
 *   1. Nothing at the `minimal` level: the buses hold the value of the body.
 *   2. The machine is not running: the stages start again from zero.
 *   3. `processing`, then `simulation`: at each, the chains, then the blocks.
 */

void chains_sim_update(ComBus& bus)
{
		// 1. Level
	if (!s_sim) { return; }

		// 2. Not running: no state survives
	const int32_t runLevel = combus_get_analog(bus, AnalogComBusID::RUNLEVEL);
	if (runLevel != static_cast<int32_t>(RunLevel::RUNNING)) {
		combus_simulation_reset();
	}

		// 3. Processing, then simulation
	proc_chain_update(kProcessingChains, kProcessingChainCount, bus, &s_prev);
	proc_block_update(kProcessingBlocks, kProcessingBlockCount, bus, &s_prev);

	proc_chain_update(kSimulationChains, kSimulationChainCount, bus, &s_prev);
	proc_block_update(kSimulationBlocks, kSimulationBlockCount, bus, &s_prev);
}


uint8_t chains_active_block_count(void)
{
	return static_cast<uint8_t>(kBodyBlockCount + (s_sim ? kProcessingBlockCount + kSimulationBlockCount : 0u));
}


uint8_t chains_active_count(void)
{
	return static_cast<uint8_t>(kBodyChainCount + (s_sim ? kProcessingChainCount + kSimulationChainCount : 0u));
}


const CbChain& chains_active(uint8_t i)
{
		// The body first, then processing, then simulation
	if (i < kBodyChainCount) { return kBodyChains[i]; }
	i = static_cast<uint8_t>(i - kBodyChainCount);

	if (i < kProcessingChainCount) { return kProcessingChains[i]; }

	return kSimulationChains[i - kProcessingChainCount];
}


ChainStage chains_active_stage(uint8_t i)
{
	if (i < kBodyChainCount) { return ChainStage::BODY; }

	return (i - kBodyChainCount) < kProcessingChainCount ? ChainStage::PROCESSING : ChainStage::SIMULATION;
}


bool chains_sim_level(void) { return s_sim; }


	/** The block of a chain in one stage, or nullptr. */
static const CbBlock* findIn(const CbBlock* blocks, uint8_t count, const char* name)
{
	for (uint8_t i = 0u; i < count; ++i) {
		if (blocks[i].name != nullptr && strcmp(blocks[i].name, name) == 0) { return &blocks[i]; }
	}
	return nullptr;
}


const CbBlock* chains_find_block(const char* name)
{
		// Check
	if (name == nullptr) { return nullptr; }

	const CbBlock* b = findIn(kBodyBlocks, kBodyBlockCount, name);

	if (b == nullptr) { b = findIn(kProcessingBlocks, kProcessingBlockCount, name); }
	if (b == nullptr) { b = findIn(kSimulationBlocks, kSimulationBlockCount, name); }
	return b;
}

// EOF chain_runner.cpp
