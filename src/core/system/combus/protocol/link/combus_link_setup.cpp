/******************************************************************************
 * @file  combus_link_setup.cpp
 * @brief ComBus links from their description: validate, open the ports, start.
 *
 * @details Nothing is allocated here: every piece of state belongs to the caller.
 *****************************************************************************/

#include "combus_link_setup.h"

#include <string.h>   // memcmp()

#include <core/system/combus/protocol/link/combus_link_supervisor.h>   // combus_link_supervisor_start()
#include <core/system/hw/transport/uart_port.h>
#include <core/system/hw/controllers/controller.h>                    // controller::kUartMaxBaud
#include <core/system/combus/protocol/frame/combus_frame.h>          // CombusFrameHeaderLen, CombusFrameCrcLen
#include <core/system/combus/protocol/handshake/combus_handshake.h>   // CombusFrameHandshakeMinLen, period
#include <core/system/debug/logging/debug.h>

#include "combus.h"             // AnalogComBusID, DigitalComBusID
#include "combus_system_ids.h"  // size of the SYSTEM view
#include "combus_base_ids.h"    // size of the BASE view



// =============================================================================
// 1. HELPERS
// =============================================================================

	// The RX buffers must hold the frames of any link: smaller ones do not compile.
static_assert(sizeof(ComLinkRuntime::analogRx) / sizeof(uint16_t)
                  >= static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT)
              && sizeof(ComLinkRuntime::digitalRx) / sizeof(bool)
                  >= static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT),
              "ComLinkRuntime RX buffers smaller than the SYSTEM next set");
static_assert(static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT)  >= static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT)
              && static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT) >= static_cast<uint8_t>(DigitalComBusBaseID::CH_COUNT),
              "the SYSTEM set must contain the BASE set");


/**
 * @brief Frame size of a scope. The channel counts of the view it carries.
 *
 * @param scope     Scope of the link.
 * @param nAnalog   Number of analog channels of the view.
 * @param nDigital  Number of digital channels of the view.
 */

static void wireCounts( LinkScope scope, uint8_t& nAnalog, uint8_t& nDigital )
{
		// A link between nodes carries BASE, a link between boards SYSTEM
	if (scope == LinkScope::INTER_NODE) {
		nAnalog  = static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT);
		nDigital = static_cast<uint8_t>(DigitalComBusBaseID::CH_COUNT);
	} else {
		nAnalog  = static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT);
		nDigital = static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT);
	}
}


/**
 * @brief Frame size of a link. The counts of its view, or of its table if it has one.
 *
 * @param map       Wiring of the link.
 * @param nAnalog   Number of analog channels of its frames.
 * @param nDigital  Number of digital channels of its frames.
 */

static void linkCounts( const ComDevMap& map, uint8_t& nAnalog, uint8_t& nDigital )
{
	wireCounts(map.dev->scope, nAnalog, nDigital);

		// Check for a table: its counts replace those of the view
	if (map.dev->peer) {
		nAnalog  = map.dev->peer->analog.count;
		nDigital = map.dev->peer->digital.count;
	}
}


	/// This end sends frames.
static bool endTransmits( LinkEnd end ) { return end != LinkEnd::RX; }

	/// This end receives frames.
static bool endReceives ( LinkEnd end ) { return end != LinkEnd::TX; }


/**
 * @brief Port set-up. Claims the hardware of a wired link and gives its ComPort.
 *
 * @details An end that does not transmit, or does not receive, leaves that pin
 *   unclaimed.  Each further kind of port adds one case here.
 *
 * @param map     Wiring of the link, already validated.
 * @param pinReg  Optional pin registry.
 *
 * @return The transport, or nullptr on failure.
 */

