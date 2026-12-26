/******************************************************************************
 * @file  remote_source.cpp
 * @brief Source manager of the command sources: one source alive drives the inputs of the type.
 *****************************************************************************/

#include "remote_source.h"

#include <Arduino.h>   // millis()

#include <core/system/combus/combus_access.h>   // combus_set_raw_analog(), combus_set_digital()
#include <core/system/combus/combus_res.h>      // CbusSide
#include <core/system/debug/logging/debug.h>

#if defined(HAS_FAILSAFE) && defined(HAS_FAILSAFE_NODE_LINK)
#include <core/system/combus/protocol/link/combus_link_supervisor.h>   // combus_links_lost()
#endif



// =============================================================================
// 1. HELPERS
// =============================================================================

/**
 * @brief Safe values. Sends every input back to its declared safe value.
 *
 * @details The safe value is the `value:` of the .cb (neutral for a stick, low for a
 *   button): no action, no state changes.  Written with the identity of the board, like
 *   a mapper.
 *
 * @param inputs  The inputs of the type on this board.
 * @param bus     ComBus the inputs are written to.
 */

static void takeBackSafeValues( const RemoteInputs& inputs, ComBus& bus )
{
		// Each analog input; a list without its array has nothing to take back
	for (uint8_t i = 0u; inputs.analog.ids && i < inputs.analog.count; ++i) {
		const AnalogComBusID id = inputs.analog.ids[i];
		combus_set_raw_analog(bus, id, bus.analogBus[static_cast<uint8_t>(id)].safe);
	}

		// Each digital input
	for (uint8_t i = 0u; inputs.digital.ids && i < inputs.digital.count; ++i) {
		const DigitalComBusID id = inputs.digital.ids[i];
		combus_set_digital(bus, id, bus.digitalBus[static_cast<uint8_t>(id)].safe);
	}
}


/**
 * @brief Rest. True if every input of the list is at its safe value, as the mapper left it.
 *
 * @param rest  The inputs to find at rest.
 * @param bus   ComBus the inputs are read from.
 */

static bool inputsAtRest( const RemoteInputs& rest, const ComBus& bus )
{
		// Check for the arrays: a list with a count but no array is never at rest
	if ((rest.analog.count && !rest.analog.ids) || (rest.digital.count && !rest.digital.ids)) { return false; }

		// Each analog input
	for (uint8_t i = 0u; i < rest.analog.count; ++i) {
		const AnalogComBus& ch = bus.analogBus[static_cast<uint8_t>(rest.analog.ids[i])];
		if (ch.value != ch.safe) { return false; }
	}

		// Each digital input
	for (uint8_t i = 0u; i < rest.digital.count; ++i) {
		const DigitalComBus& ch = bus.digitalBus[static_cast<uint8_t>(rest.digital.ids[i])];
		if (ch.value != ch.safe) { return false; }
	}

	return true;
}


/**
 * @brief Log of a change. Says which source drives, or why none does.
 *
 * @param sources  The sources of the board, their watch already updated.
 * @param alive    Alive state of each source at this update, one entry per source.
 */

static void logChange( const RemoteSources& sources, const bool* alive )
{
	switch (sources.watch.state) {
		case RemoteSourceState::ONE:
			sys_log_info("[REMOTE_SOURCE] source '%s' drives\n", sources.devs[sources.watch.active].name);
			break;

		case RemoteSourceState::WAITING:
			sys_log_warn("[REMOTE_SOURCE] source '%s' waits for its inputs at rest\n",
			             sources.devs[sources.watch.active].name);
			break;

		case RemoteSourceState::SEVERAL:
			sys_log_warn("[REMOTE_SOURCE] several sources alive, driving blocked:\n");

				// Name each source alive
			for (uint8_t i = 0u; i < sources.count; ++i) {
				if (alive[i]) { sys_log_warn("[REMOTE_SOURCE]   '%s'\n", sources.devs[i].name); }
			}
			break;

		case RemoteSourceState::NONE:
		default:
				// Check for too many sources: none is counted
			if (sources.count > kRemoteSourceMaxCount) {
				sys_log_err("[REMOTE_SOURCE] %u sources, %u at most: none counted\n",
				            (unsigned)sources.count, (unsigned)kRemoteSourceMaxCount);
				break;
			}

			sys_log_warn("[REMOTE_SOURCE] no source alive\n");
			break;
	}
}



