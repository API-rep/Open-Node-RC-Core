/******************************************************************************
 * @file  remote_node_source.h
 * @brief The remote of the project as a command source: its link, read by a module.
 *
 * @details The link of the machine with its remote is a command source (ComDev::source):
 *   it keeps all it has (handshake, table, MD5, age, loss), but writes no bus.  Its
 *   frames stay in the snapshot, which this module reads:
 *   - alive: the link is alive, with a valid snapshot;
 *   - mapper: the table the builder generates for the link (kRemoteLink), applied to
 *     the snapshot with the identity of the board (combus_rx_apply_snapshot()): the
 *     inputs of the type, and nothing else;
 *   - the module writes nothing at the loss: the source manager sends the inputs back
 *     to their safe value whenever no source drives.
 *   Plugged into the source manager (remote_source.h) through remote_node_poll() and
 *   remote_node_apply(), with a RemoteNodeSource as context.
 *   Design: src/core/system/input/README.md.
 *****************************************************************************/
#pragma once

#if defined(HAS_REMOTE_NODE)

#if !defined(HAS_REMOTE)
#error "HAS_REMOTE_NODE needs HAS_REMOTE: a command source writes the inputs of the board that acquires the commands"
#endif

#include <stdint.h>
#include <stdbool.h>

#include <core/config/machines/combus_types.h>                        // ComBus



// =============================================================================
// 1. THE MODULE
// =============================================================================

/**
 * @brief The remote module: which link.
 */

struct RemoteNodeSource {
	uint8_t linkIdx;   ///< slot of the link in the pool (order of the board table)
};



// =============================================================================
// 2. API
// =============================================================================

/**
 * @brief RemoteSourceDev::poll of the remote. Alive while the link is.
 *
 * @details Alive: the link is ALIVE (combus_link_state()) and its snapshot valid.
 *
 * @param bus  Unused: nothing is written here.
 * @param ctx  The RemoteNodeSource.
 *
 * @return true if the remote is alive.
 */

bool remote_node_poll( ComBus& bus, void* ctx );


/**
 * @brief RemoteSourceDev::apply of the remote. The snapshot to the bus, through the table.
 *
 * @param bus  ComBus the positions received are written to.
 * @param ctx  The RemoteNodeSource.
 */

void remote_node_apply( ComBus& bus, void* ctx );


#endif  // HAS_REMOTE_NODE

// EOF remote_node_source.h