static ComPort* setupPort( const ComDevMap& map, PinReg* pinReg )
{
	const ComPortCfg& cfg = *map.portCfg;

		// One case per kind of port
	switch (cfg.type) {
		case ComPortType::UART: {
				// Its pins, from its connector: TX first, RX second (checked by combus_link_check)
			const DirectPins& pins = *std::get<const DirectPins*>(cfg.port->hw);
			const int txPin = endTransmits(map.end) ? pins.pins[0] : -1;
			const int rxPin = endReceives (map.end) ? pins.pins[1] : -1;

			return uart_port_init(uart_serial_for(cfg.uart.index), map.dev->protocol->rate,
			                     txPin, rxPin, map.dev->name, pinReg);
		}
		case ComPortType::NONE:
		default:
			sys_log_err("[COMBUS_LINKS] link '%s': port '%s' has no usable type\n",
			            map.dev->name, cfg.name);
			return nullptr;
	}
}



// =============================================================================
// 2. CHECK AND BUILD
// =============================================================================

/**
 * @brief Line load. What this end sends, against what its line carries.
 *
 * @details The full frame of the link at the rate really sent, plus a request and an ACK
 *   of the handshake per period, in bits (10 per byte: start and stop) over the line
 *   rate.  The emission runs on a whole period in ms (1000 / txHz): a txHz that does not
 *   divide 1000 sends faster than declared, 600 Hz as 1000 Hz, 333 Hz at 333.3 frames per
 *   second.  The load is computed on that period, rounded up: never below the real one.
 *   Only an end that transmits on a UART loads its line.
 */

uint32_t combus_link_load_pct( const ComDevMap& map )
{
		// Check for an end that sends on a UART
	if (!map.dev || !map.portCfg || !map.dev->protocol || map.portCfg->type != ComPortType::UART) { return 0u; }
	if (!endTransmits(map.end) || map.dev->protocol->rate == 0u)                             { return 0u; }

	uint8_t nAnalog  = 0u;
	uint8_t nDigital = 0u;

	linkCounts(map, nAnalog, nDigital);

		// Period really sent: a whole number of ms (a txHz out of 1..1000 is refused by the check)
	const uint32_t txHz     = map.dev->protocol->txHz;
	const uint32_t periodMs = (txHz >= 1u && txHz <= 1000u) ? 1000u / txHz : 0u;

	if (periodMs == 0u) { return 0u; }

		// Bytes per period: a data frame, and the handshakes of that period
	const uint64_t frameLen   = CombusFrameHeaderLen + (nDigital + 7u) / 8u + nAnalog * 2u + CombusFrameCrcLen;
	const uint64_t hsPerSec   = 2u * CombusFrameHandshakeMinLen * 1000u / kCombusHandshakePeriodMs;
	const uint64_t bitsTimes  = (frameLen * 1000u + hsPerSec * periodMs) * 10u * 100u;   // x periodMs, over a second
	const uint64_t lineTimes  = (uint64_t)periodMs * map.dev->protocol->rate;

		// Rounded up: a line at 100.1 % reads 101 %
	return static_cast<uint32_t>((bitsTimes + lineTimes - 1u) / lineTimes);
}


uint32_t combus_link_tx_period_ms( const ComDevMap& map )
{
		// Check for an end that sends, with a rate
	if (!map.dev || !map.dev->protocol || !endTransmits(map.end)) { return 0u; }

	const uint32_t txHz = map.dev->protocol->txHz;

	return (txHz >= 1u && txHz <= 1000u) ? 1000u / txHz : 0u;
}


bool combus_link_sends_digital( const ComDevMap& map, uint8_t id )
{
		// Check for an end that sends
	if (!map.dev || !endTransmits(map.end)) { return false; }

		// A table: a position of the channel that this end does not receive
	if (map.dev->peer) {
		const ComLinkTable& t = map.dev->peer->digital;

		for (uint8_t i = 0u; i < t.count; ++i) {
			if (t.ids[i] == id && !t.rx[i]) { return true; }
		}
		return false;
	}

		// The view of its scope
	uint8_t nAnalog  = 0u;
	uint8_t nDigital = 0u;

	wireCounts(map.dev->scope, nAnalog, nDigital);
	return id < nDigital;
}


