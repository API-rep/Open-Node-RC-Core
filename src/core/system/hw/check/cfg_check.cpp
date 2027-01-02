/******************************************************************************
 * @file  cfg_check.cpp
 * @brief The checks of the tables of a board, before any init.
 *****************************************************************************/

#include "cfg_check.h"

#include <core/system/hw/dev/dc/dc_drv.h>   // DcDrvPins, dc_drv_pins_resolved()



// =============================================================================
// 1. THE PINS OF A PORT
// =============================================================================

	/// The role of a pin in its port: its own, or one of the lines a group of bridges may share.
enum class PinRole : uint8_t { OWN, DIR, EN, BRK, SLP, FLT };

	/// The most pins a port has: a DC driver output, its control pin and its five lines.
static constexpr uint8_t kPortPinsMax = 6u;


/**
 * @brief The pins of a port, with their role.
 */

struct PortPins {
	uint8_t pin[kPortPinsMax];
	PinRole role[kPortPinsMax];
	uint8_t count = 0u;
};


	/// Add one pin to the pins of a port.
static void addPin(PortPins& out, uint8_t pin, PinRole role)
{
		// Check
	if (out.count >= kPortPinsMax) { return; }

	out.pin[out.count]  = pin;
	out.role[out.count] = role;
	++out.count;
}


	/// Add one line of a DC driver output, when it is set.
static void addLine(PortPins& out, const std::optional<uint8_t>& pin, PinRole role)
{
	if (pin.has_value()) { addPin(out, *pin, role); }
}


/**
 * @brief The pins of the controller behind a port.
 *
 * @details A DC driver output: its control pin (its own), then its lines, resolved with its
 *   common instance (shared).  Direct pins: each one, its own.  A channel of an expander: none.
 *
 * @param port  The port.
 * @return Its pins.
 */

static PortPins pinsOf(const BoardPort& port)
{
	PortPins out;

	if (const DcDrvPins* const* drv = std::get_if<const DcDrvPins*>(&port.hw)) {
			// Check
		if (*drv == nullptr) { return out; }

		const DcDrvPins pins = dc_drv_pins_resolved(**drv);

		addPin (out, pins.ctrlPin, PinRole::OWN);
		addLine(out, pins.dirPin,  PinRole::DIR);
		addLine(out, pins.enPin,   PinRole::EN);
		addLine(out, pins.brkPin,  PinRole::BRK);
		addLine(out, pins.slpPin,  PinRole::SLP);
		addLine(out, pins.fltPin,  PinRole::FLT);
		return out;
	}

	if (const DirectPins* const* direct = std::get_if<const DirectPins*>(&port.hw)) {
			// Check
		if (*direct == nullptr) { return out; }

		const uint8_t count = ((*direct)->pinCount < kDirectPinsMax) ? (*direct)->pinCount : kDirectPinsMax;

		for (uint8_t i = 0u; i < count; ++i) { addPin(out, (*direct)->pins[i], PinRole::OWN); }
	}

	return out;
}


	/// Send one problem to the report, when it has a receiver.
static void send(const CfgReport& report, const CfgProblem& problem)
{
	if (report.fn != nullptr) { report.fn(report.ctx, problem); }
}


	/// The name of a port, for the log.
static const char* nameOf(const BoardPort& port)
{
	return (port.infoName != nullptr) ? port.infoName : "?";
}



// =============================================================================
// 2. THE PORTS OF A BOARD
// =============================================================================

/**
 * @brief Check the table of the ports of a board.
 *
 * @details Steps:
 *   1. each port alone: a pin twice in it;
 *   2. each pair of ports: a pin in both, refused unless it is a shared line with the same role
 *      in both (a shared line with two roles is refused too); a channel of an expander in both.
 *   Each pair is seen once: a pin in three ports gives one problem per pair.
 */

uint8_t cfg_check_board_ports(const BoardPort* ports, uint8_t count, const CfgReport& report)
{
	uint8_t problems = 0u;

		// Check
	if (ports == nullptr) { return 0u; }

	for (uint8_t i = 0u; i < count; ++i) {
		const PortPins a = pinsOf(ports[i]);

			// 1. A pin twice in one port
		for (uint8_t p = 0u; p < a.count; ++p) {
			for (uint8_t q = p + 1u; q < a.count; ++q) {
				if (a.pin[p] != a.pin[q]) { continue; }

				send(report, { "a pin twice in one port", nameOf(ports[i]), nullptr, nullptr, static_cast<int16_t>(a.pin[p]) });
				++problems;
			}
		}

			// 2. Each other port after it
		for (uint8_t j = i + 1u; j < count; ++j) {
			const PortPins b = pinsOf(ports[j]);

			for (uint8_t p = 0u; p < a.count; ++p) {
				for (uint8_t q = 0u; q < b.count; ++q) {
						// Check
					if (a.pin[p] != b.pin[q]) { continue; }

					const bool shared = (a.role[p] != PinRole::OWN && b.role[q] != PinRole::OWN);

					if (shared && a.role[p] == b.role[q]) { continue; }   // a shared line, the same role: right

					send(report, { shared ? "a shared line with two roles" : "a pin in two ports",
					               nameOf(ports[i]), nameOf(ports[j]), nullptr, static_cast<int16_t>(a.pin[p]) });
					++problems;
				}
			}

				// 2 bis. One channel of an expander in two ports
			const PortExpander* const* ea = std::get_if<const PortExpander*>(&ports[i].hw);
			const PortExpander* const* eb = std::get_if<const PortExpander*>(&ports[j].hw);

			if (ea != nullptr && eb != nullptr && *ea != nullptr && *eb != nullptr
			 && (*ea)->provider == (*eb)->provider && (*ea)->channel == (*eb)->channel) {
				send(report, { "a channel of an expander in two ports", nameOf(ports[i]), nameOf(ports[j]), nullptr, -1 });
				++problems;
			}
		}
	}

	return problems;
}



// =============================================================================
// 3. THE USERS OF THE PORTS
// =============================================================================

/**
 * @brief Check the users of the ports: one connector, one use.
 *
 * @details Each pair of users is seen once: a port with three users gives one problem per pair.
 */

uint8_t cfg_check_port_users(const PortUser* users, uint8_t count, const CfgReport& report)
{
	uint8_t problems = 0u;

		// Check
	if (users == nullptr) { return 0u; }

	for (uint8_t i = 0u; i < count; ++i) {
			// Check
		if (users[i].port == nullptr) { continue; }

		for (uint8_t j = i + 1u; j < count; ++j) {
			if (users[j].port != users[i].port) { continue; }

			send(report, { "a port with two users",
			               users[i].name ? users[i].name : "?", users[j].name ? users[j].name : "?",
			               nameOf(*users[i].port), -1 });
			++problems;
		}
	}

	return problems;
}

// EOF cfg_check.cpp
