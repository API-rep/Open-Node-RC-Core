/******************************************************************************
 * @file  remote_map.cpp
 * @brief Mapper of a command source: the channels of the source → the inputs of the type.
 *****************************************************************************/

#include "remote_map.h"

#include <core/system/combus/combus_access.h>   // combus_get_raw_analog(), combus_set_raw_analog(), combus_set_analog(), combus_logical_of(), combus_set_digital()
#include <core/system/debug/logging/debug.h>

#include <Arduino.h>   // millis(): the pulse of a modifier tapped alone



// =============================================================================
// 1. CHECKS
// =============================================================================

	/// True if @p id is one of the analog inputs.
static bool isAnalogInput( const RemoteInputs& inputs, AnalogComBusID id )
{
		// Each analog input
	for (uint8_t i = 0u; i < inputs.analog.count; ++i) {
		if (inputs.analog.ids[i] == id) { return true; }
	}

	return false;
}


	/// True if @p id is one of the digital inputs.
static bool isDigitalInput( const RemoteInputs& inputs, DigitalComBusID id )
{
		// Each digital input
	for (uint8_t i = 0u; i < inputs.digital.count; ++i) {
		if (inputs.digital.ids[i] == id) { return true; }
	}

	return false;
}


/**
 * @brief Analog rows. Checks the bounds, the targets and the duplicates.
 *
 * @param table   The table to check.
 * @param inputs  The inputs of the type on this board.
 *
 * @return true if every analog row is valid.
 */

static bool analogRowsOk( const RemoteMapTable& table, const RemoteInputs& inputs )
{
	const uint8_t chCount = static_cast<uint8_t>(AnalogComBusID::CH_COUNT);

		// Each analog row
	for (uint8_t i = 0u; i < table.analog.count; ++i) {
		const RemoteAnalogRoute& r = table.analog.rows[i];

			// Check the channel read, then the input written
		if (static_cast<uint8_t>(r.from) >= chCount) {
			sys_log_err("[REMOTE_MAP] table '%s': analog row %u reads channel %u, not on the bus\n",
			            table.name, (unsigned)i, (unsigned)r.from);
			return false;
		}
		if (!isAnalogInput(inputs, r.to)) {
			sys_log_err("[REMOTE_MAP] table '%s': analog row %u writes channel %u, not an input of this board\n",
			            table.name, (unsigned)i, (unsigned)r.to);
			return false;
		}

			// Check the rows after it for the same channel or the same input
		for (uint8_t j = i + 1u; j < table.analog.count; ++j) {
			if (table.analog.rows[j].from == r.from || table.analog.rows[j].to == r.to) {
				sys_log_err("[REMOTE_MAP] table '%s': analog rows %u and %u share a channel or an input\n",
				            table.name, (unsigned)i, (unsigned)j);
				return false;
			}
		}
	}

	return true;
}


/**
 * @brief Digital rows. Checks the bounds, the targets and the duplicates.
 *
 * @param table   The table to check.
 * @param inputs  The inputs of the type on this board.
 *
 * @return true if every digital row is valid.
 */

static bool digitalRowsOk( const RemoteMapTable& table, const RemoteInputs& inputs )
{
	const uint8_t chCount = static_cast<uint8_t>(DigitalComBusID::CH_COUNT);
	const uint8_t known   = static_cast<uint8_t>((1u << table.modifiers.count) - 1u);   // the bits of the declared modifiers

		// Each digital row
	for (uint8_t i = 0u; i < table.digital.count; ++i) {
		const RemoteDigitalRoute& r = table.digital.rows[i];

			// Check the channel read, then the input written, then its modifiers
		if (static_cast<uint8_t>(r.from) >= chCount) {
			sys_log_err("[REMOTE_MAP] table '%s': digital row %u reads channel %u, not on the bus\n",
			            table.name, (unsigned)i, (unsigned)r.from);
			return false;
		}
		if (!isDigitalInput(inputs, r.to)) {
			sys_log_err("[REMOTE_MAP] table '%s': digital row %u writes channel %u, not an input of this board\n",
			            table.name, (unsigned)i, (unsigned)r.to);
			return false;
		}
		if ((r.mods & ~known) != 0u) {
			sys_log_err("[REMOTE_MAP] table '%s': digital row %u names a modifier the table does not declare\n",
			            table.name, (unsigned)i);
			return false;
		}

			// Check the rows after it: the same channel with the same modifiers, or the same input
		for (uint8_t j = i + 1u; j < table.digital.count; ++j) {
			const RemoteDigitalRoute& o = table.digital.rows[j];
			if ((o.from == r.from && o.mods == r.mods) || o.to == r.to) {
				sys_log_err("[REMOTE_MAP] table '%s': digital rows %u and %u share a channel and its modifiers, or an input\n",
				            table.name, (unsigned)i, (unsigned)j);
				return false;
			}
		}
	}

	return true;
}