/**
 * @brief Wiring validator. Refuses a bad description before any port is claimed.
 *
 * @details In order:
 *   1. Pointers, without which nothing else can be read.
 *   2. Coupling: a link ON_COUPLING needs its CouplingDev, and its table to pair.
 *   3. Direction: the type of the link and the end of this board must agree.
 *   4. Rates: 1000 / txHz is an integer period, so above 1000 Hz it falls to 0 and the
 *      link stays silent.  A receiving end needs a timeout to detect a loss, longer
 *      than the period of the frames (both ends share the protocol), warned below
 *      kCombusLinkTimeoutWarnPeriods periods.
 *   5. The port of a UART (com_port_problem): its connector serves this end; then the line
 *      rate against both ceilings, the line of the port and the UART of the controller.
 *      A port of no usable type passes here: it is refused when it is opened.
 *   6. Load of the line, see combus_link_load_pct(): warned above the margin, refused
 *      above 100 %, where the writes would block the loop.
 *   7. Table: between nodes only, and small enough for the RX buffers; a link between
 *      nodes has one, since the table says which channels cross it and in which way.
 *   8. Command source: a receiving link between nodes, with its table, always active:
 *      its module reads the snapshot through the table, and the source manager counts its loss.
 */

bool combus_link_check( const ComDevMap& map )
{
		// 1. Pointers
	if (!map.dev || !map.portCfg || !map.dev->protocol) {
		sys_log_err("[COMBUS_LINKS] wiring rejected — null device, port or protocol\n");
		return false;
	}

	const ComDev& dev = *map.dev;

		// 2. Coupling
	if (dev.activation == LinkActivation::ON_COUPLING && !dev.coupling) {
		sys_log_err("[COMBUS_LINKS] link '%s': a link ON_COUPLING needs its CouplingDev\n", dev.name);
		return false;
	}

	if (dev.activation == LinkActivation::ON_COUPLING && !dev.peer) {
		sys_log_err("[COMBUS_LINKS] link '%s': a link ON_COUPLING pairs through its coupler (ComDev::peer)\n", dev.name);
		return false;
	}

		// 3. Direction
	if (dev.type == LinkType::BIDIRECTIONAL && map.end != LinkEnd::TX_RX) {
		sys_log_err("[COMBUS_LINKS] link '%s': a bidirectional link must be wired TX_RX\n", dev.name);
		return false;
	}

	if (dev.type == LinkType::UNIDIRECTIONAL && map.end == LinkEnd::TX_RX) {
		sys_log_err("[COMBUS_LINKS] link '%s': a unidirectional link cannot be wired TX_RX\n", dev.name);
		return false;
	}

		// 4. Rates
	if (endTransmits(map.end) && dev.protocol->txHz == 0u) {
		sys_log_err("[COMBUS_LINKS] link '%s': a transmitting end needs a non-zero txHz\n", dev.name);
		return false;
	}

	if (endTransmits(map.end) && dev.protocol->txHz > 1000u) {
		sys_log_err("[COMBUS_LINKS] link '%s': above 1000 Hz, the period is 0 ms and the link stays silent\n", dev.name);
		return false;
	}

	if (endReceives(map.end) && dev.protocol->linkTimeoutMs == 0u) {
		sys_log_err("[COMBUS_LINKS] link '%s': a receiving end needs a non-zero linkTimeoutMs\n", dev.name);
		return false;
	}

		// Timeout against the period of the frames, when the protocol gives a rate
	if (endReceives(map.end) && dev.protocol->txHz != 0u && dev.protocol->txHz <= 1000u) {
		const uint32_t periodMs = 1000u / dev.protocol->txHz;

		if (dev.protocol->linkTimeoutMs <= periodMs) {
			sys_log_err("[COMBUS_LINKS] link '%s': linkTimeoutMs %lu ms not longer than the period %lu ms (%lu Hz)\n",
			            dev.name, (unsigned long)dev.protocol->linkTimeoutMs,
			            (unsigned long)periodMs, (unsigned long)dev.protocol->txHz);
			return false;
		}

		if (dev.protocol->linkTimeoutMs < kCombusLinkTimeoutWarnPeriods * periodMs) {
			sys_log_warn("[COMBUS_LINKS] link '%s': linkTimeoutMs %lu ms, below %lu periods of %lu ms\n",
			             dev.name, (unsigned long)dev.protocol->linkTimeoutMs,
			             (unsigned long)kCombusLinkTimeoutWarnPeriods, (unsigned long)periodMs);
		}
	}

		// 5. The port of a UART: its connector serves this end
	if (map.portCfg->type == ComPortType::UART) {
		const char* problem = com_port_problem(*map.portCfg, endTransmits(map.end), endReceives(map.end));

		if (problem != nullptr) {
			sys_log_err("[COMBUS_LINKS] link '%s': port '%s': %s\n", dev.name, map.portCfg->name, problem);
			return false;
		}
	}

		// Line rate: none, the load would read 0 % and the port would open at 0 baud
	if (map.portCfg->type == ComPortType::UART && dev.protocol->rate == 0u) {
		sys_log_err("[COMBUS_LINKS] link '%s': a UART link needs a non-zero rate\n", dev.name);
		return false;
	}

		// Line rate against both ceilings: the line of the port, then the UART of the controller
	if (map.portCfg->type == ComPortType::UART && dev.protocol->rate > map.portCfg->uart.lineMaxBaud) {
		sys_log_err("[COMBUS_LINKS] link '%s': rate %lu exceeds the line of port '%s' (%lu)\n",
		            dev.name, (unsigned long)dev.protocol->rate,
		            map.portCfg->name, (unsigned long)map.portCfg->uart.lineMaxBaud);
		return false;
	}

	if (map.portCfg->type == ComPortType::UART && dev.protocol->rate > controller::kUartMaxBaud) {
		sys_log_err("[COMBUS_LINKS] link '%s': rate %lu exceeds the UART of the controller (%lu)\n",
		            dev.name, (unsigned long)dev.protocol->rate, (unsigned long)controller::kUartMaxBaud);
		return false;
	}

		// 6. Load of the line: warned above kCombusLinkLoadWarnPct, refused above 100 %
	const uint32_t load = combus_link_load_pct(map);

	if (load > kCombusLinkLoadMaxPct) {
		sys_log_err("[COMBUS_LINKS] link '%s': %lu %% of its line rate (%lu baud): lower txHz, or raise the rate\n",
		            dev.name, (unsigned long)load, (unsigned long)dev.protocol->rate);
		return false;
	}

	if (load > kCombusLinkLoadWarnPct) {
		sys_log_warn("[COMBUS_LINKS] link '%s': %lu %% of its line rate (%lu baud), above the %lu %% margin\n",
		             dev.name, (unsigned long)load, (unsigned long)dev.protocol->rate,
		             (unsigned long)kCombusLinkLoadWarnPct);
	}

		// Frame of the link: its length is one byte, the encoder would refuse it and the
		// link would stay silent without a word
	uint8_t nAnalog  = 0u;
	uint8_t nDigital = 0u;

	linkCounts(map, nAnalog, nDigital);

	const uint32_t frameLen = CombusFrameHeaderLen + (nDigital + 7u) / 8u + nAnalog * 2u + CombusFrameCrcLen;

	if (frameLen > UINT8_MAX) {
		sys_log_err("[COMBUS_LINKS] link '%s': a frame of %lu bytes, above %u\n",
		            dev.name, (unsigned long)frameLen, (unsigned)UINT8_MAX);
		return false;
	}

		// 7. Table
	if (dev.scope == LinkScope::INTER_NODE && !dev.peer) {
		sys_log_err("[COMBUS_LINKS] link '%s': a link between nodes goes through the table of its coupler (ComDev::peer)\n", dev.name);
		return false;
	}

	if (dev.peer && dev.scope != LinkScope::INTER_NODE) {
		sys_log_err("[COMBUS_LINKS] link '%s': a coupler is for a link between nodes only\n", dev.name);
		return false;
	}

		// A table with a pointer missing: refused here, not met at the start of the link
	if (dev.peer && (!dev.peer->expected.stable || !dev.peer->expected.next
	                 || (dev.peer->analog.count  > 0u && (!dev.peer->analog.ids  || !dev.peer->analog.rx))
	                 || (dev.peer->digital.count > 0u && (!dev.peer->digital.ids || !dev.peer->digital.rx)))) {
		sys_log_err("[COMBUS_LINKS] link '%s': the table of the link misses an MD5 or its channels\n", dev.name);
		return false;
	}

	if (dev.peer && (dev.peer->analog.count > sizeof(ComLinkRuntime::analogRx) / sizeof(uint16_t)
	                 || dev.peer->digital.count > sizeof(ComLinkRuntime::digitalRx) / sizeof(bool))) {
		sys_log_err("[COMBUS_LINKS] link '%s': the link through '%s' exceeds the RX buffers\n",
		            dev.name, dev.peer->coupler);
		return false;
	}

		// 8. Command source
	if (dev.source && (dev.scope != LinkScope::INTER_NODE || !dev.peer || !endReceives(map.end)
	                   || dev.activation != LinkActivation::ALWAYS)) {
		sys_log_err("[COMBUS_LINKS] link '%s': a command source receives from another node, "
		            "through its table, always active\n", dev.name);
		return false;
	}

	return true;
}


