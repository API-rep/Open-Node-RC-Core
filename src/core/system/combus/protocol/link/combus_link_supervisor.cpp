/******************************************************************************
 * @file  combus_link_supervisor.cpp
 * @brief Supervisor of the running links: their state, their loss, and their safe values.
 *****************************************************************************/

#include "combus_link_supervisor.h"

#include <Arduino.h>  // millis()

#include <core/system/combus/protocol/combus_rx.h>                       // combus_rx_is_alive(), combus_rx_set_mode()
#include <core/system/combus/protocol/combus_tx.h>                       // combus_tx_set_active()
#include <core/system/combus/protocol/coupling/combus_coupling_watch.h>
#include <core/system/debug/logging/debug.h>
#include <core/system/combus/combus_access.h>   // combus_link_set_raw_analog(), combus_link_set_digital()
#include <core/system/combus/combus_res.h>      // CbusNeutral

#include "combus.h"   // AnalogComBusID, DigitalComBusID

	// The default safe value of an analog channel, a literal in combus_defs.h, is the neutral.
static_assert(AnalogComBus{}.safe == CbusNeutral, "AnalogComBus::safe must default to CbusNeutral");



// =============================================================================
// 1. STORAGE AND HELPERS
// =============================================================================

	// The links under watch, stored by the caller (see combus_link_supervisor_start()).
static ComLinkRuntime* s_watched      = nullptr;
static uint8_t         s_watchedCount = 0u;


/**
 * @brief Coupling frame bridge. Hands a frame received on a watched link to its pairing.
 *
 * @param linkIdx  Index of the link.
 * @param frame    Coupling frame received.
 */

static void onCouplingFrame( uint8_t linkIdx, const CouplingFrame& frame )
{
		// Check for a coupled link under watch
	if (!s_watched || linkIdx >= s_watchedCount || !s_watched[linkIdx].coupling.dev) { return; }

	ComLinkRuntime& rt = s_watched[linkIdx];

	combus_pairing_on_frame(rt.coupling.pairing, *rt.coupling.dev, rt.coupling.role, frame, millis());
}


/**
 * @brief Loss with a grace. Lost, or never seen once the startup grace has elapsed.
 *
 * @param linkIdx  Index of the link.
 *
 * @return true if the link counts as lost.
 */

static bool lostAfterGrace( uint8_t linkIdx )
{
	switch (combus_link_state(linkIdx)) {
		case ComLinkState::LOST:
			return true;
		case ComLinkState::NEVER_SEEN:
			return (millis() - s_watched[linkIdx].watch.watchStartMs) >= s_watched[linkIdx].watch.startupGraceMs;
		case ComLinkState::ALIVE:
		default:
			return false;
	}
}


/**
 * @brief Safe values of a link without a table. Takes back what this board receives on such a link.
 *
 * @details Without a table, a frame writes each channel whose direction on this kind of
 *   link includes Downlink (combus_frame_apply()): between boards, the direction inside
 *   the node; to another node, the direction between nodes.  The same channels get back
 *   their declared safe value, with the identity of the link.  A both_or channel is left
 *   out: a frame never writes it.  A direction says that this board receives a channel,
 *   not from which link: on a board with several links of the same scope, the other links
 *   still alive then apply their last frame again, at once, through their table if they
 *   have one, so that only what the lost link brought keeps its safe value.
 *
 * @param lostIdx  Index of the link lost.
 * @param scope    Scope of the link lost.
 * @param bus      ComBus written.
 */

