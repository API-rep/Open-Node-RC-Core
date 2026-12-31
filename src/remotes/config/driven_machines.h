/*!****************************************************************************
 * @file  driven_machines.h
 * @brief The machines driven by this remote, and the link to each.
 *
 * @details One entry per driven machine: its name, its ComBus and the link to it.
 *   The remote drives one machine type (-D MACHINE_TYPE_<TYPE>): its ComBus is the
 *   BASE view of that type, mirrored by the ComBus Builder (what the machine
 *   receives, the remote sends).
 *
 *   The link carries only what the remote sends: its own table and MD5
 *   (combus::peer::kRemoteLink), the same whether the machine has couplers or not;
 *   no pairing.
 *
 *   TODO(chantier 4): several machines only fill this table, with one ComBus per
 *   machine type (generated namespaces).
 *******************************************************************************///
#pragma once

#include <core/system/combus/protocol/link/combus_link_defs.h>   // ComDev, ComDevMap, ComProtocolCfg
#include <core/system/hw/com_port.h>                             // ComPortCfg
#include <combus.h>                                              // generated: comBus, the mirrored BASE view
#include <combus_peer_links.h>                                   // generated: combus::peer::kRemoteLink



	/// Protocol of the link to a machine: line rate, transmit rate, timeout, startup grace.
inline constexpr ComProtocolCfg kComProtoMachine = { 115200u, 50u, 250u, 3000u };

	/// The link to a machine: between nodes, both ways, its own table, no pairing.
inline constexpr ComDev kComDevMachine = {
	"machine", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
	&kComProtoMachine, LinkActivation::ALWAYS, nullptr, &combus::peer::kRemoteLink
};

	/// The pins of the port to the machine: GPIO 17 TX / 16 RX.  The test env of the link moves them to the
	/// TX<->RX jumper of the bench (18 / 19).
#ifndef REMOTE_MACHINE_TX_PIN
#define REMOTE_MACHINE_TX_PIN 17
#endif
#ifndef REMOTE_MACHINE_RX_PIN
#define REMOTE_MACHINE_RX_PIN 16
#endif

	/// The connector of the remote board to the machine: TX then RX (see above), a LOGIC UART.
	/// TODO(chantier 4): from a board configuration of the remote.
inline const DirectPins kPinsMachine      = { .pins = { REMOTE_MACHINE_TX_PIN, REMOTE_MACHINE_RX_PIN }, .pinCount = 2u };
inline const BoardPort  kConnectorMachine = { .infoName = "machine", .portCaps = PortCap::UART,
                                              .signalPower = SignalPower::LOGIC, .hw = &kPinsMachine };

	/// The port of the remote board to the machine: UART2, on its connector.
inline const ComPortCfg kPortMachine = ComPortCfg::makeUart("machine", kConnectorMachine, { 2, 115200u });


/**
 * @brief A machine driven by this remote.
 */

struct DrivenMachine {
	const char*    name;   ///< for the logs: the machine type
	ComBus*        bus;    ///< its ComBus, one per machine type
	ComDevMap      link;   ///< the link to it
};

	/// The driven machines: one today.
inline const DrivenMachine kDrivenMachines[] = {
	{ "dumper_truck", &comBus, { &kComDevMachine, &kPortMachine, LinkEnd::TX_RX } },
};

inline constexpr uint8_t kDrivenMachineCount = sizeof(kDrivenMachines) / sizeof(kDrivenMachines[0]);

// EOF driven_machines.h