/**
 * @brief Descriptor builder. Turns a validated wiring into what starts a link.
 *
 * @details In order:
 *   1. Validate.
 *   2. Frame size: the view of the scope, or the table of the link.
 *   3. Descriptor: TX and RX are filled according to the end of this board.  It is
 *      built apart, so that @p link is only written on success.
 *   4. What the watch of the link will need.
 */

bool combus_link_build( const ComDevMap& map,
                        ComPort*         port,
                        ComLinkRuntime&  runtime,
                        ComBusLink&      link )
{
		// 1. Validate: the description, then a port with the functions this end uses
	if (!port || !combus_link_check(map)) { return false; }

	if ((endTransmits(map.end) && !port->write)
	    || (endReceives(map.end) && (!port->readByte || !port->available))) {
		sys_log_err("[COMBUS_LINKS] link '%s': port '%s' misses a function this end uses\n",
		            map.dev->name, port->name ? port->name : "?");
		return false;
	}

		// 2. Frame size
	const ComPeerLink* peer = map.dev->peer;
	uint8_t nAnalog  = 0u;
	uint8_t nDigital = 0u;

	linkCounts(map, nAnalog, nDigital);

	const ComBusFrameCfg frameCfg = { nAnalog, nDigital };

		// 3. Descriptor
	ComBusLink built{};

	built.port         = port;
	built.layer        = linkScopeLayer(map.dev->scope);
	built.handshakeCtx = &runtime.handshake;
	built.name         = map.dev->name;
	built.peer         = peer;

		// Set the side that transmits
	if (endTransmits(map.end)) {
		built.txCfg = frameCfg;
		built.txHz  = map.dev->protocol->txHz;
	}

		// Set the side that receives
	if (endReceives(map.end)) {
		built.rxCfg      = frameCfg;
		built.analogBuf  = runtime.analogRx;
		built.digitalBuf = runtime.digitalRx;
	}

		// 4. What the watch needs
	runtime.dev                  = map.dev;
	runtime.port                 = port;
	runtime.watch.receives       = endReceives(map.end);
	runtime.watch.linkTimeoutMs  = map.dev->protocol->linkTimeoutMs;
	runtime.watch.startupGraceMs = map.dev->protocol->startupGraceMs;
	runtime.coupling.dev         = (map.dev->activation == LinkActivation::ON_COUPLING) ? map.dev->coupling : nullptr;
	runtime.coupling.role        = peer ? peer->role : ComLinkRole::SOCKET;

	link = built;

	return true;
}



