/******************************************************************************
 * @file  proc_chain.h
 * @brief CbChain dispatcher — init and update.
 *
 * @details Entry point for the CbChain processor pipeline.  `proc_chain_update()`
 *   iterates an array of CbChain descriptors and dispatches each stage's
 *   CbProcFn in sequence.
 *
 *   Runner contract:
 *   - Value seeded from `CbChain::inCh` before first proc.
 *   - Iterates procs: injects `inValue`, calls fn, commits `outValue`.
 *   - Skips remaining procs when `claimed = true`.
 *   - Commits final value to `CbChain::outCh` after all procs.
 *
 *   Usage:
 *   @code
 *     // In machine config (envCfg.h):
 *     .simChain      = kMyChannels,
 *     .simChainCount = MY_CHANNEL_COUNT
 *
 *     // In main loop (RUNNING state):
 *     proc_chain_update(machine.simChain, machine.simChainCount, comBus);
 *   @endcode
 *****************************************************************************/
#pragma once


// =============================================================================
// 1. INCLUDES
// =============================================================================

#include <struct/simulation_struct.h>   // CbChain, CbProc
#include <core/config/machines/combus_types.h>   // AnalogComBusID, DigitalComBusID: their counts size the snapshot
#include <stddef.h>                                // size_t
#include <core/system/combus/combus_defs.h>       // ComBus


// =============================================================================
// 2. SNAPSHOT OF THE PREVIOUS LOOP
// =============================================================================

/**
 * @brief The values of the buses as they were at the end of the previous loop.
 *
 * @details A step whose `inPrev` is set reads the snapshot, not the bus: the bus
 *   may already have been written again by a section of this loop, and the order
 *   between the units of a stage is not defined.  Taken once, at the head of the
 *   loop, before anything runs.
 */

struct CbSnapshot {
	uint16_t analog [static_cast<size_t>(AnalogComBusID::CH_COUNT)];
	bool     digital[static_cast<size_t>(DigitalComBusID::CH_COUNT)];
};


/**
 * @brief Take the snapshot: the raw value of every bus.
 *
 * @param bus   The ComBus, at the end of the previous loop.
 * @param snap  Where the values are kept.
 */

void proc_chain_snapshot(const ComBus& bus, CbSnapshot& snap);


// =============================================================================
// 3. PUBLIC API
// =============================================================================

/**
 * @brief Placeholder lifecycle init for the CbChain array.
 *
 * @details Stages self-init on first update call (zero-state detection inside
 *   each CbProcFn).  Kept as a symmetric counterpart to dc_dev_init().
 *
 * @param channels  Channel array (may be nullptr when count == 0).
 * @param count     Number of channels.
 */
void proc_chain_init(CbChain* channels, uint8_t count);

/**
 * @brief Process a single CbChain — dispatch all procs, last always runs.
 *
 * @details Iterates all procs with inValue injection and outValue commit.
 *   Seeds `value` from `ch.inCh`, skips remaining procs when `claimed = true`,
 *   commits final `value` to `ch.outCh` after all procs.
 *   May be called directly when only one channel needs out-of-order refresh.
 *
 * @param ch    Channel to process.
 * @param bus   Shared ComBus for this channel.
 * @param prev  Snapshot of the previous loop, for the steps that read it; nullptr = they read the bus.
 */
void proc_chain_step(CbChain& ch, ComBus& bus, const CbSnapshot* prev = nullptr);

/**
 * @brief Run one block: fill its `io` from the buses, call it, write its `io` to the buses.
 *
 * @param m     The block.
 * @param bus   Shared ComBus.
 * @param prev  Snapshot of the previous loop, for the fields that read the bus of another chain; nullptr = the bus.
 */
void proc_block_step(CbBlock& m, ComBus& bus, const CbSnapshot* prev = nullptr);

/**
 * @brief Run several blocks, in order.
 */
void proc_block_update(CbBlock* blocks, uint8_t count, ComBus& bus, const CbSnapshot* prev = nullptr);

/**
 * @brief Update all channels.
 *
 * @param channels  Channel array (may be nullptr when count == 0).
 * @param count     Number of channels.
 * @param bus       Shared ComBus.
 * @param prev      Snapshot of the previous loop (see proc_chain_step()).
 */
void proc_chain_update(CbChain* channels, uint8_t count, ComBus& bus, const CbSnapshot* prev = nullptr);

// EOF proc_chain.h
