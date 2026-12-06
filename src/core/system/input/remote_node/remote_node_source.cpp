/******************************************************************************
 * @file  remote_node_source.cpp
 * @brief The remote of the project as a command source: its link, read by a module.
 *****************************************************************************/

#if defined(HAS_REMOTE_NODE)

#include "remote_node_source.h"

#include <core/system/combus/protocol/combus_rx.h>                       // combus_rx_snapshot(), combus_rx_apply_snapshot()
#include <core/system/combus/protocol/link/combus_link_supervisor.h>     // combus_link_state()



// =============================================================================
// 1. API
// =============================================================================

/**
 * @brief Alive pass. The state of the link.
 *
 * @details Alive: the link is alive and its snapshot valid (a contract dropped invalidates
 *   it).  Nothing is written here: the source manager owns the rule "no source drives, the
 *   inputs at their safe value", at the loss as in every other case.
 */

bool remote_node_poll( ComBus& /*bus*/, void* ctx )
{
	const RemoteNodeSource& src = *static_cast<RemoteNodeSource*>(ctx);

	return (combus_link_state(src.linkIdx) == ComLinkState::ALIVE)
	    && (combus_rx_snapshot(src.linkIdx) != nullptr);
}


	/// The table of the link decides what is written: the positions this node receives.
void remote_node_apply( ComBus& bus, void* ctx )
{
	const RemoteNodeSource& src = *static_cast<RemoteNodeSource*>(ctx);

	combus_rx_apply_snapshot(src.linkIdx, bus, ChanLayer::BOARD);
}


#endif  // HAS_REMOTE_NODE

// EOF remote_node_source.cpp