// =============================================================================
// 3. INIT
// =============================================================================

/**
 * @brief Refused link. Keeps what the watch needs to count it as a link that never speaks.
 *
 * @details The slot stays without a port and is never started, and its RX side stays
 *   off (`receives` false): only combus_links_lost() and the hitch watch read it.  A row
 *   without its description: unknown, so it would receive, without a grace.
 *
 * @param map      The row of the table that was refused.
 * @param runtime  Its storage.
 */

static void markRefused( const ComDevMap& map, ComLinkRuntime& runtime )
{
	runtime.dev                   = map.dev;
	runtime.watch.refused         = true;
	runtime.watch.refusedReceives = !map.dev || endReceives(map.end);
	runtime.watch.startupGraceMs  = (map.dev && map.dev->protocol) ? map.dev->protocol->startupGraceMs : 0u;

		// Log what it becomes
	const char* name = (map.dev && map.dev->name) ? map.dev->name : "?";

	if (map.dev && map.dev->activation == LinkActivation::ON_COUPLING) {
		sys_log_err("[COMBUS_LINKS] link '%s' refused: its hitch is at fault once hitched\n", name);
	} else if (runtime.watch.refusedReceives && !(map.dev && map.dev->source)) {
		sys_log_err("[COMBUS_LINKS] link '%s' refused: counted as lost until a reboot\n", name);
	} else {
		sys_log_err("[COMBUS_LINKS] link '%s' refused: not counted on this board\n", name);
	}
}