static void takeBackReceived( uint8_t lostIdx, LinkScope scope, ComBus& bus )
{
	const bool      interNode = (scope == LinkScope::INTER_NODE);
	const ChanLayer caller    = interNode ? ChanLayer::BASE : ChanLayer::SYSTEM;

		// Direction of a channel on this kind of link
	auto receives = [interNode]( const ChanFlow& flow ) {
		const Direction d = interNode ? flow.betweenNodes : flow.betweenBoards;

		return (static_cast<uint8_t>(d) & static_cast<uint8_t>(Direction::Downlink)) != 0u;
	};

		// Each analog channel this board receives
	for (uint8_t id = 0u; id < static_cast<uint8_t>(AnalogComBusID::CH_COUNT); ++id) {
		if (!receives(bus.analogBus[id].flow)) { continue; }

		combus_link_set_raw_analog(bus, static_cast<AnalogComBusID>(id), bus.analogBus[id].safe, caller);
	}

		// Each digital channel this board receives, both_or left out
	for (uint8_t id = 0u; id < static_cast<uint8_t>(DigitalComBusID::CH_COUNT); ++id) {
		if (!receives(bus.digitalBus[id].flow) || bus.digitalBus[id].bothOr.enabled) { continue; }

		combus_link_set_digital(bus, static_cast<DigitalComBusID>(id), bus.digitalBus[id].safe, caller);
	}

		// Each other link of this scope, alive: its last frame again, through its table if any
	for (uint8_t j = 0u; j < s_watchedCount; ++j) {
		const ComLinkRuntime& other = s_watched[j];

		if (j == lostIdx || !other.watch.receives || other.dev->scope != scope || other.dev->source) { continue; }
		if (combus_link_state(j) != ComLinkState::ALIVE) { continue; }

		combus_rx_apply_snapshot(j, bus, caller);
	}
}



// =============================================================================
// 2. API
// =============================================================================

/**
 * @brief Start of the supervision. Sets each link to a fresh state, and its grace to now.
 *
 * @details For each link, in order:
 *   1. The startup grace starts now, and nothing is reported lost yet.
 *   2. A coupled link starts off, until it is paired.
 *   3. A receiving link gives its timeout to the RX module, which needs it to ignore
 *      silent links in the both_or merge.
 */

void combus_link_supervisor_start( ComLinkRuntime* runtime, uint8_t count )
{
	s_watched      = runtime;
	s_watchedCount = count;

	combus_coupling_set_rx_handler(onCouplingFrame);

	const uint32_t now = millis();

		// Each link
	for (uint8_t i = 0u; i < count; ++i) {
			// 1. Fresh state
		runtime[i].watch.watchStartMs = now;
		runtime[i].watch.reportedLost = false;
		(void)combus_rx_take_applied(i);   // a frame of an earlier start is not this link's
		runtime[i].coupling.coupled   = false;
		runtime[i].coupling.pairing   = {};

			// 2. A coupled link starts off
		if (runtime[i].coupling.dev) {
			combus_tx_set_active(i, false);
			combus_rx_set_mode(i, CombusRxMode::OFF);
		}

			// 3. Timeout for the both_or merge
		if (runtime[i].watch.receives) { combus_rx_set_link_timeout(i, runtime[i].watch.linkTimeoutMs); }
	}
}


/**
 * @brief Supervision pass. Follows the couplings, then the loss of each link.
 *
 * @details First the passive couplers.  Then, for each link, in order:
 *   0. A link refused at init: only the hitch of a coupled one is watched.
 *   1. Coupling: step the pairing, write the contributors.  An unhitched link stops here.
 *   2. A link that only transmits has nothing to watch.
 *   3. A link not alive that applied a frame since its last safe values: safe values,
 *      through its table or, without one, on the channels it brings, so that a relaying
 *      node passes on the safe value as it is.  The count of the frames applied, not the
 *      last state seen: a frame applied then dropped within one pass of the reception is
 *      taken back too.  Not a command source: it writes no bus, the source manager takes
 *      its inputs back.
 *   4. Log the loss and the recovery, once per change.
 *   Last, the contributors of the loss, by scope, written on every cycle.  On a board
 *   that runs the source manager (a source module: HAS_REMOTE_NODE, HAS_REMOTE_PS4),
 *   the source manager writes NODE_LINK_FAIL instead: one writer per contributor.
 */

