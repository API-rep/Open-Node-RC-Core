/******************************************************************************
 * @file  cfg_check.h
 * @brief The checks of the tables of a board, before any init: every refusal, at once.
 *
 * @details The early stage of the boot (hw/README.md, the checks at boot) checks the fixed tables before it
 *   initialises anything: a refusal is an error of the firmware, and the board stops there.  The
 *   checks are pure: they read the tables only, never the hardware.  Each one reports every
 *   problem it finds, not the first one only: one reading of the log is enough to fix them all.
 *
 *   Two checks here:
 *   - the ports of a board (cfg_check_board_ports()): a pin belongs to one port only;
 *   - the users of the ports (cfg_check_port_users()): one connector, one use.
 *
 *   What is only known at init (an expander that answers, a PWM channel free) is not checked
 *   here: the init checks it, and a problem there is the clean stop too.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <core/system/hw/board_port.h>   // BoardPort



// =============================================================================
// 1. THE REPORT
// =============================================================================

/**
 * @brief One problem found by a check.
 *
 * @details `first` and `second` name the two parts in conflict (two ports, two users of a port);
 *   `second` is nullptr when the problem has one part.  `port` names the port the two users
 *   share, nullptr for a problem of the table of ports.  `pin` is the pin in question, or -1.
 */

struct CfgProblem {
	const char* what;      ///< the problem, as a short text for the log
	const char* first;     ///< the first part in question
	const char* second;    ///< the second part; nullptr: none
	const char* port;      ///< the port the two users share; nullptr: none
	int16_t     pin;       ///< the pin in question; -1: none
};


	/// Receives each problem a check finds; `ctx` is the one given with it.
using CfgReportFn = void (*)(void* ctx, const CfgProblem& problem);


/**
 * @brief Where a check reports its problems.
 */

struct CfgReport {
	CfgReportFn fn  = nullptr;   ///< called once per problem; nullptr: the problems are only counted
	void*       ctx = nullptr;   ///< given back to `fn`
};



// =============================================================================
// 2. THE PORTS OF A BOARD
// =============================================================================

/**
 * @brief Check the table of the ports of a board: a pin belongs to one port only.
 *
 * @details The pins of a port, by what is behind it:
 *   - a DC driver output (`DcDrvPins`): its control pin, its own; its other lines (direction,
 *     enable, brake, sleep, fault), its own or those of its common instance, shared;
 *   - direct pins: each one, its own;
 *   - a channel of an expander: no pin of the controller, but the channel is its own.
 *   A pin of its own appears in no other port.  A shared line may appear in several ports (a
 *   group of bridges on one enable), always with the same role: an enable is never a sleep
 *   elsewhere.
 *
 * @param ports   The table.
 * @param count   Its size.
 * @param report  Where each problem goes.
 * @return The number of problems; 0: the table is right.
 */

uint8_t cfg_check_board_ports(const BoardPort* ports, uint8_t count, const CfgReport& report);



// =============================================================================
// 3. THE USERS OF THE PORTS
// =============================================================================

/**
 * @brief One user of a port: a device, or a link.
 */

struct PortUser {
	const BoardPort* port;   ///< the port it uses; nullptr: none, not checked
	const char*      name;   ///< its name, for the log
};


/**
 * @brief Check the users of the ports: one connector, one use.
 *
 * @details Two users on the same port are refused, whoever they are: two devices, a device and a
 *   link, two links.  A user without a port is left to its own check.
 *
 * @param users   Every user of the board: its DC devices, its servos, its links.
 * @param count   Their number.
 * @param report  Where each problem goes.
 * @return The number of problems; 0: each port has one use at most.
 */

uint8_t cfg_check_port_users(const PortUser* users, uint8_t count, const CfgReport& report);

// EOF cfg_check.h
