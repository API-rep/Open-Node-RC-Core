/******************************************************************************
 * @file  remote_source.h
 * @brief Source manager of the command sources: one source alive drives the inputs of the type.
 *
 * @details A command source is a module of the board that acquires the commands
 *   (HAS_REMOTE): a PS4 controller, an SBUS or PPM receiver, the remote of the project.
 *   Each cycle, remote_sources_update() asks each source if it is alive:
 *   - exactly one alive: its mapper writes the inputs (*_STICK, *_BTN, BOARD channels),
 *     once it has been seen with its inputs at rest (below);
 *   - none, or several: no mapper runs, the inputs go back to their safe value (stick
 *     at neutral, button released), and the loss is raised.  Two sources alive at once
 *     never drive the machine: the source manager cannot know which one the driver holds.
 *   A source that becomes the driver first waits: it drives once every input it must find
 *   at rest (safeAtInit in the .cb) is at its safe value, all at the same time, for
 *   kRemoteRestHoldMs.  Meanwhile, every input keeps its safe value: a command held when
 *   the source comes back never reaches the machine.
 *   A source without a key button (autoKey) turns the key for the driver: a short pulse on the
 *   key input (keyInput) each time it takes over, at boot as after a loss, once its inputs are at
 *   rest.  The machine starts by itself when such a source comes back.
 *   The loss is NODE_LINK_FAIL, which the source manager writes on a HAS_REMOTE board.  The source manager
 *   holds no state of its own: the caller owns the sources and their watch.
 *   Design: src/core/system/input/README.md.
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <stdbool.h>

#include <core/config/machines/combus_types.h>   // AnalogComBusID, DigitalComBusID, ComBus



// =============================================================================
// 1. A SOURCE
// =============================================================================

/**
 * @brief One command source, as the source manager sees it.
 *
 * @details poll() is called on every cycle, for every source; apply() only for the
 *   source that drives, right after.  A source that is not alive keeps its hands off
 *   the inputs: the source manager writes their safe value.
 */

struct RemoteSourceDev {
	const char* name;                               ///< tag for the log
	bool        (*poll)(ComBus& bus, void* ctx);    ///< read the source; true = alive
	void        (*apply)(ComBus& bus, void* ctx);   ///< mapper: write the inputs from the source
	void*       ctx;                                ///< state of the module, owned by the caller
	bool        autoKey = false;                    ///< the source has no key button: the source manager turns the key at each take-over (RemoteSources::keyInput)
};



// =============================================================================
// 2. THE INPUTS
// =============================================================================

/**
 * @brief The analog inputs the source manager sends back to their safe value.
 */

struct RemoteAnalogInputs {
	const AnalogComBusID* ids;
	uint8_t               count;
};


/**
 * @brief The digital inputs the source manager sends back to their safe value.
 */

struct RemoteDigitalInputs {
	const DigitalComBusID* ids;
	uint8_t                count;
};


/**
 * @brief The inputs of the type on this board: those a mapper may write.
 */

struct RemoteInputs {
	RemoteAnalogInputs  analog;
	RemoteDigitalInputs digital;
};



// =============================================================================
// 3. THE BASE
// =============================================================================

	/// Upper bound of the sources of one board.  Beyond it, none is counted (loss raised).
inline constexpr uint8_t kRemoteSourceMaxCount = 8u;

	/// How long the inputs of a new driver stay at rest before it drives: one read that looks at rest
	/// (a corrupted report) is not enough.
inline constexpr uint32_t kRemoteRestHoldMs = 100u;

	/// A source that keeps waiting says what holds it, this often.
inline constexpr uint32_t kRemoteHeldLogMs = 2000u;

	/// The key a source without a key button turns at each take-over: a short pulse, the one of a
	/// switch emulated by its source (kKeyEmulatedShortMs of the key module).
inline constexpr uint32_t kRemoteKeyPulseMs = 60u;


/**
 * @brief How many sources are alive, at the last update.
 */

enum class RemoteSourceState : uint8_t {
	NONE,      ///< no source alive (or none declared): safe values, loss raised
	WAITING,   ///< one source alive, its inputs not yet at rest: safe values, loss raised
	ONE,       ///< one source alive: it drives
	SEVERAL    ///< more than one alive: safe values, loss raised
};


/**
 * @brief What the source manager watches, kept by the caller between two updates.
 */

struct RemoteSourceWatch {
	RemoteSourceState state   = RemoteSourceState::NONE;   ///< at the last update
	uint8_t           active  = 0u;                        ///< index of the source alive (states WAITING, ONE)
	bool              started = false;                     ///< false until the first update: the first state is logged
	bool              atRest  = false;                     ///< WAITING: its inputs were at rest at the last update
	uint32_t          restSinceMs = 0u;                    ///< WAITING: since when they are at rest
	uint32_t          heldLogMs   = 0u;                    ///< WAITING: start of the wait, then last log of what holds it
	bool              keyPulsing  = false;                 ///< ONE: the key of a source without a key button is pressed
	uint32_t          keySinceMs  = 0u;                    ///< ONE: since when, valid while keyPulsing
};


/**
 * @brief The sources of a board, their inputs, and their watch.
 */

struct RemoteSources {
		// Configuration
	const RemoteSourceDev* devs   = nullptr;   ///< the sources; nullptr = none
	uint8_t                count  = 0u;
	RemoteInputs           inputs = {};
	RemoteInputs           rest   = {};        ///< inputs to find at rest before a source drives; empty = drives at once
	const DigitalComBusID* keyInput = nullptr; ///< the key input a source without a key button pulses (KEY_BTN); nullptr = no key on this board

		// State
	RemoteSourceWatch      watch  = {};
};



// =============================================================================
// 4. API
// =============================================================================

/**
 * @brief Run the sources, once per cycle, before the input chains.
 *
 * @details Asks each source if it is alive, lets the only one alive write the inputs
 *   once they have been at rest, or sends every input back to its safe value.  A change of state is logged once,
 *   with its cause.  Then, when the build has the contributor (HAS_FAILSAFE,
 *   HAS_FAILSAFE_NODE_LINK), writes NODE_LINK_FAIL: true unless exactly one source
 *   drives, or when a link to another node is lost (combus_links_lost()).  Last,
 *   INPUTS_SAFE_INIT: true when every input of the rest list is at its safe value.
 *
 * @param sources  The sources of the board, and their watch.
 * @param bus      ComBus the inputs, the contributor and INPUTS_SAFE_INIT are written to.
 */

void remote_sources_update( RemoteSources& sources, ComBus& bus );


/**
 * @brief Log what keeps the inputs from being at rest, one line per input.
 *
 * @details To call when a start is refused.  A source that waits logs it by itself,
 *   every kRemoteHeldLogMs.
 *
 * @param sources  The sources of the board: their rest list.
 * @param bus      ComBus the inputs are read from.
 *
 * @return How many inputs are away from their safe value.
 */

uint8_t remote_sources_log_held( const RemoteSources& sources, const ComBus& bus );

// EOF remote_source.h