void combus_link_supervisor_update( ComBus& bus )
{
	combus_couplings_update(bus);

		// Each link
	for (uint8_t i = 0u; i < s_watchedCount; ++i) {
		ComLinkRuntime& rt = s_watched[i];

			// 0. Refused at init
		if (rt.watch.refused) {
			if (rt.dev && rt.dev->activation == LinkActivation::ON_COUPLING && rt.dev->coupling) {
				combus_coupling_follow_refused(rt, bus);
			}
			continue;
		}

			// 1. Coupling
		if (rt.coupling.dev) {
			combus_coupling_follow(rt, i, bus);
			combus_coupling_publish(rt, bus, lostAfterGrace(i));

			if (!rt.coupling.coupled) { continue; }
		}

			// 2. Link that only transmits
		if (!rt.watch.receives) { continue; }

			// 3. Safe values on the loss
		const bool alive = (combus_link_state(i) == ComLinkState::ALIVE);

		if (!alive && !rt.dev->source && combus_rx_take_applied(i)) {
				// Through its table, or the channels it brings without one
			if (rt.dev->peer) { combus_link_take_back_safe_values(*rt.dev->peer, bus); }
			else              { takeBackReceived(i, rt.dev->scope, bus); }

			sys_log_warn("[COMBUS_LINKS] link '%s': received channels back to their safe value\n",
			             rt.dev->name ? rt.dev->name : "?");
		}

			// 4. Log the changes
		const bool lost = lostAfterGrace(i);

		if (lost == rt.watch.reportedLost) { continue; }

		rt.watch.reportedLost = lost;

		if (lost) {
			sys_log_warn("[COMBUS_LINKS] link '%s' lost (%s)\n", rt.dev->name ? rt.dev->name : "?",
			             rt.dev->scope == LinkScope::INTRA_NODE ? "between boards" : "to another node");
		} else {
			sys_log_info("[COMBUS_LINKS] link '%s' back\n", rt.dev->name ? rt.dev->name : "?");
		}
	}

		// Contributors of the loss; NODE_LINK_FAIL by the source manager where it runs
#if defined(HAS_FAILSAFE) && defined(HAS_NODE_LINK_FAILSAFE) && !defined(HAS_REMOTE_NODE) && !defined(HAS_REMOTE_PS4)
	combus_set_digital(bus, DigitalComBusID::NODE_LINK_FAIL, combus_links_lost(LinkScope::INTER_NODE));
#endif
#if defined(HAS_FAILSAFE) && defined(HAS_BOARD_LINK_FAILSAFE)
	combus_set_digital(bus, DigitalComBusID::BOARD_LINK_FAIL, combus_links_lost(LinkScope::INTRA_NODE));
#endif
}


	/// A link never seen is not lost here: only combus_links_lost() and the grace decide that.
ComLinkState combus_link_state( uint8_t linkIdx )
{
	if (linkIdx >= s_watchedCount || !s_watched[linkIdx].watch.receives) { return ComLinkState::NEVER_SEEN; }

		// Check for a first frame, then for a recent one
	if (combus_rx_age_ms(linkIdx) == UINT32_MAX)                             { return ComLinkState::NEVER_SEEN; }
	if (combus_rx_is_alive(linkIdx, s_watched[linkIdx].watch.linkTimeoutMs)) { return ComLinkState::ALIVE; }

	return ComLinkState::LOST;
}


/**
 * @brief Loss by scope. Feeds NODE_LINK_FAIL and BOARD_LINK_FAIL.
 *
 * @details A link to another node counts at once, since that node may not be there.  A
 *   link between boards waits for the startup grace, since the boards start together.
 *   A command source never counts: the source manager counts it, so that a machine
 *   driven by another source is not at fault because its remote is away.
 *
 *   A link refused at init counts as a link that never speaks: where it would count,
 *   with the same grace.  A row without its description counts in both scopes.
 */