/**
 * @brief Modifiers. Checks their number, their channels, their tap inputs.
 *
 * @details A modifier reads a channel of the bus, never one a row reads (it has no row of its
 *   own), once; its tap input is an input of this board, no row writes it, no other modifier
 *   gives it.
 *
 * @param table   The table to check.
 * @param inputs  The inputs of the type on this board.
 *
 * @return true if every modifier is valid.
 */

static bool modifiersOk( const RemoteMapTable& table, const RemoteInputs& inputs )
{
	const uint8_t chCount = static_cast<uint8_t>(DigitalComBusID::CH_COUNT);

		// Each modifier
	for (uint8_t m = 0u; m < table.modifiers.count; ++m) {
		const RemoteModifier& mod = table.modifiers.rows[m];

		if (static_cast<uint8_t>(mod.from) >= chCount) {
			sys_log_err("[REMOTE_MAP] table '%s': modifier %u reads channel %u, not on the bus\n",
			            table.name, (unsigned)m, (unsigned)mod.from);
			return false;
		}
		if (!isDigitalInput(inputs, mod.tap)) {
			sys_log_err("[REMOTE_MAP] table '%s': modifier %u gives channel %u, not an input of this board\n",
			            table.name, (unsigned)m, (unsigned)mod.tap);
			return false;
		}

			// Check the rows: a modifier has none, and no row writes its tap input
		for (uint8_t i = 0u; i < table.digital.count; ++i) {
			if (table.digital.rows[i].from == mod.from || table.digital.rows[i].to == mod.tap) {
				sys_log_err("[REMOTE_MAP] table '%s': modifier %u shares its button or its tap input with digital row %u\n",
				            table.name, (unsigned)m, (unsigned)i);
				return false;
			}
		}

			// Check the modifiers after it
		for (uint8_t n = m + 1u; n < table.modifiers.count; ++n) {
			if (table.modifiers.rows[n].from == mod.from || table.modifiers.rows[n].tap == mod.tap) {
				sys_log_err("[REMOTE_MAP] table '%s': modifiers %u and %u share a button or a tap input\n",
				            table.name, (unsigned)m, (unsigned)n);
				return false;
			}
		}
	}

	return true;
}



// =============================================================================
// 2. API
// =============================================================================

/**
 * @brief Single door. Checks the whole table first, then copies it at once.
 *
 * @details In order:
 *   1. The size: a table longer than the RAM, or rows announced and not given, is
 *      refused before any row is read.
 *   2. The rows, analog then digital (bounds, targets, duplicates).
 *   3. Only then the copy: a refused table never leaves half a table in RAM.
 */

bool remote_map_apply( RemoteMapRam& ram, const RemoteMapTable& table, const RemoteInputs& inputs )
{
	const char* name = table.name ? table.name : "?";

		// 1. Size
	if (table.analog.count > kRemoteMapMaxAnalog || table.digital.count > kRemoteMapMaxDigital
	 || table.modifiers.count > kRemoteMapMaxModifiers) {
		sys_log_err("[REMOTE_MAP] table '%s': %u analog rows, %u digital rows, %u modifiers; %u, %u and %u at most\n", name,
		            (unsigned)table.analog.count, (unsigned)table.digital.count, (unsigned)table.modifiers.count,
		            (unsigned)kRemoteMapMaxAnalog, (unsigned)kRemoteMapMaxDigital, (unsigned)kRemoteMapMaxModifiers);
		return false;
	}

		// Check for rows announced and not given
	if ((table.analog.count > 0u && !table.analog.rows) || (table.digital.count > 0u && !table.digital.rows)
	 || (table.modifiers.count > 0u && !table.modifiers.rows)) {
		sys_log_err("[REMOTE_MAP] table '%s': rows announced and not given\n", name);
		return false;
	}

		// 2. Rows and modifiers
	if (!analogRowsOk(table, inputs) || !digitalRowsOk(table, inputs) || !modifiersOk(table, inputs)) {
		sys_log_err("[REMOTE_MAP] table '%s' refused, the previous one stays\n", name);
		return false;
	}

		// 3. Copy, and a fresh state of the matrix
	for (uint8_t i = 0u; i < table.analog.count; ++i)    { ram.analog[i]    = table.analog.rows[i]; }
	for (uint8_t i = 0u; i < table.digital.count; ++i)   { ram.digital[i]   = table.digital.rows[i]; }
	for (uint8_t i = 0u; i < table.modifiers.count; ++i) { ram.modifiers[i] = table.modifiers.rows[i]; }

	ram.analogCount   = table.analog.count;
	ram.digitalCount  = table.digital.count;
	ram.modifierCount = table.modifiers.count;
	ram.name          = name;
	ram.state         = {};

	sys_log_info("[REMOTE_MAP] table '%s' in place (%u analog, %u digital, %u modifiers)\n", name,
	             (unsigned)ram.analogCount, (unsigned)ram.digitalCount, (unsigned)ram.modifierCount);

	return true;
}


