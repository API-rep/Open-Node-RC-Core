/******************************************************************************
 * @file  remote_module.h
 * @brief A command source as a module: backend, reframer, mapper.
 *
 * @details The layers of a module (src/core/system/input/README.md):
 *   - backend: reads the device, writes the channels of the source (already scaled),
 *     says how old the last sample of the device is;
 *   - reframer: a chain of the `source` stage, run right after each read of a source
 *     alive, on the channels of the source, which it overwrites in place;
 *   - mapper: the table in RAM (remote_map.h), from the channels of the source to the
 *     inputs of the type.
 *   The module decides if the source is alive, from the age of its last sample: what a
 *   device says of its own connection is not trusted.
 *   The module plugs into the source manager (remote_source.h) through remote_module_poll() and
 *   remote_module_apply(), with a RemoteModule as context.  Its memory is the caller's.
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <stdbool.h>

#include <struct/combus_proc_struct.h>           // CbChain
#include <core/config/machines/combus_types.h>   // ComBus
#include "remote_source.h"                        // RemoteInputs
#include "remote_map.h"                           // RemoteMapTable, RemoteMapRam



// =============================================================================
// 1. RHYTHM
// =============================================================================

	/// Ceiling of the read rhythm of a module: the cost of the reframer is bounded by it.
inline constexpr uint32_t kRemoteSourceMaxHz = 100u;


	/// True if a read period keeps under the ceiling; for a static_assert at the declaration.
constexpr bool remote_period_ok( uint32_t periodMs )
{
	return periodMs >= (1000u / kRemoteSourceMaxHz);
}



// =============================================================================
// 2. A MODULE
// =============================================================================

	/// No sample since the device is connected, or not connected.
inline constexpr uint32_t kRemoteNoSample = UINT32_MAX;


/**
 * @brief The backend of a module: the device of the source.
 *
 * @details Contract:
 *   - sampleAgeMs(): age of the last sample received from the device and readable by
 *     refresh(); kRemoteNoSample when not connected, or nothing received since the
 *     connection.  A sample of before a loss never counts.
 *   - refresh(): rewrites every channel of the source on each call, so that the reframer
 *     always starts from the raw value: from the device when the source is alive, their
 *     safe value otherwise.
 */

struct RemoteBackend {
	void     (*begin)(void* ctx);                              ///< start the device; nullptr = nothing to start
	uint32_t (*sampleAgeMs)(void* ctx);                        ///< age of the last sample, in ms
	void     (*refresh)(ComBus& bus, bool alive, void* ctx);   ///< write the channels of the source
	void*    ctx;                                              ///< state of the backend, owned by the caller
};


/**
 * @brief The reframer of a module: chains of the `source` stage, stateless processors.
 */

struct RemoteReframer {
	CbChain* chains;   ///< nullptr = no reframing
	uint8_t  count;
};


/**
 * @brief What a module is made of, in flash.
 */

struct RemoteModuleCfg {
	const char*           name;
	RemoteBackend         backend;
	uint32_t              periodMs;                ///< one read per period (remote_period_ok())
	uint32_t              maxAgeMs;                ///< a sample older than that: not alive; 0 = the source is refused
	RemoteReframer        reframer;

		// Mapper: the table of the instance replaces the one of the type
	const RemoteMapTable* typeMap;
	const RemoteMapTable* instanceMap = nullptr;   ///< nullptr = the table of the type
	const RemoteInputs*   inputs      = nullptr;   ///< inputs of the type on this board, for the checks
};


/**
 * @brief The state of a module, in RAM.
 */

struct RemoteModuleState {
	RemoteMapRam map        = {};
	bool         mapReady   = false;   ///< a table passed the checks: the source may drive
	bool         alive      = false;   ///< at the last read
	bool         everRead   = false;
	uint32_t     lastReadMs = 0u;
};


/**
 * @brief A module: its description and its state.  The context of its RemoteSourceDev.
 */

struct RemoteModule {
	const RemoteModuleCfg* cfg;
	RemoteModuleState*     state;
};



// =============================================================================
// 3. API
// =============================================================================

/**
 * @brief Start a module, once at boot.
 *
 * @details Checks that the module can tell a source that went silent, starts the
 *   backend, then puts in RAM the table of the instance if it declares one, else the
 *   table of the type (remote_map_apply()).  No age, no maximum age, or a refused table:
 *   the source is refused, with its cause in the log, and is never alive.
 *
 * @param module  The module.
 *
 * @return true if the source is accepted.
 */

bool remote_module_begin( RemoteModule& module );


/**
 * @brief RemoteSourceDev::poll of a module. Reads the source once per period.
 *
 * @details When the period has elapsed (or on the first call), compares the age of the
 *   last sample with maxAgeMs, has the channels rewritten and, only for a source alive,
 *   runs the reframer: once per read, never between two.  A refused source is never alive.
 *
 * @param bus  ComBus the channels of the source are written to.
 * @param ctx  The RemoteModule.
 *
 * @return true if the source was alive at its last read.
 */

bool remote_module_poll( ComBus& bus, void* ctx );


/**
 * @brief RemoteSourceDev::apply of a module. Its mapper writes the inputs.
 *
 * @param bus  ComBus the channels are read from and the inputs written to.
 * @param ctx  The RemoteModule.
 */

void remote_module_apply( ComBus& bus, void* ctx );


/**
 * @brief The door of the mapper of a module: check a table, then put it in place.
 *
 * @details remote_map_apply() on the table in RAM of the module.  Refused, the table in
 *   place stays, and so does the right of the source to drive.  A module without a valid
 *   age (its age function, or its maximum age) is refused, as at boot, and stays refused.
 *
 * @param module  The module.
 * @param table   The table to put in place.
 *
 * @return true if the table is in place.
 */

bool remote_module_map_apply( RemoteModule& module, const RemoteMapTable& table );

// EOF remote_module.h