/**
 * @brief Links bring-up. From the table of a board to links under watch.
 *
 * @details In order:
 *   1. Each map: validate before claiming the port, open it, build the link.  A failure
 *      leaves an empty slot, which the next steps skip: the other links still start.
 *      The slot is marked refused: the watch counts it as a link that never speaks.
 *      Frames are written to the target on the receiving links only, a command source
 *      left out: its module reads the snapshot (ComDev::source).
 *   2. Pools, then each link.
 *   3. Watch of the links.
 */

bool combus_links_init( const ComDevMap*       maps,
                        uint8_t                count,
                        const ComLinksStorage& storage,
                        PinReg*                pinReg,
                        ComBus*                target )
{
	if (!maps || count == 0u || !storage.tx || !storage.rx || !storage.runtime || !storage.links) {
		sys_log_err("[COMBUS_LINKS] init rejected — null table or storage\n");
		return false;
	}

		// 1. Each map
	bool allUp = true;

	for (uint8_t i = 0u; i < count; ++i) {
		storage.links[i]            = ComBusLink{};
		storage.runtime[i].dev      = nullptr;
		storage.runtime[i].port     = nullptr;
		storage.runtime[i].watch    = {};
		storage.runtime[i].coupling = {};

			// Check the wiring before claiming the port
		if (!combus_link_check(maps[i])) {
			markRefused(maps[i], storage.runtime[i]);
			allUp = false;
			continue;
		}

		ComPort* port = setupPort(maps[i], pinReg);

		if (!combus_link_build(maps[i], port, storage.runtime[i], storage.links[i])) {
			markRefused(maps[i], storage.runtime[i]);
			allUp = false;
			continue;
		}

			// Set the target of a receiving link that is not a command source
		if (storage.links[i].rxCfg.has_value() && !maps[i].dev->source) { storage.links[i].target = target; }
	}

		// 2. Pools, then each link
	combus_tx_register_pool(storage.tx, count);
	combus_rx_register_pool(storage.rx, count);
	combus_links_start_all(storage.links, count);

		// 3. Watch
	combus_link_supervisor_start(storage.runtime, count);

	return allUp;
}


	/// Each link keeps its index: it is its slot in the TX and RX pools.
