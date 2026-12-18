/*!****************************************************************************
 * @file  proc_config.h
 * @brief The run-level chain: declarations (run-level module, generic to every machine).
 *
 * @details Exposes the INPUT CbChain array, run by main() before the state machine of the run
 *   level; included from the machine header so that its envCfg.h references kInputChains[].
 *
 *   INPUT pipeline: INPUT_RUNLEVEL : RUNLEVEL → [the run-level chain, runlevel_config.h] → RUNLEVEL.
 *   The key is a module (core/system/modules/key): it writes KEY_ACTIVE in the system step,
 *   before this chain reads it.
 *******************************************************************************
 */
#pragma once

#include <struct/combus_proc_struct.h>   // CbChain


// =============================================================================
// 1. CHANNEL COUNT
// =============================================================================

/**
 * @brief Indices into `kInputChains[]`.
 *
 * @details Each entry identifies one INPUT pipeline (button → counter → digital state).
 *   `INPUT_CH_COUNT` is the sentinel used as array size and loop bound.
 */
enum InputCh {
    INPUT_RUNLEVEL,             ///< KEY_ACTIVE and the faults -> RUNLEVEL
    INPUT_CH_COUNT              ///< Sentinel — number of CbChain entries.
};


// =============================================================================
// 2. CHANNEL ARRAY
// =============================================================================

/// CbChain pipeline array — consumed by first runner in the machine main loop.
extern CbChain kInputChains[INPUT_CH_COUNT];


// EOF proc_config.h