bool combus_links_lost( LinkScope scope )
{
		// Each link
	for (uint8_t i = 0u; i < s_watchedCount; ++i) {
		const ComLinkRuntime& rt = s_watched[i];

			// Check that this link counts: a coupled link has its own contributor, a command source the source manager
		const bool receives = rt.watch.refused ? rt.watch.refusedReceives : rt.watch.receives;

		if (!receives) { continue; }

		if (rt.dev && (rt.dev->scope != scope || rt.dev->activation == LinkActivation::ON_COUPLING || rt.dev->source)) {
			continue;
		}

		if (scope == LinkScope::INTER_NODE && combus_link_state(i) != ComLinkState::ALIVE) { return true; }
		if (scope == LinkScope::INTRA_NODE && lostAfterGrace(i))                           { return true; }
	}

	return false;
}


/**
 * @brief Safe values. Takes back what this node had received from a link now gone.
 *
 * @details Each received channel gets back its declared safe value (`safe`, the
 *   `value:` of its .cb).  The positions this node sends do not move.  A both_or
 *   position is skipped: a frame never writes it, and the merge ignores a link that is
 *   not alive.
 */

void combus_link_take_back_safe_values( const ComPeerLink& peer, ComBus& bus, ChanLayer caller )
{
		// Each analog position this node receives
	for (uint8_t p = 0u; p < peer.analog.count; ++p) {
		if (!peer.analog.rx[p]) { continue; }

		const uint8_t id = peer.analog.ids[p];
		combus_link_set_raw_analog(bus, static_cast<AnalogComBusID>(id), bus.analogBus[id].safe, caller);
	}

		// Each digital position this node receives, both_or left out
	for (uint8_t p = 0u; p < peer.digital.count; ++p) {
		const uint8_t id = peer.digital.ids[p];
		if (!peer.digital.rx[p] || bus.digitalBus[id].bothOr.enabled) { continue; }

		combus_link_set_digital(bus, static_cast<DigitalComBusID>(id), bus.digitalBus[id].safe, caller);
	}
}


	/// Pairing state read by the tests, without a whole snapshot.
PairingState combus_links_pairing_state( uint8_t linkIdx )
{
	if (!s_watched || linkIdx >= s_watchedCount || !s_watched[linkIdx].coupling.dev) { return PairingState::DETACHED; }

	return s_watched[linkIdx].coupling.pairing.state;
}



// =============================================================================
// 3. SNAPSHOTS FOR THE DASHBOARDS
// =============================================================================

	/// Nothing under watch counts as no link.
uint8_t combus_links_count( void )
{
	return s_watched ? s_watchedCount : 0u;
}


	/// A copy: the dashboards never read the internal structures of the links.
bool combus_links_view( uint8_t linkIdx, ComLinkView& out )
{
	if (!s_watched || linkIdx >= s_watchedCount) { return false; }

	const ComLinkRuntime& rt = s_watched[linkIdx];

	out                = ComLinkView{};

		// Check for a description: an empty slot keeps the defaults of the view
	if (rt.dev) {
		out.name  = rt.dev->name;
		out.scope = rt.dev->scope;
		out.peer  = rt.dev->peer;
	}

	out.receives       = rt.watch.receives;
	out.refused        = rt.watch.refused;
	out.linkTimeoutMs  = rt.watch.linkTimeoutMs;
	out.startupGraceMs = rt.watch.startupGraceMs;
	out.state          = combus_link_state(linkIdx);
	out.contractStable = rt.handshake.contractValidated;
	out.nextMode       = rt.handshake.nextMode;
	out.rxAgeMs        = combus_rx_age_ms(linkIdx);
	out.coupling       = rt.coupling.dev;
	out.pairing        = rt.coupling.pairing;

	return true;
}

// EOF combus_link_supervisor.cpp