void combus_links_start_all( ComBusLink* links, uint8_t count )
{
	for (uint8_t i = 0u; i < count; ++i) {
		combus_link_start(i, &links[i]);
	}
}


/**
 * @brief Link start. Sets the contract of a link, then its TX and RX sides.
 *
 * @details In order:
 *   1. Guards.  An empty slot, left by a failure at build, has no transport.
 *   2. Expected MD5, by layer.  Resolved once here, then read by both sides.  Any other
 *      layer halts: a silent refusal would hide the bug.
 *   3. Context attached to both sides, before their init: combus_tx_init() arms the burst
 *      on it.
 *   4. Contract rules: a bidirectional end answers requests, waits for an ACK and sends
 *      no data while UNKNOWN.
 *   5. Next set: only a BASE link has its candidates apart.  A SYSTEM link carries them
 *      in its single set, so its next MD5 is the stable one.
 *   6. Table: a link between nodes has its own contract, the MD5 of its coupler and of a
 *      side.  This end announces its side and expects the other one.
 *   7. Candidates are told from the two MD5, and the contract starts UNKNOWN.
 *   8. TX side, then RX side, if present.
 */

void combus_link_start( uint8_t linkIdx, ComBusLink* link )
{
		// 1. Guards
	if (!link || !link->port) { return; }

	if (!link->handshakeCtx) {
		sys_log_err("[COMBUS_LINKS] start rejected — null handshakeCtx for link '%s'\n", link->name);
		return;
	}

		// 2. Expected MD5
	switch (link->layer) {
		case ChanLayer::BASE:
			link->handshakeCtx->expected.stable = combus::wire::kCombusBaseComBusMd5;
			break;
		case ChanLayer::SYSTEM:
			link->handshakeCtx->expected.stable = combus::wire::kCombusSystemComBusMd5;
			break;
		default:
			sys_log_err("[COMBUS_LINKS] FATAL: only BASE and SYSTEM travel on a link ('%s') — system halted\n",
			            link->name);
			while (1) { /* halt */ }
	}

		// 3. Context attached to both sides
	combus_tx_set_handshake_ctx(linkIdx, link->handshakeCtx);
	combus_rx_set_handshake_ctx(linkIdx, link->handshakeCtx);

		// 4. Contract rules
	link->handshakeCtx->name          = link->name;
	link->handshakeCtx->bidirectional = link->txCfg.has_value() && link->rxCfg.has_value();

		// 5. Next set
	link->handshakeCtx->baseSet       = (link->layer == ChanLayer::BASE);
	link->handshakeCtx->expected.next = link->handshakeCtx->baseSet
		? combus::wire::kCombusBaseComBusMd5Next
		: link->handshakeCtx->expected.stable;

		// 6. Table
	link->handshakeCtx->peer      = link->peer;
	link->handshakeCtx->announced = {};

	if (link->peer) {
		link->handshakeCtx->expected  = link->peer->expected;
		link->handshakeCtx->announced = link->peer->announced;
	}

		// 7. Candidates, and a contract that starts UNKNOWN
	link->handshakeCtx->hasCandidates =
		memcmp(link->handshakeCtx->expected.next, link->handshakeCtx->expected.stable, 16) != 0;

	combus_handshake_internal::clearContractValidated(link->handshakeCtx);

		// 8. TX side, then RX side
	if (link->txCfg) {
		combus_tx_init(linkIdx, link->port, *link->txCfg, link->txHz, link->layer);
	}

	if (link->rxCfg) {
		combus_rx_init(linkIdx, link->port, *link->rxCfg, link->analogBuf, link->digitalBuf, link->target, link->layer);
	}
}

// EOF combus_link_setup.cpp