// =============================================================================
// 2. API
// =============================================================================

/**
 * @brief Sources pass. One source alive drives; otherwise safe values and the loss.
 *
 * @details In order:
 *   0. The lists of sources and of inputs: invalid, no source runs, and the inputs keep the
 *      safe values they have since boot.
 *   1. Ask each source if it is alive.  Every source is asked, even once a second one
 *      is found: each module keeps its own state up to date.
 *   2. Exactly one alive: a new one (first update, after none or several, or another
 *      source) starts from the safe values and waits: an input its table does not route
 *      never keeps the value of the previous one.  None or several: the safe values,
 *      so that nothing moves while the driver has no single source.
 *   3. Waiting: its mapper writes the inputs, which are then checked.  At rest without
 *      a break for kRemoteRestHoldMs, it drives, from this cycle on.  Otherwise the
 *      safe values again, the exempt inputs included: nothing of the source reaches
 *      the machine before it drives.  Nothing to find at rest: it drives at once.
 *      A wait that lasts logs the inputs that hold it, every kRemoteHeldLogMs.
 *   4. The key of a source without a key button (autoKey), on a board with a key input: each
 *      take-over (a new driver, at boot, after a loss, after several sources) presses it for
 *      kRemoteKeyPulseMs, then releases it: the key module reads a short pulse, a start.  The
 *      same source that keeps driving never presses it again.  Written after the mapper, and only
 *      during the pulse (released once at its end): out of the pulse the key keeps what the mapper
 *      wrote, so a source that has a key button as well keeps it.
 *   5. Log the change of state, or of the source alive, once.
 *   6. The contributor NODE_LINK_FAIL, written on every cycle: lost unless exactly one
 *      source drives; a link to another node that is lost counts too, since this manager
 *      is the only writer of the contributor on a board that acquires the commands.
 *   7. INPUTS_SAFE_INIT, written on every cycle: true when every input of the rest list
 *      is at its safe value, as this pass leaves them.  The runlevel chain refuses a
 *      start while it is false.
 */