/**
 * @brief The routing of the table: each input from its channel of the source.
 *
 * @details The inversion is the only computation of an analog row.  A centred input is mirrored
 *   around its neutral, so that a stick at rest stays at rest; another one on its range.
 *   The digital rows follow the command matrix (routeDigital()).
 */

static void routeDigital( RemoteMapRam& ram, ComBus& bus );

void remote_map_route( RemoteMapRam& ram, ComBus& bus )
{
		// Each analog row
	for (uint8_t i = 0u; i < ram.analogCount; ++i) {
		const RemoteAnalogRoute& r = ram.analog[i];
		const uint16_t           v = combus_get_raw_analog(bus, r.from);

		if (!r.inverted) {
			combus_set_raw_analog(bus, r.to, v);
		} else if (bus.analogBus[static_cast<uint8_t>(r.to)].zeroAtNeutral) {
			combus_set_analog(bus, r.to, -combus_logical_of(bus, r.to, v));     // around the neutral
		} else {
			combus_set_raw_analog(bus, r.to, static_cast<uint16_t>(bus.analogBusMaxVal - v));
		}
	}

	routeDigital(ram, bus);
}


/**
 * @brief The digital rows, through the command matrix.
 *
 * @details In order:
 *   1. The modifiers held now, as a mask; a modifier just pressed starts unused.  Two modifiers
 *      held: neither is alone, both are used.
 *   2. Each row: at the press of its button, it is picked if its mask is exactly the modifiers
 *      held; it stays picked until the release of its button.  The press marks the modifiers
 *      held used, a row picked or not.  A row picked writes its button, another one its rest.
 *   3. Each modifier: released unused (tapped alone), its tap input
 *      gets a pulse of kRemoteTapPulseMs.  Its tap input is written on every routing.
 *   Without modifiers in the table, every row has the mask 0 and is picked at every press:
 *   the routing of the former mapper.
 */

	/// Marks the modifiers of @p held used: none of them gives its tap at its release.
static void markUsed( RemoteMapState& st, uint8_t held, uint8_t count )
{
	for (uint8_t m = 0u; m < count; ++m) {
		if (held & (1u << m)) { st.modUsed[m] = true; }
	}
}


static void routeDigital( RemoteMapRam& ram, ComBus& bus )
{
	RemoteMapState& st  = ram.state;
	const uint32_t  now = millis();

		// 1. The modifiers held now; a modifier just pressed starts unused, before the rows mark it
	uint8_t held = 0u;
	for (uint8_t m = 0u; m < ram.modifierCount; ++m) {
		if (bus.digitalBus[static_cast<uint8_t>(ram.modifiers[m].from)].value) {
			held |= static_cast<uint8_t>(1u << m);
			if (!st.modPrev[m]) { st.modUsed[m] = false; }
		}
	}
	if ((held & (held - 1u)) != 0u) { markUsed(st, held, ram.modifierCount); }   // two modifiers held: neither alone

		// 2. Each row: picked at the press of its button, kept until its release
	for (uint8_t i = 0u; i < ram.digitalCount; ++i) {
		const RemoteDigitalRoute& r       = ram.digital[i];
		const bool                pressed = bus.digitalBus[static_cast<uint8_t>(r.from)].value;

		if (pressed && !st.rowPrev[i]) {
			st.rowActive[i] = (r.mods == held);
			markUsed(st, held, ram.modifierCount);   // a button pressed: the modifiers held are not alone
		}
		if (!pressed) { st.rowActive[i] = false; }
		st.rowPrev[i] = pressed;

		combus_set_digital(bus, r.to, (st.rowActive[i] && pressed) != r.inverted);
	}

		// 3. Each modifier: tapped alone, a pulse on its tap input
	for (uint8_t m = 0u; m < ram.modifierCount; ++m) {
		const bool isHeld = (held & (1u << m)) != 0u;

		if (!isHeld && st.modPrev[m] && !st.modUsed[m]) {
			st.tapOn[m] = true;
			st.tapMs[m] = now;
		}
		if (st.tapOn[m] && (now - st.tapMs[m]) >= kRemoteTapPulseMs) { st.tapOn[m] = false; }
		st.modPrev[m] = isHeld;

		combus_set_digital(bus, ram.modifiers[m].tap, st.tapOn[m]);
	}
}

// EOF remote_map.cpp
