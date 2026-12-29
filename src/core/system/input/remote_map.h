/******************************************************************************
 * @file  remote_map.h
 * @brief Mapper of a command source: the channels of the source → the inputs of the type.
 *
 * @details A mapper is a configuration, a switchboard: one row per input,
 *   `{ channel of the source, input, inversion, modifiers }`.  Scaling belongs to the backend,
 *   framing (deadband, centre, expo) to the reframer, the behaviour of the machine to
 *   its chains.
 *
 *   Its one gesture, the command matrix: a table may declare up to kRemoteMapMaxModifiers
 *   modifiers (a button of the source, like the Alt of a keyboard), and a digital row the
 *   modifiers that must be held (a mask, 0 = none).  The rules:
 *   - a button pressed picks the row whose mask is EXACTLY the modifiers held at that instant
 *     (none: the press gives nothing), and keeps it while held, a modifier released meanwhile
 *     included; the other rows of the button stay at rest;
 *   - a modifier tapped alone (no other button of the table pressed while held, a row picked
 *     or not, another modifier included) gives its own input: a short pulse
 *     of kRemoteTapPulseMs;
 *   - a modifier never has a row of its own.
 *   For this, the table in RAM keeps a small state (the row of each button held, the modifiers
 *   held and used, the pulse of a tap).
 *
 *   The module reads the table in RAM only, never a table in flash.  The single door is
 *   remote_map_apply(): it checks the table, then replaces the one in RAM at once; a
 *   refused table leaves the old one in place.  An input without a row keeps its value
 *   (its safe value, written by the source manager while no source drives).
 *   Design: src/core/system/input/README.md.
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <stdbool.h>

#include <core/config/machines/combus_types.h>   // AnalogComBusID, DigitalComBusID, ComBus
#include "remote_source.h"                        // RemoteInputs



// =============================================================================
// 1. A TABLE
// =============================================================================

	/// Rows of a table in RAM: analog, digital, modifiers.  A longer table is refused.
inline constexpr uint8_t kRemoteMapMaxAnalog    = 16u;
inline constexpr uint8_t kRemoteMapMaxDigital   = 32u;
inline constexpr uint8_t kRemoteMapMaxModifiers = 4u;

	/// The input of a modifier tapped alone: a short pulse, the one of a switch emulated by its
	/// source (as the key, kKeyEmulatedShortMs): long enough for no loop to miss it.
inline constexpr uint32_t kRemoteTapPulseMs = 60u;

	/// The modifiers of a row, as a mask: bit i is the modifier i of the table.
inline constexpr uint8_t kRemoteMod1 = 1u << 0;
inline constexpr uint8_t kRemoteMod2 = 1u << 1;
inline constexpr uint8_t kRemoteMod3 = 1u << 2;
inline constexpr uint8_t kRemoteMod4 = 1u << 3;


/**
 * @brief One analog row: a channel of the source to an input.
 */

struct RemoteAnalogRoute {
	AnalogComBusID from;       ///< channel of the source
	AnalogComBusID to;         ///< input of the type
	bool           inverted;   ///< mirrored: around its neutral for a centred input (the neutral stays), on its range otherwise (max - value)
};


/**
 * @brief One digital row: a channel of the source to an input.
 */

struct RemoteDigitalRoute {
	DigitalComBusID from;       ///< channel of the source
	DigitalComBusID to;         ///< input of the type
	bool            inverted;   ///< value = !value
	uint8_t         mods = 0u;  ///< the modifiers that must be held (kRemoteMod1...); 0 = none
};


/**
 * @brief One modifier: a button of the source, and the input it gives when tapped alone.
 */

struct RemoteModifier {
	DigitalComBusID from;       ///< the button of the source
	DigitalComBusID tap;        ///< the input of the type it gives when tapped alone (a pulse)
};


/**
 * @brief The analog rows of a table.
 */

struct RemoteAnalogRoutes {
	const RemoteAnalogRoute* rows;
	uint8_t                  count;
};


/**
 * @brief The digital rows of a table.
 */

struct RemoteDigitalRoutes {
	const RemoteDigitalRoute* rows;
	uint8_t                   count;
};


/**
 * @brief The modifiers of a table.
 */

struct RemoteModifiers {
	const RemoteModifier* rows  = nullptr;
	uint8_t               count = 0u;
};


/**
 * @brief A complete table, in flash: the one of the type, or of the instance.
 */

struct RemoteMapTable {
	const char*         name;      ///< tag for the log ("dumper_truck/ps4"...)
	RemoteAnalogRoutes  analog;
	RemoteDigitalRoutes digital;
	RemoteModifiers     modifiers = {};   ///< none by default: a table without a command matrix
};


/**
 * @brief The state of the command matrix, kept between two routings.
 */

struct RemoteMapState {
	bool     rowPrev[kRemoteMapMaxDigital]   = {};   ///< the button of each row was pressed at the previous routing
	bool     rowActive[kRemoteMapMaxDigital] = {};   ///< the row picked at the press of its button, until its release
	bool     modPrev[kRemoteMapMaxModifiers] = {};   ///< the modifier was held at the previous routing
	bool     modUsed[kRemoteMapMaxModifiers] = {};   ///< another button was pressed while the modifier was held
	bool     tapOn[kRemoteMapMaxModifiers]   = {};   ///< the pulse of a tap is on
	uint32_t tapMs[kRemoteMapMaxModifiers]   = {};   ///< since when, valid while tapOn
};


/**
 * @brief The table in RAM, the only one the module reads, and the state of its matrix.
 */

struct RemoteMapRam {
	const char*        name                              = nullptr;   ///< table retained; nullptr = none yet
	uint8_t            analogCount                       = 0u;
	uint8_t            digitalCount                      = 0u;
	uint8_t            modifierCount                     = 0u;
	RemoteAnalogRoute  analog[kRemoteMapMaxAnalog]       = {};
	RemoteDigitalRoute digital[kRemoteMapMaxDigital]     = {};
	RemoteModifier     modifiers[kRemoteMapMaxModifiers] = {};
	RemoteMapState     state                             = {};
};



// =============================================================================
// 2. API
// =============================================================================

/**
 * @brief The single door: check a table, then put it in RAM at once.
 *
 * @details The table is refused, with its cause in the log, when:
 *   - it is longer than the table in RAM;
 *   - a row reads a channel that is not on the bus;
 *   - a row writes a channel that is not an input of the type on this board;
 *   - two analog rows read the same channel; two digital rows read the same channel with the
 *     same modifiers; two rows write the same input;
 *   - a row names a modifier the table does not declare;
 *   - a modifier reads a channel that is not on the bus, has a row of its own, is declared
 *     twice, or gives a tap input that is not an input of this board or that a row writes.
 *   Refused, the table in RAM does not change.  Accepted, the state of the matrix starts afresh.
 *
 * @param ram     The table in RAM of the module.
 * @param table   The table to put in place.
 * @param inputs  The inputs of the type on this board.
 *
 * @return true if the table is in place.
 */

bool remote_map_apply( RemoteMapRam& ram, const RemoteMapTable& table, const RemoteInputs& inputs );


/**
 * @brief Write the inputs from the channels of the source, through the table in RAM.
 *
 * @details Written with the identity of the board.  An empty table writes nothing.  The
 *   digital rows follow the command matrix (above); the state of the matrix is kept in @p ram.
 *
 * @param ram  The table in RAM of the module, and the state of its matrix.
 * @param bus  ComBus the channels are read from and the inputs written to.
 */

void remote_map_route( RemoteMapRam& ram, ComBus& bus );

// EOF remote_map.h
