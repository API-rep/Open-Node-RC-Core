/******************************************************************************
 * @file  remote_module.cpp
 * @brief A command source as a module: backend, reframer, mapper.
 *****************************************************************************/

#include "remote_module.h"

#include <Arduino.h>   // millis()

#include <core/system/combus/processors/proc_chain.h>   // proc_chain_update()
#include <core/system/debug/logging/debug.h>



// =============================================================================
// 1. HELPERS
// =============================================================================

	/// True if the module can tell a source that went silent: an age, and its maximum.
static bool ageChecked( const RemoteModuleCfg& cfg )
{
	return cfg.backend.sampleAgeMs && cfg.backend.refresh && cfg.maxAgeMs > 0u && cfg.maxAgeMs < kRemoteNoSample;
}



// =============================================================================
// 2. API
// =============================================================================

/**
 * @brief Boot of a module. The age, the backend, then the table retained.
 *
 * @details In order:
 *   1. Check that the age of the samples is known and bounded; otherwise, the source is
 *      refused and its backend is not started.
 *   2. Start the backend.
 *   3. Retain the table of the most customised level that declares one: the instance,
 *      else the type.  No fusion: the table retained is complete.
 *   4. Put it through the door; refused, the source is refused.
 */

bool remote_module_begin( RemoteModule& module )
{
	const RemoteModuleCfg& cfg = *module.cfg;
	RemoteModuleState&     st  = *module.state;

		// 1. Age
	if (!ageChecked(cfg)) {
		sys_log_err("[REMOTE_SOURCE] source '%s' refused: no age of its samples, or no maximum age\n", cfg.name);
		st.mapReady = false;
		return false;
	}

		// 2. Backend
	if (cfg.backend.begin) { cfg.backend.begin(cfg.backend.ctx); }

		// 3. Table retained
	const RemoteMapTable* table = cfg.instanceMap ? cfg.instanceMap : cfg.typeMap;

		// Check for a table and the inputs to check it against
	if (!table || !cfg.inputs) {
		sys_log_err("[REMOTE_SOURCE] source '%s' refused: no table, or no inputs\n", cfg.name);
		st.mapReady = false;
		return false;
	}

		// 4. Door
	st.mapReady = remote_map_apply(st.map, *table, *cfg.inputs);

	if (!st.mapReady) { sys_log_err("[REMOTE_SOURCE] source '%s' refused\n", cfg.name); }

	return st.mapReady;
}


/**
 * @brief Read pass. One read per period; the reframer for a source alive only.
 *
 * @details In order:
 *   1. A refused source is never alive: no read either.
 *   2. The age of the sample, on every cycle: the maximum age holds between two reads too.
 *   3. Within the period, nothing is read: alive while the last read was, and still fresh.
 *   4. Read: alive, a sample recent enough.  Have the channels rewritten; alive, run the
 *      reframer on the fresh channels.  The subtraction of millis() values is safe
 *      across the wrap.
 */

bool remote_module_poll( ComBus& bus, void* ctx )
{
	RemoteModule&          module = *static_cast<RemoteModule*>(ctx);
	const RemoteModuleCfg& cfg    = *module.cfg;
	RemoteModuleState&     st     = *module.state;

		// 1. Refused source
	if (!st.mapReady) { return false; }

		// 2. Age, on every cycle
	const uint32_t now   = millis();
	const uint32_t age   = cfg.backend.sampleAgeMs(cfg.backend.ctx);
	const bool     fresh = (age != kRemoteNoSample) && (age <= cfg.maxAgeMs);

		// 3. Period
	if (st.everRead && (now - st.lastReadMs) < cfg.periodMs) { return st.alive && fresh; }

		// 4. Read, then reframe a fresh sample
	st.alive      = fresh;
	st.lastReadMs = now;
	st.everRead   = true;

	cfg.backend.refresh(bus, st.alive, cfg.backend.ctx);

	if (st.alive && cfg.reframer.chains) { proc_chain_update(cfg.reframer.chains, cfg.reframer.count, bus); }

	return st.alive;
}


	/// The mapper reads the channels the last read (and the reframer) left.
void remote_module_apply( ComBus& bus, void* ctx )
{
	const RemoteModule& module = *static_cast<RemoteModule*>(ctx);

	remote_map_route(module.state->map, bus);
}


	/// The previous table and the right to drive stay when the table is refused; a module without an age is refused.
bool remote_module_map_apply( RemoteModule& module, const RemoteMapTable& table )
{
		// Check for the age of the samples: without it, the source is refused, as at boot
	if (!ageChecked(*module.cfg)) {
		module.state->mapReady = false;
		module.state->alive    = false;
		sys_log_err("[REMOTE_SOURCE] source '%s' refused: no age of its samples, or no maximum age\n", module.cfg->name);
		return false;
	}

		// Check for the inputs to check the table against
	if (!module.cfg->inputs) { return false; }

	const bool ok = remote_map_apply(module.state->map, table, *module.cfg->inputs);

	if (ok) { module.state->mapReady = true; }

	return ok;
}

// EOF remote_module.cpp
