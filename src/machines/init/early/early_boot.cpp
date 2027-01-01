/******************************************************************************
 * @file  early_boot.cpp
 * @brief The early stage of the boot: the fixed tables checked before anything starts.
 *****************************************************************************/

#include "early_boot.h"

#include <Arduino.h>
#include <new>

#include <machines/config/config.h>                             // machine, boardPorts[], ErrIndicatorPin, comLinks[]
#include <core/system/debug/logging/debug.h>                    // MonitorBaud, sys_log_info()
#include <core/system/hw/check/cfg_check.h>                     // cfg_check_board_ports(), cfg_check_port_users()
#include <core/system/hw/check/cfg_halt.h>                      // cfg_halt_sink(), cfg_halt()
#include <core/system/hw/check/dc_check.h>                      // checkDrvHwConfig()
#include <core/system/hw/check/srv_check.h>                     // checkSrvHwConfig()
#include <core/system/combus/protocol/link/combus_link_setup.h> // combus_link_check()



// =============================================================================
// 1. THE CHECKS
// =============================================================================

#if !defined(NO_BOOT_CFG_CHECK)

/**
 * @brief Check each link of the board: its wiring, its rates, its port.
 *
 * @details combus_link_check() writes the reason to the log; the stop keeps the name of the link.
 */

static void checkLinks(const CfgReport& report)
{
	for (uint8_t i = 0u; i < comLinksCount; ++i) {
		const ComDevMap& map = comLinks[i];

		if (combus_link_check(map)) { continue; }

		report.fn(report.ctx, { "a link refused (its reason is in the log above)",
		                        (map.dev && map.dev->name) ? map.dev->name : "?", nullptr, nullptr, -1 });
	}
}


/**
 * @brief Check the users of the ports of the board: one connector, one use.
 *
 * @details Its users: the DC devices, the servos, the links.  The list is made for the check,
 *   then freed.
 */

static void checkUsers(const CfgReport& report)
{
	const uint16_t count = static_cast<uint16_t>(machine.dcDevCount) + machine.srvDevCount + comLinksCount;

		// Check
	if (count == 0u) { return; }

	PortUser* users = new (std::nothrow) PortUser[count];

	if (users == nullptr) {
		report.fn(report.ctx, { "no memory to check the users of the ports", "early stage", nullptr, nullptr, -1 });
		return;
	}

	uint16_t n = 0u;

	for (uint8_t i = 0u; i < machine.dcDevCount; ++i)  { users[n++] = { machine.dcDev[i].port,  machine.dcDev[i].infoName }; }
	for (uint8_t i = 0u; i < machine.srvDevCount; ++i) { users[n++] = { machine.srvDev[i].port, machine.srvDev[i].infoName }; }
	for (uint8_t i = 0u; i < comLinksCount; ++i) {
		const ComDevMap& map = comLinks[i];

		users[n++] = { map.portCfg ? map.portCfg->port : nullptr, (map.dev && map.dev->name) ? map.dev->name : "a link" };
	}

	cfg_check_port_users(users, static_cast<uint8_t>(n), report);
	delete[] users;
}

#endif  // !NO_BOOT_CFG_CHECK



// =============================================================================
// 2. THE EARLY STAGE
// =============================================================================

/**
 * @brief Run the early stage of the boot.
 *
 * @details Steps:
 *   1. the debug port, whatever the debug flags;
 *   2. the indicator of errors of the board, when it has one (ErrIndicatorPin): taken;
 *   3. every check, each problem kept by the stop: the ports of the board, the DC devices, the
 *      servos, the links, one use per port;
 *   4. a problem: the clean stop, the indicator flashing, never returns;
 *   5. else, the indicator released: its pin back to an input, free for a device.
 *   Under NO_BOOT_CFG_CHECK, nothing but the debug port: no check, no stop, no indicator.
 */

void early_boot()
{
		// 1. The debug port
	Serial.begin(MonitorBaud);

#if !defined(NO_BOOT_CFG_CHECK)
	const CfgReport sink = cfg_halt_sink();

		// 2. The indicator of errors
	cfg_halt_indicator_begin(ErrIndicatorPin, ErrIndicatorActiveHigh);

		// 3. The checks
	cfg_check_board_ports(boardPorts, PORT_COUNT, sink);
	checkDrvHwConfig(machine, sink);
	checkSrvHwConfig(machine, sink);
	checkLinks(sink);
	checkUsers(sink);

		// 4. A problem: the clean stop
	if (cfg_halt_count() > 0u) { cfg_halt(); }

		// 5. The indicator released
	if (cfg_halt_indicator().pin >= 0) {
		sys_log_info("[EARLY] indicator of errors released: GPIO%d\n", (int)cfg_halt_indicator().pin);
		cfg_halt_indicator_release();
	}

	sys_log_info("[EARLY] config check OK: %u ports, %u DC devices, %u servos, %u links\n",
	             (unsigned)PORT_COUNT, (unsigned)machine.dcDevCount,
	             (unsigned)machine.srvDevCount, (unsigned)comLinksCount);
#endif
}

// EOF early_boot.cpp