void remote_sources_update( RemoteSources& sources, ComBus& bus )
{
	bool    alive[kRemoteSourceMaxCount] = {};
	uint8_t aliveCount                   = 0u;
	uint8_t active                       = 0u;

		// Check the lists: no source runs without them, so that nothing reaches the bus (fixed at boot: not re-checked while running, review 09)
	const bool inputsOk = (sources.inputs.analog.ids  || sources.inputs.analog.count  == 0u)
	                   && (sources.inputs.digital.ids || sources.inputs.digital.count == 0u);
	const uint8_t count = (sources.devs && sources.count <= kRemoteSourceMaxCount && inputsOk) ? sources.count : 0u;

		// 1. Alive sources
	for (uint8_t i = 0u; i < count; ++i) {
		alive[i] = sources.devs[i].poll(bus, sources.devs[i].ctx);

			// Count it, and remember the first one
		if (alive[i]) {
			if (aliveCount == 0u) { active = i; }
			++aliveCount;
		}
	}

	RemoteSourceState state = (aliveCount == 0u) ? RemoteSourceState::NONE
	                        : (aliveCount == 1u) ? RemoteSourceState::ONE
	                                             : RemoteSourceState::SEVERAL;

		// 2. The source alive: a new one starts from the safe values, and waits
	const bool restToCheck = (sources.rest.analog.count + sources.rest.digital.count) > 0u;

	if (state == RemoteSourceState::ONE) {
		const bool sameSource = sources.watch.started
		                     && (sources.watch.state == RemoteSourceState::WAITING
		                      || sources.watch.state == RemoteSourceState::ONE)
		                     && sources.watch.active == active;

		if (!sameSource) {
			takeBackSafeValues(sources.inputs, bus);
			sources.watch.atRest    = false;
			sources.watch.heldLogMs = millis();
		}

		if (!sameSource && restToCheck) { state = RemoteSourceState::WAITING; }
		if (sameSource)                 { state = sources.watch.state; }

		sources.devs[active].apply(bus, sources.devs[active].ctx);
	} else {
		takeBackSafeValues(sources.inputs, bus);
	}

		// 3. Waiting: at rest, without a break, long enough
	if (state == RemoteSourceState::WAITING) {
		const uint32_t now    = millis();
		const bool     atRest = inputsAtRest(sources.rest, bus);

		if (atRest && !sources.watch.atRest) { sources.watch.restSinceMs = now; }

		sources.watch.atRest = atRest;

			// A long wait: say what holds it, before the safe values hide it
		if (!atRest && (now - sources.watch.heldLogMs) >= kRemoteHeldLogMs) {
			sources.watch.heldLogMs = now;
			remote_sources_log_held(sources, bus);
		}

		if (atRest && (now - sources.watch.restSinceMs) >= kRemoteRestHoldMs) {
			state = RemoteSourceState::ONE;
		} else {
			takeBackSafeValues(sources.inputs, bus);
		}
	}

		// 4. The key of a source without a key button: a short pulse at each take-over
	if (sources.keyInput != nullptr) {
		const bool autoKey  = (state == RemoteSourceState::ONE) && sources.devs[active].autoKey;
		const bool tookOver = (state == RemoteSourceState::ONE)
		                   && (!sources.watch.started || sources.watch.state != RemoteSourceState::ONE
		                    || sources.watch.active != active);

		if (!autoKey) {
			sources.watch.keyPulsing = false;
		} else {
			const uint32_t now = millis();

			if (tookOver) {
				sources.watch.keyPulsing = true;
				sources.watch.keySinceMs = now;
			}
				// Only the pulse is written: out of it, the key keeps what the mapper wrote
			if (sources.watch.keyPulsing) {
				if ((now - sources.watch.keySinceMs) >= kRemoteKeyPulseMs) {
					sources.watch.keyPulsing = false;
					combus_set_digital(bus, *sources.keyInput, false);   // the end of the pulse, once
				} else {
					combus_set_digital(bus, *sources.keyInput, true);
				}
			}
		}
	}

		// 5. Log the change
	const bool changed = !sources.watch.started
	                  || state != sources.watch.state
	                  || (state != RemoteSourceState::NONE && state != RemoteSourceState::SEVERAL
	                   && active != sources.watch.active);

	sources.watch.state   = state;
	sources.watch.active  = active;
	sources.watch.started = true;

	if (changed) { logChange(sources, alive); }

		// 6. Contributor of the loss
#if defined(HAS_FAILSAFE) && defined(HAS_FAILSAFE_NODE_LINK)
	const bool lost = (state != RemoteSourceState::ONE) || combus_links_lost(LinkScope::INTER_NODE);
	combus_set_digital(bus, DigitalComBusID::NODE_LINK_FAIL, lost);
#endif

		// 7. The inputs at rest: a driver may take the machine
#if defined(HAS_REMOTE)
	combus_set_digital(bus, DigitalComBusID::INPUTS_SAFE_INIT, inputsAtRest(sources.rest, bus));
#endif
}


/**
 * @brief Inputs held. Logs each input of the rest list that is away from its safe value.
 *
 * @details An analog input is shown with its distance to rest, in percent of one side:
 *   a few percent with nobody touching it is a drifting stick, or a deadband too narrow.
 */

uint8_t remote_sources_log_held( const RemoteSources& sources, const ComBus& bus )
{
	const RemoteInputs& rest = sources.rest;
	uint8_t             held = 0u;

		// Each analog input away from rest
	for (uint8_t i = 0u; rest.analog.ids && i < rest.analog.count; ++i) {
		const AnalogComBus& ch = bus.analogBus[static_cast<uint8_t>(rest.analog.ids[i])];
		if (ch.value == ch.safe) { continue; }

		const int32_t away = (static_cast<int32_t>(ch.value) - ch.safe) * 100 / static_cast<int32_t>(CbusSide);
		sys_log_warn("[REMOTE_SOURCE]   not at rest: '%s' %+ld %%\n", ch.infoName, static_cast<long>(away));
		++held;
	}

		// Each digital input away from rest
	for (uint8_t i = 0u; rest.digital.ids && i < rest.digital.count; ++i) {
		const DigitalComBus& ch = bus.digitalBus[static_cast<uint8_t>(rest.digital.ids[i])];
		if (ch.value == ch.safe) { continue; }

		sys_log_warn("[REMOTE_SOURCE]   not at rest: '%s' held\n", ch.infoName);
		++held;
	}

	return held;
}

// EOF remote_source.cpp
