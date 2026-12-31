/******************************************************************************
 * @file test_peer_link.cpp
 * @brief Link between two nodes through the generated tables.
 *
 * @details The board is a fictitious TEST tractor carrying the TEST coupler
 *   (core/config/machines/test_tractor/, core/config/couplers/test_coupler/).
 *   The frame of the link is the full coupler, and its table
 *   (combus_peer_links.h):
 *     analog  0: TEST_AXLE_LOAD (it receives it; unknown to the tractor type,
 *                injected: an absent function), 1: TEST_BRAKE_BUS (it sends
 *                it), 2: TEST_TILT_ANGLE (it receives it);
 *     digital 0: TEST_COUPLED_FAIL (both_or), 1: TEST_LIGHTS (it sends it).
 *   TEST_THROTTLE_BUS and TEST_BEACON are in the tractor ComBus but not in the
 *   link; they come before channels of the link in the local order, so the
 *   table is not the identity.
 *
 *   The MD5 carries the coupler and a side: the tractor announces the socket
 *   MD5 and expects the plug one.  On the loopback it hears itself, so it
 *   refuses (row 5b, two sockets); to stand for the trailer, the tests make it
 *   announce the plug MD5 (actAsTheTrailer()).
 *
 *   Rows of the table validated by the owner:
 *     1  the generated descriptor;
 *     2  emission in wire order, through the table;
 *     3  reception through the table, only what the tractor receives;
 *     4  a channel outside the link is neither sent nor written;
 *     5  the contract of the link is the MD5 of the link;
 *     6  both_or through the table, no echo;
 *     7  end to end on the loopback (handshake with the link MD5, data).
 *   Row 8 (a link without peer is unchanged) is test_combus_loopback.
 *   Then the loss of the link: the received
 *   positions take back their safe value.
 *   Then the accessors of the logical value:
 *   TEST_GEAR_BUS declares `zeroAt: neutral` (logical zero at CbusNeutral);
 *   combus_get_analog / combus_set_analog apply the offset, the raw accessors
 *   and the transport do not.
 *   Then the coupling: a link ON_COUPLING
 *   described by a CouplingDev (trigger TEST_HITCHED, contributor
 *   TEST_HITCH_LINK_FAIL) is inactive while unhitched, active with a grace
 *   once hitched, and reports its loss only through its contributor.
 *
 *   Then the remote that does not drive (review 08, finding 5): its commands for the
 *   trailer back to their safe value, rules R1 to R4 in their section.
 *   Then a link refused at init (review 08, finding 4): the board acts as if
 *   the link never spoke, rules R1 to R7 in their section.
 *
 *   What the trailer would send is forged.  Requires the TX<->RX jumper on
 *   Serial2 (GPIO 18 <-> 19) for rows 6 and 7.  Run: pio test -e test_peer_link
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>
#include <string.h>

#include <core/system/combus/protocol/frame/combus_frame.h>
#include <core/system/combus/protocol/handshake/combus_handshake.h>
#include <core/system/combus/protocol/handshake/combus_handshake_tx.h>
#include <core/system/combus/protocol/coupling/combus_coupling.h>
#include <core/config/couplers/test_coupler/test_coupler_chain.h>   // test_coupler_socket_chain
#include <core/system/hw/transport/uart_port.h>
#include <core/system/combus/protocol/combus_tx.h>
#include <core/system/combus/protocol/combus_rx.h>
#include <core/system/combus/protocol/link/combus_link_setup.h>
#include <core/system/combus/protocol/link/combus_link_supervisor.h>
#include <core/system/combus/protocol/coupling/combus_coupling_watch.h>
#include <core/system/combus/combus_access.h>
#include <core/system/combus/combus_res.h>     // CbusNeutral (safe value of an analog channel, 3.2c)
#include <core/system/com/com_manager.h>
#include <core/system/input/remote_source.h>                    // remote_sources_update()
#include <core/system/input/remote_node/remote_node_source.h>   // the remote, a command source

#include "combus.h"
#include "combus_peer_links.h"

using combus::peer::TestCoupler::kLink;


// =============================================================================
// FIXTURES
// =============================================================================

static constexpr int      kTxPin    = 18;
static constexpr int      kRxPin    = 19;
static constexpr uint32_t kRxPollMs = 50u;

static constexpr uint8_t kAxle     = static_cast<uint8_t>(AnalogComBusID::TEST_AXLE_LOAD);
static constexpr uint8_t kBrake    = static_cast<uint8_t>(AnalogComBusID::TEST_BRAKE_BUS);
static constexpr uint8_t kTilt     = static_cast<uint8_t>(AnalogComBusID::TEST_TILT_ANGLE);
static constexpr uint8_t kThrottle = static_cast<uint8_t>(AnalogComBusID::TEST_THROTTLE_BUS);
static constexpr uint8_t kFault    = static_cast<uint8_t>(DigitalComBusID::TEST_COUPLED_FAIL);
static constexpr uint8_t kLights   = static_cast<uint8_t>(DigitalComBusID::TEST_LIGHTS);
static constexpr uint8_t kBeacon   = static_cast<uint8_t>(DigitalComBusID::TEST_BEACON);

static constexpr ComBusFrameCfg kLinkCfg = { 3u, 2u };

static UartCtx        s_uartPool[1];
static CombusTxState  s_txStates[1];
static CombusRxState  s_rxStates[1];
static ComPort*       s_port = nullptr;
static constexpr uint8_t kLinkIdx = 0u;

static ComBus& bus = comBus;

static constexpr ComProtocolCfg kProto = { 115200u, 50u, 200u, 200u };
static constexpr ComDev kTrailerDev = {
    "test_trailer", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ALWAYS, nullptr, &kLink
};
	/// The connector of the test: TX then RX, joined by the jumper of the bench, a LOGIC UART.
static const DirectPins s_testPins      = { .pins = { kTxPin, kRxPin }, .pinCount = 2u };
static const BoardPort  s_testConnector = { .infoName = "test", .portCaps = PortCap::UART,
                                            .signalPower = SignalPower::LOGIC, .hw = &s_testPins };
static const ComPortCfg s_portCfg = ComPortCfg::makeUart("test", s_testConnector, { 2, 115200u });
static ComLinkRuntime s_runtime;
static ComBusLink     s_link;

static uint16_t frameAnalog[3]  = {};
static bool     frameDigital[2] = {};
static ComBusFrame s_frame = { .analog = frameAnalog, .digital = frameDigital };
static uint8_t  s_buf[CombusRxBufSize];

/** Reset the tractor ComBus values (the layout of the generated arrays is kept). */
static void resetBus(void) {
    for (uint8_t i = 0u; i < static_cast<uint8_t>(AnalogComBusID::CH_COUNT); ++i) { bus.analogBus[i].value = 0u; }
    for (uint8_t i = 0u; i < static_cast<uint8_t>(DigitalComBusID::CH_COUNT); ++i) {
        bus.digitalBus[i].value = false;
        bus.digitalBus[i].bothOr.local = bus.digitalBus[i].bothOr.written = bus.digitalBus[i].bothOr.remote = false;
    }
}

/** A frame as the trailer would send it: wire order of the link. */
static uint8_t encodeTrailerFrame(uint16_t brake, uint16_t tilt, bool fault, bool lights, uint8_t seq) {
    static AnalogComBus  a[3];
    static DigitalComBus d[2];
    static ComBus trailer = { .analogBus = a, .digitalBus = d };
    a[0].value = 0u;     a[1].value = brake;  a[2].value = tilt;
    d[0].value = fault;  d[1].value = lights;
    trailer.analogBusMaxVal = bus.analogBusMaxVal;
    return combus_frame_encode(kLinkCfg, s_buf, &trailer, seq, 3u, 2u);
}

/** Build the link with the trailer on the loopback port and put it under watch. */
static void startLink(void) {
    resetBus();
    const ComDevMap map = { &kTrailerDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &bus;
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);
}

/** On the loopback the tractor hears itself: make it announce the plug MD5, as the trailer would. */
static void actAsTheTrailer(void) {
    s_runtime.handshake.announced = kLink.expected;
}

/** Run the handshake on the loopback, standing for the trailer, until the contract is STABLE. */
static void ensureStable(void) {
    CombusHandshakeContext* ctx = &s_runtime.handshake;
    actAsTheTrailer();
    for (uint32_t t0 = millis(); !combus_handshake_is_contract_validated(ctx) && (millis() - t0) < 1500u; ) {
        combus_handshake_tx_update(ctx, s_port);
        delay(10u);
        combus_rx_update();
    }
    TEST_ASSERT_TRUE_MESSAGE(combus_handshake_is_contract_validated(ctx), "link not established - check TX<->RX jumper");
}


// =============================================================================
// TESTS
// =============================================================================

/** Row 1: the descriptor generated for the link with the trailer. */
static void test_row1_generated_descriptor(void) {
    TEST_ASSERT_EQUAL_STRING("test_coupler", kLink.coupler);
    TEST_ASSERT_EQUAL_UINT8(3u, kLink.analog.count);
    TEST_ASSERT_EQUAL_UINT8(2u, kLink.digital.count);
    TEST_ASSERT_EQUAL_UINT8(kAxle,   kLink.analog.ids[0]);
    TEST_ASSERT_EQUAL_UINT8(kBrake,  kLink.analog.ids[1]);
    TEST_ASSERT_EQUAL_UINT8(kTilt,   kLink.analog.ids[2]);
    TEST_ASSERT_EQUAL_UINT8(kFault,  kLink.digital.ids[0]);
    TEST_ASSERT_EQUAL_UINT8(kLights, kLink.digital.ids[1]);
    TEST_ASSERT_TRUE(kLink.analog.rx[0]);        // it receives the axle load (injected channel)
    TEST_ASSERT_FALSE(kLink.analog.rx[1]);       // the tractor sends the brake
    TEST_ASSERT_TRUE(kLink.analog.rx[2]);        // it receives the tilt
    TEST_ASSERT_TRUE(kLink.digital.rx[0]);       // the shared fault (OR)
    TEST_ASSERT_FALSE(kLink.digital.rx[1]);      // it sends the lights

        // The test only bites if the wire order differs from the local order.
    TEST_ASSERT_TRUE_MESSAGE(kTilt != 2u && kFault != 0u, "the table is the identity: the tests cannot bite");
}

/** Rows 2 and 4: emission in wire order, through the table; the throttle is not in the frame. */
static void test_row2_emission_through_the_table(void) {
    resetBus();
    bus.analogBus[kBrake].value    = 111u;
    bus.analogBus[kTilt].value     = 222u;
    bus.analogBus[kThrottle].value = 999u;
    bus.digitalBus[kLights].value  = true;

    const uint8_t len = combus_frame_encode(kLinkCfg, s_buf, &bus, 3u, 3u, 2u, nullptr, kLink.analog.ids, kLink.digital.ids);
    TEST_ASSERT_TRUE(combus_frame_decode(kLinkCfg, &s_frame, s_buf, len));
    TEST_ASSERT_EQUAL_UINT8(3u, s_frame.header.cfg.nAnalog);
    TEST_ASSERT_EQUAL_UINT16(111u, frameAnalog[1]);
    TEST_ASSERT_EQUAL_UINT16(222u, frameAnalog[2]);
    TEST_ASSERT_FALSE(frameDigital[0]);
    TEST_ASSERT_TRUE(frameDigital[1]);
}

/** Rows 3 and 4: reception through the table, only what the tractor receives. */
static void test_row3_reception_through_the_table(void) {
    resetBus();
    bus.analogBus[kBrake].value    = 111u;          // its own brake
    bus.analogBus[kThrottle].value = 999u;
    bus.digitalBus[kBeacon].value  = false;

    const uint8_t len = encodeTrailerFrame(500u, 333u, false, true, 4u);
    TEST_ASSERT_TRUE(combus_frame_decode(kLinkCfg, &s_frame, s_buf, len));
    combus_frame_apply(kLinkCfg, &bus, &s_frame, ChanLayer::BASE, &kLink);

    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);       // received
    TEST_ASSERT_EQUAL_UINT16(111u, bus.analogBus[kBrake].value);      // sent by the tractor: kept
    TEST_ASSERT_FALSE(bus.digitalBus[kLights].value);                 // sent by the tractor: kept
    TEST_ASSERT_EQUAL_UINT16(999u, bus.analogBus[kThrottle].value);   // not in the link
    TEST_ASSERT_FALSE(bus.digitalBus[kBeacon].value);                 // not in the link
}


    // --- A candidate on the link (review F03) ---
    // No coupler has a candidate yet: the table of the link is copied with its last analog
    // position (the tilt, received) out of the stable prefix, and a next MD5 of its own.
static const uint8_t kCandNextMd5[16] = {
    0x43u, 0x41u, 0x4Eu, 0x44u, 0x01u, 0x02u, 0x03u, 0x04u,
    0x05u, 0x06u, 0x07u, 0x08u, 0x09u, 0x0Au, 0x0Bu, 0x0Cu
};
static constexpr ComPeerLink kCandLink = {
    kLink.coupler, kLink.role,
    { kLink.announced.stable, kCandNextMd5 }, { kLink.expected.stable, kCandNextMd5 },
    { kLink.analog.count, 2u, kLink.analog.ids, kLink.analog.rx }, kLink.digital
};
static constexpr ComDev kCandDev = {
    "test_candidate", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ALWAYS, nullptr, &kCandLink
};

/** The trailer sends one frame, wire order of the link; the tractor receives it through the RX path. */
static void receiveFromTrailer(uint16_t tilt, uint8_t seq) {
    const uint8_t len = encodeTrailerFrame(500u, tilt, false, true, seq);
    s_port->write(s_port->ctx, s_buf, len);
    delay(kRxPollMs);
    com_rx_update(bus);
}

/**
 * Candidate row: in next mode, the candidate is applied; back to stable mode with the
 * contract kept, the frames carry the stable channels only, and the candidate gets back
 * its default value instead of keeping the last one received.
 */
static void test_candidate_back_to_its_default_in_stable_mode(void) {
    resetBus();
    const ComDevMap map = { &kCandDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &bus;
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);
    TEST_ASSERT_TRUE(s_runtime.handshake.hasCandidates);

    CombusHandshakeContext* ctx = &s_runtime.handshake;
    ctx->announced = kCandLink.expected;                            // on the loopback, stand for the trailer
    for (uint32_t t0 = millis(); !combus_handshake_is_contract_validated(ctx) && (millis() - t0) < 1500u; ) {
        combus_handshake_tx_update(ctx, s_port);
        delay(10u);
        combus_rx_update();
    }
    TEST_ASSERT_TRUE_MESSAGE(combus_handshake_is_contract_validated(ctx), "link not established - check TX<->RX jumper");
    TEST_ASSERT_TRUE(ctx->nextMode);
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }

    const uint16_t safe = bus.analogBus[kTilt].safe;
    TEST_ASSERT_NOT_EQUAL_MESSAGE(safe, 333u, "the value sent is the safe one: the test cannot bite");

    receiveFromTrailer(333u, 4u);                                   // next mode: the candidate is applied
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);

    ctx->nextMode = false;                                          // back to stable mode, contract kept
    receiveFromTrailer(444u, 5u);
    TEST_ASSERT_TRUE(combus_handshake_is_contract_validated(ctx));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(safe, bus.analogBus[kTilt].value, "the candidate keeps the last value of next mode");
}

/** Row 5: the contract of the link is the MD5 of its coupler: the tractor announces its role, expects the other. */
static void test_row5_contract_is_the_link_md5(void) {
    startLink();
    const CombusHandshakeContext& ctx = s_runtime.handshake;
    TEST_ASSERT_TRUE(ctx.peer == &kLink);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(kLink.expected.stable, ctx.expected.stable, 16u);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(kLink.expected.next, ctx.expected.next, 16u);
    TEST_ASSERT_TRUE(ctx.announced.stable == kLink.announced.stable);
    TEST_ASSERT_TRUE(ctx.announced.next == kLink.announced.next);
    TEST_ASSERT_FALSE_MESSAGE(memcmp(kLink.announced.stable, kLink.expected.stable, 16u) == 0,
                              "the two roles have the same MD5");
    TEST_ASSERT_FALSE(ctx.hasCandidates);
    TEST_ASSERT_TRUE(s_link.rxCfg.has_value());
    TEST_ASSERT_EQUAL_UINT8(3u, s_link.rxCfg->nAnalog);
    TEST_ASSERT_EQUAL_UINT8(2u, s_link.rxCfg->nDigital);
}

/** Row 5b: on the loopback the tractor hears its own side, as a second socket: the contract is refused. */
static void test_row5b_two_sockets_refuse_each_other(void) {
    startLink();
    CombusHandshakeContext* ctx = &s_runtime.handshake;
    for (uint32_t t0 = millis(); (millis() - t0) < 1000u; ) {
        combus_handshake_tx_update(ctx, s_port);
        delay(10u);
        combus_rx_update();
    }
    TEST_ASSERT_FALSE_MESSAGE(combus_handshake_is_contract_validated(ctx), "two sockets agreed on a contract");
    ensureStable();                     // control: same jumper, the plug side is accepted
}

/** Row 6: the fault raised by the trailer is merged through the table; the tractor does not echo it. */
static void test_row6_both_or_through_the_table(void) {
    startLink();
    ensureStable();

    const uint8_t len = encodeTrailerFrame(0u, 0u, true, false, 5u);
    s_port->write(s_port->ctx, s_buf, len);
    delay(kRxPollMs);
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kFault].value);
    TEST_ASSERT_FALSE(bus.digitalBus[kFault].bothOr.local);

    delay(30u);
    combus_tx_update(&bus);                                         // loops back on the same link
    delay(kRxPollMs);
    combus_rx_update();
    const ComBusFrame* snap = combus_rx_snapshot(kLinkIdx);
    TEST_ASSERT_NOT_NULL(snap);
    TEST_ASSERT_FALSE_MESSAGE(snap->digital[0], "the trailer's fault was echoed back to it");
}

/** Row 7: end to end on the loopback: handshake with the link MD5, then data in wire order. */
static void test_row7_end_to_end(void) {
    startLink();
    ensureStable();

    bus.analogBus[kBrake].value = 555u;
    bus.analogBus[kTilt].value  = 444u;
    delay(30u);
    combus_tx_update(&bus);
    delay(kRxPollMs);
    combus_rx_update();

    const ComBusFrame* snap = combus_rx_snapshot(kLinkIdx);
    TEST_ASSERT_NOT_NULL(snap);
    TEST_ASSERT_EQUAL_UINT8(3u, snap->header.cfg.nAnalog);
    TEST_ASSERT_EQUAL_UINT16(555u, snap->analog[1]);
    TEST_ASSERT_EQUAL_UINT16(444u, snap->analog[2]);
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
}


// =============================================================================
// LOSS OF THE LINK
//
// Table validated by the owner: at the loss of a link with a peer
// (silence, or contract dropped), the positions this node receives and writes
// in its ComBus take back their safe value (declared in the .cb); the
// positions it sends do not move; both_or is unchanged (a lost link
// contributes nothing to the merge).
// =============================================================================

/** The trailer sends one frame (tilt, fault) and com_rx_update() receives it. */
static void receiveFromTrailer(uint16_t tilt, bool fault, uint8_t seq) {
    const uint8_t len = encodeTrailerFrame(0u, tilt, fault, false, seq);
    s_port->write(s_port->ctx, s_buf, len);
    delay(kRxPollMs);
    com_rx_update(bus);
}

/** Rows 1 to 3: the trailer goes silent: the tilt it sent takes back its safe value, nothing else moves. */
static void test_loss_row1_to_3_received_positions_take_back_their_safe_value(void) {
    startLink();
    ensureStable();
    bus.analogBus[kBrake].value    = 111u;
    bus.analogBus[kThrottle].value = 999u;
    bus.digitalBus[kLights].value  = true;
    bus.digitalBus[kBeacon].value  = true;

    receiveFromTrailer(333u, false, 6u);
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);

    delay(kProto.linkTimeoutMs + 60u);
    com_rx_update(bus);
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);

    TEST_ASSERT_EQUAL_UINT16(CbusNeutral, bus.analogBus[kTilt].value);   // received: safe value
    TEST_ASSERT_EQUAL_UINT16(111u, bus.analogBus[kBrake].value);         // sent by the tractor: kept
    TEST_ASSERT_TRUE(bus.digitalBus[kLights].value);                     // sent by the tractor: kept
    TEST_ASSERT_EQUAL_UINT16(999u, bus.analogBus[kThrottle].value);      // not in the link
    TEST_ASSERT_TRUE(bus.digitalBus[kBeacon].value);                     // not in the link
}

/** Row 4: the fault raised by the trailer falls back when the link is lost (merge unchanged). */
static void test_loss_row4_shared_fault_falls_back(void) {
    startLink();
    ensureStable();
    receiveFromTrailer(0u, true, 7u);
    TEST_ASSERT_TRUE(bus.digitalBus[kFault].value);

    delay(kProto.linkTimeoutMs + 60u);
    com_rx_update(bus);
    TEST_ASSERT_FALSE(bus.digitalBus[kFault].value);
    TEST_ASSERT_FALSE(bus.digitalBus[kFault].bothOr.local);
}

/** Row 5: the trailer comes back: its frames are applied again. */
static void test_loss_row5_reconnection(void) {
    startLink();
    ensureStable();
    receiveFromTrailer(333u, false, 8u);
    delay(kProto.linkTimeoutMs + 60u);
    com_rx_update(bus);
    TEST_ASSERT_EQUAL_UINT16(CbusNeutral, bus.analogBus[kTilt].value);

    ensureStable();
    receiveFromTrailer(444u, false, 9u);
    TEST_ASSERT_EQUAL_UINT16(444u, bus.analogBus[kTilt].value);
}

/** Row 6: the contract drops (no ACK) before any silence: same safe value. */
static void test_loss_row6_contract_dropped(void) {
    startLink();
    ensureStable();
    receiveFromTrailer(333u, false, 10u);
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);

    combus_handshake_internal::dropContract(&s_runtime.handshake, "test: no ACK");
    com_rx_update(bus);
    TEST_ASSERT_FALSE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
    TEST_ASSERT_EQUAL_UINT16(CbusNeutral, bus.analogBus[kTilt].value);
}

/** Row 7: a late pass (the loop stalled longer than the loss timeout) drops its backlog:
 *  the old frame is not applied, the link is lost, then a fresh frame is applied again. */
static void test_loss_row7_late_pass_drops_the_backlog(void) {
    startLink();
    ensureStable();
    receiveFromTrailer(333u, false, 11u);
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);

        // The trailer sends while this end is stalled
    const uint8_t len = encodeTrailerFrame(0u, 444u, false, false, 12u);
    s_port->write(s_port->ctx, s_buf, len);
    delay(kProto.linkTimeoutMs + 60u);
    com_rx_update(bus);

    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);
    TEST_ASSERT_EQUAL_UINT16(CbusNeutral, bus.analogBus[kTilt].value);   // the old 444 is not applied
    TEST_ASSERT_EQUAL_INT(0, s_port->available(s_port->ctx));              // nothing left of the backlog

        // The link comes back: a fresh frame is applied
    ensureStable();
    receiveFromTrailer(555u, false, 13u);
    TEST_ASSERT_EQUAL_UINT16(555u, bus.analogBus[kTilt].value);
}

/** Row 8: the safe value given back is the one declared in the .cb (`safe`), not CbusNeutral. */
static void test_loss_row8_declared_safe_value_given_back(void) {
    const uint16_t declared = bus.analogBus[kTilt].safe;
    bus.analogBus[kTilt].safe = 1234u;                              // as a .cb `value: 1234` would give it

    startLink();
    ensureStable();
    receiveFromTrailer(333u, false, 14u);
    delay(kProto.linkTimeoutMs + 60u);
    com_rx_update(bus);
    const uint16_t tilt = bus.analogBus[kTilt].value;
    bus.analogBus[kTilt].safe = declared;

    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(1234u, tilt, "the lost link did not give back the declared safe value");
}

/** Row 9: each received position gets its own safe value, digital included; both_or and the sent positions do not move. */
static void test_loss_row9_take_back_per_channel(void) {
    static AnalogComBus  a[2];
    static DigitalComBus d[3];
    static ComBus local = { .analogBus = a, .digitalBus = d };
    for (AnalogComBus&  ch : a) { ch.layer = ChanLayer::BASE; ch.value = 500u;  }
    for (DigitalComBus& ch : d) { ch.layer = ChanLayer::BASE; ch.value = false; }
    a[0].safe = 0u;                                                 // a brake: released
    a[1].safe = 1u;                                                 // sent by this node
    d[0].safe = true;                                               // a fault: raised
    d[1].safe = true;  d[1].bothOr.enabled = true;                  // both_or: never written by a frame
    d[2].safe = true;                                               // sent by this node

    static const uint8_t aIds[] = { 0u, 1u };
    static const bool    aRx[]  = { true, false };
    static const uint8_t dIds[] = { 0u, 1u, 2u };
    static const bool    dRx[]  = { true, true, false };
    const ComPeerLink peer = { .coupler = "t", .role = ComLinkRole::SOCKET, .announced = {}, .expected = {},
                               .analog  = { 2u, 2u, aIds, aRx }, .digital = { 3u, 3u, dIds, dRx } };

    combus_link_take_back_safe_values(peer, local);

    TEST_ASSERT_EQUAL_UINT16(0u,   a[0].value);                     // received: its safe value
    TEST_ASSERT_EQUAL_UINT16(500u, a[1].value);                     // sent: kept
    TEST_ASSERT_TRUE_MESSAGE(d[0].value, "a received fault fell back to no fault");
    TEST_ASSERT_FALSE(d[1].value);                                  // both_or: kept
    TEST_ASSERT_FALSE(d[2].value);                                  // sent: kept
}


// =============================================================================
// TRANSPORT
//
// The UART reads the driver in blocks (UartCtx::rxCache): byte by byte, once the
// RX buffer of the driver is full, each byte costs about 340 us.
// =============================================================================

/** After a stall, a full RX buffer is read fast, every byte once and in order. */
static void test_transport_full_buffer_read_in_blocks(void) {
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }

        // 380 bytes: the RX buffer of the driver (256) is full, the rest waits in the FIFO
    static uint8_t pattern[380];
    for (uint16_t i = 0u; i < sizeof(pattern); ++i) { pattern[i] = (uint8_t)i; }
    s_port->write(s_port->ctx, pattern, sizeof(pattern));
    delay(80u);

    const uint32_t t0 = micros();
    uint16_t n   = 0u;
    bool inOrder = true;
    for (int b = s_port->readByte(s_port->ctx); b >= 0; b = s_port->readByte(s_port->ctx)) {
        if (b != (uint8_t)n) { inOrder = false; }
        ++n;
    }
    const uint32_t us = micros() - t0;

    TEST_ASSERT_EQUAL_INT(0, s_port->available(s_port->ctx));
    TEST_ASSERT_TRUE_MESSAGE(n >= 256u, "the RX buffer was not full - check TX<->RX jumper");
    TEST_ASSERT_TRUE_MESSAGE(inOrder, "a byte lost, doubled or out of order");
    char msg[64];
    snprintf(msg, sizeof(msg), "%u bytes read in %lu us", (unsigned)n, (unsigned long)us);
    TEST_ASSERT_TRUE_MESSAGE(us < 20000u, msg);
    TEST_MESSAGE(msg);
}

/** The cache counts in available(): bytes read from the driver but not served yet. */
static void test_transport_available_counts_the_cache(void) {
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }

    static const uint8_t ten[10] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    s_port->write(s_port->ctx, ten, sizeof(ten));
    delay(20u);

    TEST_ASSERT_EQUAL_INT(10, s_port->available(s_port->ctx));
    TEST_ASSERT_EQUAL_INT(1, s_port->readByte(s_port->ctx));
    TEST_ASSERT_EQUAL_INT(9, s_port->available(s_port->ctx));
    for (int k = 2; k <= 10; ++k) { TEST_ASSERT_EQUAL_INT(k, s_port->readByte(s_port->ctx)); }
    TEST_ASSERT_EQUAL_INT(0, s_port->available(s_port->ctx));
    TEST_ASSERT_EQUAL_INT(-1, s_port->readByte(s_port->ctx));
}


// =============================================================================
// COUPLING
// =============================================================================

static constexpr uint8_t kHitched   = static_cast<uint8_t>(DigitalComBusID::TEST_HITCHED);
static constexpr uint8_t kHitchFail = static_cast<uint8_t>(DigitalComBusID::TEST_HITCH_LINK_FAIL);

    // No debounce here (engageMs = releaseMs = 0): the trigger acts at once (the pairing rows 16 and 17 test it).
static constexpr CouplingDev kHitch = {
    "test_coupler", DigitalComBusID::TEST_HITCHED, DigitalComBusID::TEST_HITCH_LINK_FAIL, 200u, 0u, 0u
};
static constexpr ComDev kHitchedTrailerDev = {
    "test_trailer_hitched", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ON_COUPLING, &kHitch, &kLink
};

/** Build the coupled link on the loopback port and put it under watch (unhitched). */
static void startCoupledLink(void) {
    resetBus();
    const ComDevMap map = { &kHitchedTrailerDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &bus;
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }   // nothing left from the last test
}

static uint32_t s_hitchMs = 0u;   ///< raw rising edge of the trigger, origin of the age of the hitch

static void hitch(bool on) {
    if (on && !bus.digitalBus[kHitched].value) { s_hitchMs = millis(); }
    bus.digitalBus[kHitched].value = on;
    com_rx_update(bus);
}

/** Run the reception and the link watch (pairing included) for `ms`. */
static void runLinks(uint32_t ms) {
    for (uint32_t t0 = millis(); (millis() - t0) < ms; ) { com_rx_update(bus); delay(2u); }
}

static PairingState pairing(void) { return combus_links_pairing_state(kLinkIdx); }

/** A fake identity (locally administered MAC). */
static NodeAddr fakeAddr(uint8_t tag) {
    NodeAddr a;
    a.type = LinkAddrType::MAC48;
    const uint8_t bytes[6] = { 0x02u, 0x00u, 0x00u, 0x00u, 0x00u, tag };
    memcpy(a.bytes, bytes, 6u);
    return a;
}

/** Write a coupling frame on the loopback, as another node would send it (age offset in ms). */
static void sendCoupling(CouplingMsg msg, const NodeAddr& from, uint8_t round, int32_t ageOffsetMs = 0) {
    CouplingFrame f;
    f.msg        = msg;
    f.round      = round;
    f.addr       = from;
    f.hitchAgeMs = combus_coupling_hitch_age((uint32_t)((int32_t)(millis() - s_hitchMs) + ageOffsetMs));
    uint8_t buf[kCombusCouplingFrameLen];
    combus_coupling_encode(buf, sizeof(buf), f);
    s_port->write(s_port->ctx, buf, kCombusCouplingFrameLen);
}

/**
 * Stand for up to two trailers during `ms`: each request of the tractor that
 * comes back on the loopback is answered by A and / or B as their masks say
 * (bit r-1: round r).  Stops once the state is neither DETACHED nor PAIRING
 * when `untilDone`.
 */
static PairingState answerRequests(uint32_t ms, const NodeAddr* a, uint8_t maskA,
                                   const NodeAddr* b = nullptr, uint8_t maskB = 0u, int32_t ageOffsetB = 0,
                                   bool untilDone = true) {
    uint32_t seen = combus_coupling_rx_count(kLinkIdx);
    for (uint32_t t0 = millis(); (millis() - t0) < ms; ) {
        com_rx_update(bus);
        const uint32_t n = combus_coupling_rx_count(kLinkIdx);
        CouplingFrame last;
        if (n != seen && combus_coupling_last_rx(kLinkIdx, last) && last.msg == CouplingMsg::REQUEST) {
            const uint8_t bit = (uint8_t)(1u << (last.round - 1u));
            if (a && (maskA & bit)) { sendCoupling(CouplingMsg::ANSWER, *a, last.round); }
            if (b && (maskB & bit)) { sendCoupling(CouplingMsg::ANSWER, *b, last.round, ageOffsetB); }
        }
        seen = n;
        const PairingState s = pairing();
        if (untilDone && s != PairingState::DETACHED && s != PairingState::PAIRING) { return s; }
        delay(2u);
    }
    return pairing();
}

static const NodeAddr kTrailerA = fakeAddr(0xA1u);
static const NodeAddr kTrailerB = fakeAddr(0xB2u);
static constexpr uint8_t kAllRounds = 0x1Fu;

/** Bytes that came back on the loopback after `ms` of transmit updates. */
static int bytesSentDuring(uint32_t ms) {
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }
    for (uint32_t t0 = millis(); (millis() - t0) < ms; ) { combus_tx_update(&bus); delay(5u); }
    delay(20u);
    int n = 0;
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); ++n; }
    return n;
}


/** Row 1: unhitched at start: inactive, nothing sent, no fault anywhere. */
static void test_coupling_row1_unhitched_link_is_inactive(void) {
    startCoupledLink();
    hitch(false);
    TEST_ASSERT_EQUAL_INT(0, bytesSentDuring(300u));
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTER_NODE));
}

/** Row 2: unhitched, a frame of the trailer arrives anyway: not applied. */
static void test_coupling_row2_unhitched_frame_not_applied(void) {
    startCoupledLink();
    hitch(false);
    receiveFromTrailer(333u, false, 11u);
    TEST_ASSERT_EQUAL_UINT16(0u, bus.analogBus[kTilt].value);
}

/** Row 3: hitched: it pairs (the requests go out), no fault meanwhile. */
static void test_coupling_row3_hitched_within_grace(void) {
    startCoupledLink();
    combus_coupling_reset();
    hitch(true);
    runLinks(60u);
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);
    CouplingFrame last;
    TEST_ASSERT_TRUE(combus_coupling_last_rx(kLinkIdx, last));          // its own request, back on the loopback
    TEST_ASSERT_TRUE(last.msg == CouplingMsg::REQUEST);
}

/** Row 4: hitched, paired, handshake done, data received: applied. */
static void test_coupling_row4_hitched_alive_applies(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    ensureStable();
    receiveFromTrailer(333u, false, 12u);
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);
}

/** Row 5: hitched, the trailer stays mute: not paired, its own contributor only. */
static void test_coupling_row5_hitched_mute_after_grace(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, nullptr, 0u) == PairingState::FAILED);
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kHitchFail].value);
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTER_NODE));          // a coupled link no longer counts there
}

/** Row 6: unhitching a live link: safe values, contract unknown, the trailer's fault no longer counts. */
static void test_coupling_row6_unhitch_live_link(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    ensureStable();
    receiveFromTrailer(333u, true, 13u);
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);
    TEST_ASSERT_TRUE(bus.digitalBus[kFault].value);

    hitch(false);
    TEST_ASSERT_EQUAL_UINT16(CbusNeutral, bus.analogBus[kTilt].value);
    TEST_ASSERT_FALSE(combus_handshake_is_contract_validated(&s_runtime.handshake));
    com_rx_update(bus);
    TEST_ASSERT_FALSE(bus.digitalBus[kFault].value);
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);
}

/** Row 7: hitched again: a new pairing, no fault meanwhile. */
static void test_coupling_row7_rehitch_new_grace(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, nullptr, 0u) == PairingState::FAILED);
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kHitchFail].value);

    hitch(false);
    hitch(true);
    TEST_ASSERT_TRUE(pairing() == PairingState::PAIRING);
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);                 // healthy while pairing
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::NEVER_SEEN);
}

/** Row 9: ON_COUPLING needs its CouplingDev; with it, the link is accepted. */
static void test_coupling_row9_on_coupling_needs_its_coupling_dev(void) {
    static constexpr ComDev kNoCoupling = {
        "no_coupling", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ON_COUPLING, nullptr, &kLink
    };
    TEST_ASSERT_FALSE(combus_link_check({ &kNoCoupling, &s_portCfg, LinkEnd::TX_RX }));
    TEST_ASSERT_TRUE(combus_link_check({ &kHitchedTrailerDev, &s_portCfg, LinkEnd::TX_RX }));
}

/** A table on a link between boards, or too large for the RX buffers, is refused before the port is opened. */
static void test_link_check_refuses_a_bad_table(void) {
    static constexpr ComDev kBetweenBoards = {
        "table_between_boards", LinkScope::INTRA_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ALWAYS, nullptr, &kLink
    };
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check({ &kBetweenBoards, &s_portCfg, LinkEnd::TX_RX }),
                              "a table between boards reaches the opening of the port");

    static ComPeerLink tooLarge = kLink;
    tooLarge.analog.count = 255u;
    static const ComDev kTooLarge = {
        "table_too_large", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ALWAYS, nullptr, &tooLarge
    };
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check({ &kTooLarge, &s_portCfg, LinkEnd::TX_RX }),
                              "a table too large reaches the opening of the port");
}


// =============================================================================
// COUPLING FRAME
//
// Table validated by the owner: the coupling frame is apart from
// the handshake (seq == 0 + flag kCombusFrameFlagCoupling, 19 bytes), routed
// by combus_rx to the coupling module; it neither makes the link alive nor
// touches the contract.  These rows record a received frame; the pairing
// follows (PAIRING).
// =============================================================================

static CouplingFrame sampleCouplingFrame(void) {
    CouplingFrame f;
    f.msg        = CouplingMsg::REQUEST;
    f.round      = 2u;
    f.addr.type  = LinkAddrType::MAC48;
    for (uint8_t i = 0u; i < 6u; ++i) { f.addr.bytes[i] = (uint8_t)(0x10u + i); }
    f.hitchAgeMs = 40u;
    f.features   = 0u;
    return f;
}

/** Send one coupling frame on the loopback and let combus_rx_update() receive it. */
static void sendCouplingFrame(const CouplingFrame& f) {
    uint8_t buf[kCombusCouplingFrameLen];
    TEST_ASSERT_EQUAL_UINT8(kCombusCouplingFrameLen, combus_coupling_encode(buf, sizeof(buf), f));
    s_port->write(s_port->ctx, buf, kCombusCouplingFrameLen);
    delay(kRxPollMs);
    combus_rx_update();
}

/** Row 1: encode then decode: the same fields, 20 bytes. */
static void test_cpl_frame_row1_round_trip(void) {
    const CouplingFrame f = sampleCouplingFrame();
    uint8_t buf[kCombusCouplingFrameLen];
    TEST_ASSERT_EQUAL_UINT8(20u, kCombusCouplingFrameLen);
    TEST_ASSERT_EQUAL_UINT8(20u, combus_coupling_encode(buf, sizeof(buf), f));
    TEST_ASSERT_EQUAL_UINT8(0u, buf[1 + 2]);                              // seq == 0
    TEST_ASSERT_EQUAL_UINT8(kCombusFrameFlagCoupling, buf[1 + 3]);        // the coupling flag

    CouplingFrame out;
    TEST_ASSERT_TRUE(combus_coupling_decode(buf, sizeof(buf), out));
    TEST_ASSERT_TRUE(out.msg == CouplingMsg::REQUEST);
    TEST_ASSERT_EQUAL_UINT8(2u, out.round);
    TEST_ASSERT_TRUE(out.addr.type == LinkAddrType::MAC48);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(f.addr.bytes, out.addr.bytes, 6u);
    TEST_ASSERT_EQUAL_UINT16(40u, out.hitchAgeMs);
    TEST_ASSERT_EQUAL_UINT16(0u, out.features);
    TEST_ASSERT_EQUAL_UINT8(0u, combus_coupling_encode(buf, 19u, f));    // buffer too small
}

/** Row 2: a corrupted byte (payload or CRC) is refused. */
static void test_cpl_frame_row2_corrupted_is_refused(void) {
    uint8_t buf[kCombusCouplingFrameLen];
    CouplingFrame out;
    for (uint8_t pos : { (uint8_t)7u, (uint8_t)(kCombusCouplingFrameLen - 1u) }) {
        combus_coupling_encode(buf, sizeof(buf), sampleCouplingFrame());
        buf[pos] ^= 0x5Au;
        TEST_ASSERT_FALSE(combus_coupling_decode(buf, sizeof(buf), out));
    }
}

/** A coupling frame across the end of the ring buffer is taken and consumed exactly. */
static void test_cpl_frame_across_the_end_of_the_ring(void) {
    uint8_t frame[kCombusCouplingFrameLen];
    combus_coupling_encode(frame, sizeof(frame), sampleCouplingFrame());

    const uint8_t head = 240u;
    static uint8_t ring[CombusRxBufSize];
    for (uint8_t i = 0u; i < sizeof(frame); ++i) {
        ring[(head + i) % CombusRxBufSize] = frame[i];
    }

    uint8_t ringHead  = head;
    uint8_t ringCount = sizeof(frame);
    TEST_ASSERT_EQUAL_UINT8(sizeof(frame), combus_coupling_tryDecode(kCombusCouplingMaxLinks, ring, CombusRxBufSize, ringHead, ringCount));
    TEST_ASSERT_EQUAL_UINT8((head + sizeof(frame)) % CombusRxBufSize, ringHead);
    TEST_ASSERT_EQUAL_UINT8(0u, ringCount);
}

/** Row 3: the age of the hitch saturates at 65535 ms. */
static void test_cpl_frame_row3_hitch_age_saturates(void) {
    TEST_ASSERT_EQUAL_UINT16(40u, combus_coupling_hitch_age(40u));
    TEST_ASSERT_EQUAL_UINT16(65535u, combus_coupling_hitch_age(65535u));
    TEST_ASSERT_EQUAL_UINT16(65535u, combus_coupling_hitch_age(70000u));
}

/** Row 4: on the loopback, a coupling frame goes to the coupling module, never to the handshake. */
static void test_cpl_frame_row4_routed_to_the_coupling_module(void) {
    startLink();
    combus_coupling_reset();
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }
    s_runtime.handshake.everReceived = false;     // kept from the previous tests: cleared to see this frame only

    sendCouplingFrame(sampleCouplingFrame());
    TEST_ASSERT_EQUAL_UINT32(1u, combus_coupling_rx_count(kLinkIdx));
    CouplingFrame out;
    TEST_ASSERT_TRUE(combus_coupling_last_rx(kLinkIdx, out));
    TEST_ASSERT_EQUAL_UINT8(2u, out.round);
    TEST_ASSERT_EQUAL_UINT16(40u, out.hitchAgeMs);
    TEST_ASSERT_FALSE_MESSAGE(s_runtime.handshake.everReceived, "the handshake took the coupling frame");
}

/** Row 5: a handshake right after it is handled as before: the contract becomes STABLE. */
static void test_cpl_frame_row5_handshake_after_it(void) {
    startLink();
    combus_coupling_reset();
    sendCouplingFrame(sampleCouplingFrame());
    ensureStable();
    TEST_ASSERT_EQUAL_UINT32(1u, combus_coupling_rx_count(kLinkIdx));
}

/** Row 6: on a live link, a coupling frame leaves the contract STABLE and applies no data. */
static void test_cpl_frame_row6_live_link_unchanged(void) {
    startLink();
    ensureStable();
    combus_coupling_reset();
    receiveFromTrailer(333u, false, 13u);
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);

    sendCouplingFrame(sampleCouplingFrame());
    TEST_ASSERT_EQUAL_UINT32(1u, combus_coupling_rx_count(kLinkIdx));
    TEST_ASSERT_TRUE(combus_handshake_is_contract_validated(&s_runtime.handshake));
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);       // no data in a coupling frame

    receiveFromTrailer(444u, false, 14u);                              // the stream is still in sync
    TEST_ASSERT_EQUAL_UINT16(444u, bus.analogBus[kTilt].value);
}

/** Row 7: the identity of this node: a MAC48, not null, the same at each read. */
static void test_cpl_frame_row7_local_addr(void) {
    const NodeAddr a = combus_coupling_local_addr();
    const NodeAddr b = combus_coupling_local_addr();
    TEST_ASSERT_TRUE(a.type == LinkAddrType::MAC48);
    bool nonZero = false;
    for (uint8_t i = 0u; i < 6u; ++i) { nonZero = nonZero || (a.bytes[i] != 0u); }
    TEST_ASSERT_TRUE(nonZero);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(a.bytes, b.bytes, 6u);
}


// =============================================================================
// PAIRING
//
// Rules P1 to P12 validated by the owner.  The board is the
// tractor (socket): its requests come back on the loopback and are ignored;
// the answers of the trailers are forged (answerRequests()).  Rows 12 to 15
// make it the plug side (a copy of the link with role PLUG), the
// requests of the sockets being forged.
// =============================================================================

/** Row 1: one trailer answers the 5 rounds: COUPLED, then the handshake of today. */
static void test_pair_row1_five_answers_coupled(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    com_rx_update(bus);
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::NEVER_SEEN);   // a new grace
    ensureStable();
}

/** Row 2: 4 rounds out of 5: COUPLED. */
static void test_pair_row2_four_answers_coupled(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, 0x1Eu) == PairingState::COUPLED);
}

/** Row 3: 3 rounds out of 5: FAILED, fault, nothing more sent (until a retry). */
static void test_pair_row3_three_answers_failed(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, 0x07u) == PairingState::FAILED);
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kHitchFail].value);
    const uint32_t before = combus_coupling_rx_count(kLinkIdx);
    runLinks(500u);
    TEST_ASSERT_EQUAL_UINT32(before, combus_coupling_rx_count(kLinkIdx));
}

/** Row 4: two trailers answer, both agreeing: CONFLICT, no link, fault. */
static void test_pair_row4_two_trailers_conflict(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds, &kTrailerB, kAllRounds) == PairingState::CONFLICT);
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kHitchFail].value);
}

/** Row 5: B hitched 10 s ago (out of the tolerance), A agrees: COUPLED with A, B ignored. */
static void test_pair_row5_old_hitch_ignored(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds, &kTrailerB, kAllRounds, 10000) == PairingState::COUPLED);
}

/** Row 6: the requests: 5, rounds 1 to 5, 75 to 125 ms apart. */
static void test_pair_row6_requests_timing(void) {
    startCoupledLink();
    combus_coupling_reset();
    hitch(true);
    uint32_t at[kCouplingRounds] = {};
    uint8_t  n = 0u;
    uint32_t seen = 0u;
    for (uint32_t t0 = millis(); (millis() - t0) < 1500u && pairing() == PairingState::PAIRING; ) {
        com_rx_update(bus);
        CouplingFrame last;
        const uint32_t c = combus_coupling_rx_count(kLinkIdx);
        if (c != seen && combus_coupling_last_rx(kLinkIdx, last) && last.msg == CouplingMsg::REQUEST && n < kCouplingRounds) {
            TEST_ASSERT_EQUAL_UINT8(n + 1u, last.round);
            at[n++] = millis();
        }
        seen = c;
        delay(1u);
    }
    TEST_ASSERT_EQUAL_UINT8(kCouplingRounds, n);
    for (uint8_t i = 1u; i < n; ++i) {
        const uint32_t gap = at[i] - at[i - 1u];
        TEST_ASSERT_TRUE_MESSAGE(gap >= 70u && gap <= 135u, "a gap between two requests is out of 75..125 ms");
    }
}

/** Rows 7 and 8: only its own requests come back: FAILED; nothing but coupling frames meanwhile. */
static void test_pair_row7_no_self_pairing(void) {
    startCoupledLink();
    s_runtime.handshake.everReceived = false;
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, nullptr, 0u) == PairingState::FAILED);
    TEST_ASSERT_FALSE_MESSAGE(s_runtime.handshake.everReceived, "a handshake went out while pairing");
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::NEVER_SEEN);
}

/** Row 9: the command goes off while pairing: DETACHED at once, no fault. */
static void test_pair_row9_off_while_pairing(void) {
    startCoupledLink();
    hitch(true);
    runLinks(120u);
    TEST_ASSERT_TRUE(pairing() == PairingState::PAIRING);
    hitch(false);
    TEST_ASSERT_TRUE(pairing() == PairingState::DETACHED);
    com_rx_update(bus);
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);
}

/** Row 10: CONFLICT, then the command off and on: a new pairing. */
static void test_pair_row10_conflict_then_new_pairing(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds, &kTrailerB, kAllRounds) == PairingState::CONFLICT);
    hitch(false);
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
}

/** Row 11: COUPLED, then an answer of B arrives: ignored. */
static void test_pair_row11_coupled_ignores_coupling_frames(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    sendCoupling(CouplingMsg::ANSWER, kTrailerB, 1u);
    runLinks(60u);
    TEST_ASSERT_TRUE(pairing() == PairingState::COUPLED);
}


    // --- The board as a plug (rows 12 to 15) ---
static constexpr ComPeerLink kAttLink = {
    kLink.coupler, ComLinkRole::PLUG, kLink.expected, kLink.announced, kLink.analog, kLink.digital
};
static constexpr ComDev kPlugDev = {
    "test_as_plug", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ON_COUPLING, &kHitch, &kAttLink
};
static const NodeAddr kSocket1 = fakeAddr(0xC1u);
static const NodeAddr kSocket2 = fakeAddr(0xC2u);

static void startPlugLink(void) {
    resetBus();
    const ComDevMap map = { &kPlugDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &bus;
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }
    combus_coupling_reset();
}

/** Row 12: a request that agrees: an answer, same round, its MAC, its age. */
static void test_pair_row12_plug_answers(void) {
    startPlugLink();
    hitch(true);
    sendCoupling(CouplingMsg::REQUEST, kSocket1, 1u);
    runLinks(60u);
    CouplingFrame last;
    TEST_ASSERT_TRUE(combus_coupling_last_rx(kLinkIdx, last));
    TEST_ASSERT_TRUE_MESSAGE(last.msg == CouplingMsg::ANSWER, "no answer to the request");
    TEST_ASSERT_EQUAL_UINT8(1u, last.round);
    const NodeAddr own = combus_coupling_local_addr();
    TEST_ASSERT_EQUAL_UINT8_ARRAY(own.bytes, last.addr.bytes, 6u);
    const uint32_t age = millis() - s_hitchMs;
    TEST_ASSERT_TRUE(last.hitchAgeMs <= age && (age - last.hitchAgeMs) < 100u);
}

/** Row 13: a request out of the tolerance: no answer. */
static void test_pair_row13_plug_ignores_old_request(void) {
    startPlugLink();
    hitch(true);
    sendCoupling(CouplingMsg::REQUEST, kSocket1, 1u, 10000);
    runLinks(60u);
    CouplingFrame last;
    TEST_ASSERT_TRUE(combus_coupling_last_rx(kLinkIdx, last));
    TEST_ASSERT_TRUE_MESSAGE(last.msg == CouplingMsg::REQUEST, "it answered a request out of the tolerance");
    TEST_ASSERT_EQUAL_UINT32(1u, combus_coupling_rx_count(kLinkIdx));
}

/** Row 14: requests from two sockets: CONFLICT, no link. */
static void test_pair_row14_plug_two_sockets(void) {
    startPlugLink();
    hitch(true);
    sendCoupling(CouplingMsg::REQUEST, kSocket1, 1u);
    runLinks(40u);
    sendCoupling(CouplingMsg::REQUEST, kSocket2, 2u);
    runLinks(40u);
    TEST_ASSERT_TRUE(pairing() == PairingState::CONFLICT);
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kHitchFail].value);
}

/** Row 15: 4 requests from one socket: COUPLED once the window closes. */
static void test_pair_row15_plug_coupled(void) {
    startPlugLink();
    hitch(true);
    for (uint8_t r = 1u; r <= 4u; ++r) {
        sendCoupling(CouplingMsg::REQUEST, kSocket1, r);
        runLinks(100u);
    }
    TEST_ASSERT_TRUE(pairing() == PairingState::PAIRING);              // the window is still open
    runLinks(600u);
    TEST_ASSERT_TRUE(pairing() == PairingState::COUPLED);
}


    // --- Debounce (rows 16 and 17) and retries (rows 18 and 19) ---
static constexpr CouplingDev kDebouncedHitch = {
    "test_coupler_debounced", DigitalComBusID::TEST_HITCHED, DigitalComBusID::TEST_HITCH_LINK_FAIL, 200u, 50u, 300u
};
static constexpr ComDev kDebouncedDev = {
    "test_trailer_debounced", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ON_COUPLING, &kDebouncedHitch, &kLink
};

static void startDebouncedLink(void) {
    resetBus();
    const ComDevMap map = { &kDebouncedDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &bus;
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }
}

/** Row 16: the trigger drops 100 ms (releaseMs = 300) and comes back: still COUPLED, data applied. */
static void test_pair_row16_short_drop_kept(void) {
    startDebouncedLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    ensureStable();
    bus.digitalBus[kHitched].value = false;
    runLinks(100u);
    bus.digitalBus[kHitched].value = true;
    runLinks(20u);
    TEST_ASSERT_TRUE(pairing() == PairingState::COUPLED);
    receiveFromTrailer(444u, false, 15u);
    TEST_ASSERT_EQUAL_UINT16(444u, bus.analogBus[kTilt].value);
}

/** Row 17: the trigger stays down beyond releaseMs: DETACHED, safe values. */
static void test_pair_row17_long_drop_detached(void) {
    startDebouncedLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    ensureStable();
    receiveFromTrailer(333u, false, 16u);
    TEST_ASSERT_EQUAL_UINT16(333u, bus.analogBus[kTilt].value);
    bus.digitalBus[kHitched].value = false;
    runLinks(200u);
    TEST_ASSERT_TRUE(pairing() == PairingState::COUPLED);             // not yet
    runLinks(200u);
    TEST_ASSERT_TRUE(pairing() == PairingState::DETACHED);
    TEST_ASSERT_EQUAL_UINT16(CbusNeutral, bus.analogBus[kTilt].value);
}

/** Row 18: FAILED, the command still on: a new pairing after kCouplingRetryMs, which succeeds. */
static void test_pair_row18_retry_succeeds(void) {
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, nullptr, 0u) == PairingState::FAILED);
    const uint32_t failedAt = millis();
    TEST_ASSERT_TRUE(answerRequests(kCouplingRetryMs + 1500u, &kTrailerA, kAllRounds, nullptr, 0u, 0, false) == PairingState::COUPLED);
    TEST_ASSERT_TRUE(millis() - failedAt >= kCouplingRetryMs);
}

/** Row 19: every retry fails: FAILED for good, no more request. */
static void test_pair_row19_retries_exhausted(void) {
    startCoupledLink();
    hitch(true);
    answerRequests((kCouplingRetries + 1u) * (kCouplingRetryMs + 800u), nullptr, 0u, nullptr, 0u, 0, false);
    TEST_ASSERT_TRUE(pairing() == PairingState::FAILED);
    const uint32_t before = combus_coupling_rx_count(kLinkIdx);
    runLinks(kCouplingRetryMs + 500u);
    TEST_ASSERT_EQUAL_UINT32(before, combus_coupling_rx_count(kLinkIdx));
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kHitchFail].value);
}

/** Row 20: a request from another socket, agreeing: CONFLICT at once, fault, never retried. */
static void test_pair_row20_socket_hears_a_socket(void) {
    startCoupledLink();
    hitch(true);
    runLinks(120u);
    TEST_ASSERT_TRUE(pairing() == PairingState::PAIRING);
    sendCoupling(CouplingMsg::REQUEST, kSocket1, 1u);
    runLinks(40u);
    TEST_ASSERT_TRUE_MESSAGE(pairing() == PairingState::CONFLICT, "a request from another socket was not a conflict");
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kHitchFail].value);
    runLinks(kCouplingRetryMs + 500u);
    TEST_ASSERT_TRUE_MESSAGE(pairing() == PairingState::CONFLICT, "the conflict was retried");
    TEST_ASSERT_TRUE(bus.digitalBus[kHitchFail].value);
}

/** Row 22: after that CONFLICT, one request of its own goes back (same round), then nothing more. */
static void test_pair_row22_socket_sends_one_request_back(void) {
    startCoupledLink();
    hitch(true);
    runLinks(120u);
    sendCoupling(CouplingMsg::REQUEST, kSocket1, 2u);
    for (uint32_t t0 = millis(); (millis() - t0) < 100u && pairing() != PairingState::CONFLICT; ) { com_rx_update(bus); delay(1u); }
    TEST_ASSERT_TRUE(pairing() == PairingState::CONFLICT);
    const uint32_t c0 = combus_coupling_rx_count(kLinkIdx);
    runLinks(30u);
    CouplingFrame last;
    TEST_ASSERT_TRUE(combus_coupling_last_rx(kLinkIdx, last));
    TEST_ASSERT_TRUE_MESSAGE(combus_coupling_rx_count(kLinkIdx) > c0, "no request went back to the other socket");
    TEST_ASSERT_TRUE(last.msg == CouplingMsg::REQUEST);
    TEST_ASSERT_EQUAL_UINT8(2u, last.round);
    const NodeAddr self = combus_coupling_local_addr();
    TEST_ASSERT_EQUAL_UINT8_ARRAY(self.bytes, last.addr.bytes, 6u);
    const uint32_t c1 = combus_coupling_rx_count(kLinkIdx);
    runLinks(kCouplingRetryMs + 500u);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(c1, combus_coupling_rx_count(kLinkIdx), "it went on sending after the conflict");
}

/** Row 21: a request from another socket hitched 10 s ago: ignored, the pairing goes on. */
static void test_pair_row21_socket_ignores_an_old_request(void) {
    startCoupledLink();
    hitch(true);
    runLinks(120u);
    sendCoupling(CouplingMsg::REQUEST, kSocket1, 1u, 10000);
    runLinks(40u);
    TEST_ASSERT_TRUE_MESSAGE(pairing() == PairingState::PAIRING, "a request out of the tolerance ended the pairing");
}


    // --- Review 04: coupling and pairing ---

/** A trailer without identity (no MAC read) never pairs: its answers are ignored (review 04, BUG01). */
static void test_pair_row23_no_identity_never_pairs(void) {
    startCoupledLink();
    hitch(true);
    const NodeAddr none = {};                                       // type NONE, bytes at 0
    TEST_ASSERT_TRUE_MESSAGE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED,
                             "a trailer with its identity did not pair: the test cannot bite");
    hitch(false);
    runLinks(50u);

    hitch(true);
    TEST_ASSERT_FALSE_MESSAGE(answerRequests(1500u, &none, kAllRounds) == PairingState::COUPLED,
                              "a trailer without identity paired");
}

/** Hitched for more than 65.5 s on both ends: saturated ages never agree (review 04, BUG05). */
static void test_pair_row24_saturated_ages_never_agree(void) {
    startCoupledLink();
    hitch(true);
    s_runtime.coupling.pairing.t0Ms = millis() - 70000u;           // the tractor hitched 70 s ago
    s_hitchMs                       = millis() - 70000u;           // the trailer too: both ages read 65535
    TEST_ASSERT_FALSE_MESSAGE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED,
                              "two saturated ages agreed");
}

static constexpr CouplingDev kBouncyHitch = {                       // a debounce long enough for a bounce
    "test_bouncy", DigitalComBusID::TEST_HITCHED, DigitalComBusID::TEST_HITCH_LINK_FAIL, 50u, 100u, 300u
};
static constexpr ComDev kBouncyTrailerDev = {
    "test_trailer_bouncy", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ON_COUPLING, &kBouncyHitch, &kLink
};

/**
 * The trigger of the tractor bounces for 70 ms after its first contact, the trailer's
 * does not: the age of the hitch counts from the first contact of the run, on both ends,
 * and the pairing succeeds (review 04, BUG04).
 */
static void test_pair_row25_age_from_the_first_contact(void) {
    resetBus();
    const ComDevMap map = { &kBouncyTrailerDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &bus;
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }

    hitch(true);                                                    // first contact: the age of the trailer counts from here
    runLinks(10u);
    bus.digitalBus[kHitched].value = false;                         // bounce: back within engageMs
    runLinks(60u);
    bus.digitalBus[kHitched].value = true;
    TEST_ASSERT_TRUE_MESSAGE(answerRequests(2500u, &kTrailerA, kAllRounds) == PairingState::COUPLED,
                             "a bounce of the trigger shifted the age of the hitch");
}

/** A plug hitched that hears no request ends FAILED, at fault, after the budget of a socket (review 04, BUG03). */
static void test_pair_row26_plug_without_request_fails(void) {
    startPlugLink();
    hitch(true);
    runLinks(kCouplingPlugWaitMs / 2u);
    TEST_ASSERT_TRUE_MESSAGE(pairing() == PairingState::PAIRING, "the plug gave up before the budget of a socket");
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);

    runLinks(kCouplingPlugWaitMs / 2u + 300u);
    TEST_ASSERT_TRUE_MESSAGE(pairing() == PairingState::FAILED, "a plug without request still PAIRING");
    TEST_ASSERT_TRUE_MESSAGE(bus.digitalBus[kHitchFail].value, "a plug without request reports no fault");
}


// =============================================================================
// CHAIN OF THE COUPLER
//
// Rules validated by the owner: the chain of the TEST coupler
// (core/config/couplers/test_coupler/test_coupler_chain.cpp) latches the
// coupling button (TEST_COUPLER_BTN, input of the machine type) into the
// command (TEST_COUPLER_CMD, local channel of the coupler, the trigger): at
// once on the press (ON_PRESS, no hold), never on a release (the loss of the
// remote would read as one); coupling needs the engaged switch
// (TEST_COUPLER_ENGAGED_SW, HAS_TEST_COUPLER_ENGAGED_SW) settled for
// kTestCouplerEngagedDelayMs (cb_delay_fn), uncoupling never.
// =============================================================================

static constexpr uint8_t kCouplerBtn = static_cast<uint8_t>(DigitalComBusID::TEST_COUPLER_BTN);
static constexpr uint8_t kCouplerCmd = static_cast<uint8_t>(DigitalComBusID::TEST_COUPLER_CMD);
static constexpr uint8_t kEngagedSw  = static_cast<uint8_t>(DigitalComBusID::TEST_COUPLER_ENGAGED_SW);

static constexpr CouplingDev kChainedCoupler = {
    "test_coupler_chained", DigitalComBusID::TEST_COUPLER_CMD, DigitalComBusID::TEST_HITCH_LINK_FAIL,
    200u, 0u, 0u, &test_coupler_socket_chain
};
static constexpr ComDev kChainedDev = {
    "test_trailer_chained", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ON_COUPLING, &kChainedCoupler, &kLink
};

static void startChainedLink(bool engaged) {
    resetBus();
    test_coupler_socket_chain_reset();                 // no history from the previous test
    const ComDevMap map = { &kChainedDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &bus;
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }
    bus.digitalBus[kEngagedSw].value = engaged;
    com_rx_update(bus);                                 // the toggle sees the button released
    if (engaged) { runLinks(kTestCouplerEngagedDelayMs + 30u); }   // the switch has settled
}

/** The button goes down: one cycle (the command must already have moved: ON_PRESS). */
static void buttonDown(void) {
    if (!bus.digitalBus[kCouplerCmd].value) { s_hitchMs = millis(); }   // the command rises now: origin of the age
    bus.digitalBus[kCouplerBtn].value = true;
    com_rx_update(bus);
}

static void buttonUp(void) {
    bus.digitalBus[kCouplerBtn].value = false;
    com_rx_update(bus);
}

/** Rows 1 and 2: a short press latches the command at once, the pairing starts. */
static void test_chain_row1_press_latches_at_once(void) {
    startChainedLink(true);
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerCmd].value);              // low at boot
    buttonDown();
    TEST_ASSERT_TRUE_MESSAGE(bus.digitalBus[kCouplerCmd].value, "the command waits for the release");
    TEST_ASSERT_TRUE(pairing() == PairingState::PAIRING);
    buttonUp();
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerCmd].value);
}

/** Rows 3 and 4: coupled, the button stays at its safe value (remote lost, then back released): nothing moves. */
static void test_chain_row3_remote_loss_keeps_the_command(void) {
    startChainedLink(true);
    buttonDown();
    buttonUp();
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    bus.digitalBus[kCouplerBtn].value = false;                         // the safe value of a lost remote
    runLinks(300u);
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerCmd].value);
    TEST_ASSERT_TRUE(pairing() == PairingState::COUPLED);
}

/** Row 5: coupled, a new press: the command falls, DETACHED. */
static void test_chain_row5_second_press_uncouples(void) {
    startChainedLink(true);
    buttonDown();
    buttonUp();
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    buttonDown();
    buttonUp();
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerCmd].value);
    TEST_ASSERT_TRUE(pairing() == PairingState::DETACHED);
}

/** Row 6: the button held: one toggle only. */
static void test_chain_row6_held_button_toggles_once(void) {
    startChainedLink(true);
    buttonDown();
    runLinks(300u);
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerCmd].value);
    buttonUp();
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerCmd].value);
}

/** Row 10: a press without the engaged switch: nothing. */
static void test_chain_row10_no_coupling_without_the_switch(void) {
    startChainedLink(false);
    buttonDown();
    buttonUp();
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerCmd].value);
    TEST_ASSERT_TRUE(pairing() == PairingState::DETACHED);
}

/** Row 10b: the button held while approaching: it couples once the switch has settled, not before. */
static void test_chain_row10b_held_button_couples_on_engagement(void) {
    startChainedLink(false);
    buttonDown();
    runLinks(50u);
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerCmd].value);
    bus.digitalBus[kEngagedSw].value = true;
    com_rx_update(bus);
    TEST_ASSERT_FALSE_MESSAGE(bus.digitalBus[kCouplerCmd].value, "coupled before the switch has settled");
    runLinks(kTestCouplerEngagedDelayMs + 30u);
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerCmd].value);
    buttonUp();
}

/** Row 10c: the switch bounces (on shorter than its settle time) while the button is held: no coupling. */
static void test_chain_row10c_bouncing_switch_never_couples(void) {
    startChainedLink(false);
    buttonDown();
    for (uint8_t i = 0u; i < 4u; ++i) {
        bus.digitalBus[kEngagedSw].value = true;
        runLinks(kTestCouplerEngagedDelayMs / 2u);
        bus.digitalBus[kEngagedSw].value = false;
        runLinks(20u);
    }
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerCmd].value);
    buttonUp();
}

/** Row 11: uncoupling never needs the switch. */
static void test_chain_row11_uncoupling_without_the_switch(void) {
    startChainedLink(true);
    buttonDown();
    buttonUp();
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerCmd].value);
    bus.digitalBus[kEngagedSw].value = false;
    buttonDown();
    buttonUp();
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerCmd].value);
}


// =============================================================================
// PASSIVE COUPLER AND COUPLED OUTPUT
//
// Rules validated by the owner: a passive coupler (a tool coupled
// by hand) is a local instance of the coupler, without link; its trigger is
// its detector, coupled once settled (engageMs / releaseMs), without pairing.
// CouplingDev::coupled is written by the core: active, COUPLED and the
// detector settled when there is one; passive, the detector settled.  The
// identity of the coupled element is read by CouplingDev::readId (anchor of a
// future RFID reader, faked here) or taken from CouplingDev::defaultId.
// =============================================================================

static constexpr uint8_t kToolDetect   = static_cast<uint8_t>(DigitalComBusID::TEST_TOOL_DETECT_SW);
static constexpr uint8_t kToolAttached = static_cast<uint8_t>(DigitalComBusID::TEST_TOOL_ATTACHED);
static constexpr uint8_t kCouplerCoupled = static_cast<uint8_t>(DigitalComBusID::TEST_COUPLER_COUPLED);

static bool       s_fakeReadOk = false;
static CouplingId s_fakeId     = {};

    // A fake reader (the anchor of a future RFID reader).
static bool fakeReadId(CouplingId& out) {
    if (!s_fakeReadOk) { return false; }
    out = s_fakeId;
    return true;
}

static constexpr CouplingDev kToolDev = {
    "test_tool", DigitalComBusID::TEST_TOOL_DETECT_SW, std::nullopt, 200u, 50u, 300u, nullptr,
    DigitalComBusID::TEST_TOOL_ATTACHED, std::nullopt, CouplingId{ 1u, 0u }, nullptr
};
static constexpr CouplingDev kToolDevWithReader = {
    "test_tool_reader", DigitalComBusID::TEST_TOOL_DETECT_SW, std::nullopt, 200u, 50u, 300u, nullptr,
    DigitalComBusID::TEST_TOOL_ATTACHED, std::nullopt, CouplingId{ 1u, 0u }, &fakeReadId
};
static ComCouplingRuntime s_tools[1];

static void startTool(const CouplingDev& dev) {
    resetBus();
    s_tools[0].dev = &dev;
    combus_couplings_watch(s_tools, 1u);
    com_rx_update(bus);
}

/** Row 3: the detector settles (beyond engageMs): attached, default identity. */
static void test_tool_row3_detector_settles(void) {
    startTool(kToolDev);
    bus.digitalBus[kToolDetect].value = true;
    runLinks(20u);
    TEST_ASSERT_FALSE(bus.digitalBus[kToolAttached].value);            // not yet
    runLinks(60u);
    TEST_ASSERT_TRUE(bus.digitalBus[kToolAttached].value);
    TEST_ASSERT_TRUE(combus_couplings_state(0u) == PairingState::COUPLED);
    TEST_ASSERT_EQUAL_UINT16(1u, combus_couplings_id(0u).type);
}

/** Row 4: the detector bounces (shorter than engageMs): nothing. */
static void test_tool_row4_bouncing_detector(void) {
    startTool(kToolDev);
    for (uint8_t i = 0u; i < 4u; ++i) {
        bus.digitalBus[kToolDetect].value = true;
        runLinks(25u);
        bus.digitalBus[kToolDetect].value = false;
        runLinks(10u);
    }
    TEST_ASSERT_FALSE(bus.digitalBus[kToolAttached].value);
}

/** Rows 5 and 6: a drop shorter than releaseMs keeps it; a longer one detaches it, identity cleared. */
static void test_tool_row5_row6_release(void) {
    startTool(kToolDev);
    bus.digitalBus[kToolDetect].value = true;
    runLinks(80u);
    TEST_ASSERT_TRUE(bus.digitalBus[kToolAttached].value);
    bus.digitalBus[kToolDetect].value = false;
    runLinks(150u);
    TEST_ASSERT_TRUE(bus.digitalBus[kToolAttached].value);             // row 5
    bus.digitalBus[kToolDetect].value = true;
    runLinks(20u);
    bus.digitalBus[kToolDetect].value = false;
    runLinks(350u);
    TEST_ASSERT_FALSE(bus.digitalBus[kToolAttached].value);            // row 6
    TEST_ASSERT_EQUAL_UINT16(0u, combus_couplings_id(0u).type);
}

/** Row 7: the reader reads an identity: it is the one kept. */
static void test_tool_row7_reader_identity(void) {
    s_fakeReadOk = true;
    s_fakeId     = CouplingId{ 7u, 0x3u };
    startTool(kToolDevWithReader);
    bus.digitalBus[kToolDetect].value = true;
    runLinks(80u);
    TEST_ASSERT_EQUAL_UINT16(7u, combus_couplings_id(0u).type);
    TEST_ASSERT_EQUAL_UINT16(0x3u, combus_couplings_id(0u).features);
}

/** Row 8: the reader reads nothing (no tag): the default identity (simple mode). */
static void test_tool_row8_reader_fails_default(void) {
    s_fakeReadOk = false;
    startTool(kToolDevWithReader);
    bus.digitalBus[kToolDetect].value = true;
    runLinks(80u);
    TEST_ASSERT_TRUE(bus.digitalBus[kToolAttached].value);
    TEST_ASSERT_EQUAL_UINT16(1u, combus_couplings_id(0u).type);
    TEST_ASSERT_EQUAL_UINT16(0u, combus_couplings_id(0u).features);
}

    // --- Row 9: the coupled output of an active coupler ---
static constexpr CouplingDev kDetectedCoupler = {
    "test_coupler_detected", DigitalComBusID::TEST_COUPLER_CMD, DigitalComBusID::TEST_HITCH_LINK_FAIL,
    200u, 0u, 0u, &test_coupler_socket_chain,
    DigitalComBusID::TEST_COUPLER_COUPLED, DigitalComBusID::TEST_COUPLER_ENGAGED_SW, CouplingId{}, nullptr
};
static constexpr ComDev kDetectedDev = {
    "test_trailer_detected", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ON_COUPLING, &kDetectedCoupler, &kLink
};

/** Row 9: active: coupled once COUPLED with the detector settled; the detector drops: coupled falls. */
static void test_tool_row9_active_coupled_output(void) {
    combus_couplings_watch(nullptr, 0u);
    resetBus();
    test_coupler_socket_chain_reset();
    const ComDevMap map = { &kDetectedDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &bus;
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);
    while (s_port->available(s_port->ctx) > 0) { s_port->readByte(s_port->ctx); }
    bus.digitalBus[kEngagedSw].value = true;
    runLinks(kTestCouplerEngagedDelayMs + 30u);
    buttonDown();
    buttonUp();
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerCoupled].value);          // pairing: not coupled yet
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    com_rx_update(bus);
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerCoupled].value);
    bus.digitalBus[kEngagedSw].value = false;                          // the detector drops (engageMs = releaseMs = 0)
    com_rx_update(bus);
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerCoupled].value);
    TEST_ASSERT_TRUE(pairing() == PairingState::COUPLED);              // the link itself is still paired
}


// =============================================================================
// SNAPSHOTS FOR THE DASHBOARDS (links view)
//
// The links view reads copies exposed by combus_links (combus_links_view,
// combus_couplings_view), never its internal structures.
// =============================================================================

/** View row 1: a coupled link, paired: its snapshot tells the coupler, the role, the pairing, the candidate. */
static void test_view_row1_coupled_link_snapshot(void) {
    combus_couplings_watch(nullptr, 0u);
    startCoupledLink();
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    TEST_ASSERT_EQUAL_UINT8(1u, combus_links_count());
    ComLinkView v;
    TEST_ASSERT_TRUE(combus_links_view(kLinkIdx, v));
    TEST_ASSERT_EQUAL_STRING("test_trailer_hitched", v.name);
    TEST_ASSERT_TRUE(v.scope == LinkScope::INTER_NODE);
    TEST_ASSERT_TRUE(v.receives);
    TEST_ASSERT_NOT_NULL(v.peer);
    TEST_ASSERT_EQUAL_STRING("test_coupler", v.peer->coupler);
    TEST_ASSERT_TRUE(v.peer->role == ComLinkRole::SOCKET);
    TEST_ASSERT_TRUE(v.coupling == &kHitch);
    TEST_ASSERT_TRUE(v.pairing.state == PairingState::COUPLED);
    TEST_ASSERT_EQUAL_UINT8(1u, v.pairing.nCand);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(kTrailerA.bytes, v.pairing.cand[0].addr.bytes, 6u);
    TEST_ASSERT_EQUAL_HEX8(kAllRounds, v.pairing.cand[0].rounds);
    TEST_ASSERT_FALSE(combus_links_view(1u, v));                       // out of range
}

/** View row 2: a passive coupler: its snapshot tells its state and identity. */
static void test_view_row2_passive_coupler_snapshot(void) {
    startTool(kToolDev);
    bus.digitalBus[kToolDetect].value = true;
    runLinks(80u);
    TEST_ASSERT_EQUAL_UINT8(1u, combus_couplings_count());
    ComCouplingRuntime c;
    TEST_ASSERT_TRUE(combus_couplings_view(0u, c));
    TEST_ASSERT_TRUE(c.dev == &kToolDev);
    TEST_ASSERT_TRUE(c.pairing.state == PairingState::COUPLED);
    TEST_ASSERT_EQUAL_UINT16(1u, c.pairing.id.type);
    TEST_ASSERT_FALSE(combus_couplings_view(1u, c));
}


// =============================================================================
// PAIRED PEER (frames of another identity)
//
// Validated by the owner: a data frame carries no sender, so the
// filter belongs to the transport.  Once COUPLED, the identity of the peer is
// kept and handed to the transport (ComPort::setPeer, a fake one here), cleared
// when detached.  A coupling frame of another identity is counted and journaled.
// TODO(chantier 5, ESP-NOW): prove the real filtering with two nodes in radio.
// =============================================================================

static uint8_t s_setPeerAddr[6] = {};
static uint8_t s_setPeerLen     = 0xFFu;   // 0xFF: never called
static uint8_t s_setPeerCalls   = 0u;

static void fakeSetPeer(void* ctx, const uint8_t* addr, uint8_t len) {
    (void)ctx;
    s_setPeerCalls++;
    s_setPeerLen = addr ? len : 0u;
    if (addr) { memcpy(s_setPeerAddr, addr, 6u); }
}

static void startPeerTest(void) {
    combus_couplings_watch(nullptr, 0u);
    s_setPeerLen   = 0xFFu;
    s_setPeerCalls = 0u;
    s_port->setPeer = fakeSetPeer;
    startCoupledLink();
}

/** Row 1: paired: the peer is kept and handed to the transport. */
static void test_peer_row1_handed_to_the_transport(void) {
    startPeerTest();
    hitch(true);
    const PairingState s = answerRequests(1500u, &kTrailerA, kAllRounds);
    s_port->setPeer = nullptr;
    TEST_ASSERT_TRUE(s == PairingState::COUPLED);
    TEST_ASSERT_EQUAL_UINT8(1u, s_setPeerCalls);
    TEST_ASSERT_EQUAL_UINT8(6u, s_setPeerLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(kTrailerA.bytes, s_setPeerAddr, 6u);
    ComLinkView v;
    TEST_ASSERT_TRUE(combus_links_view(kLinkIdx, v));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(kTrailerA.bytes, v.pairing.peer.bytes, 6u);
}

/** Row 2: detached: the transport forgets the peer. */
static void test_peer_row2_cleared_when_detached(void) {
    startPeerTest();
    hitch(true);
    const PairingState s = answerRequests(1500u, &kTrailerA, kAllRounds);
    hitch(false);
    s_port->setPeer = nullptr;
    TEST_ASSERT_TRUE(s == PairingState::COUPLED);
    TEST_ASSERT_EQUAL_UINT8(2u, s_setPeerCalls);
    TEST_ASSERT_EQUAL_UINT8(0u, s_setPeerLen);
    ComLinkView v;
    TEST_ASSERT_TRUE(combus_links_view(kLinkIdx, v));
    TEST_ASSERT_TRUE(v.pairing.peer.type == LinkAddrType::NONE);
}

/** Row 3: a failed pairing gives the transport no peer. */
static void test_peer_row3_no_peer_when_failed(void) {
    startPeerTest();
    hitch(true);
    const PairingState s = answerRequests(1500u, nullptr, 0u);
    s_port->setPeer = nullptr;
    TEST_ASSERT_TRUE(s == PairingState::FAILED);
    TEST_ASSERT_EQUAL_UINT8(0u, s_setPeerCalls);
}

/** Row 4: coupled, frames of another identity are counted; those of the peer are not; still COUPLED. */
static void test_peer_row4_foreign_frames_counted(void) {
    startPeerTest();
    s_port->setPeer = nullptr;
    hitch(true);
    TEST_ASSERT_TRUE(answerRequests(1500u, &kTrailerA, kAllRounds) == PairingState::COUPLED);
    sendCoupling(CouplingMsg::ANSWER, kTrailerA, 1u);
    runLinks(40u);
    ComLinkView v;
    TEST_ASSERT_TRUE(combus_links_view(kLinkIdx, v));
    TEST_ASSERT_EQUAL_UINT16(0u, v.pairing.foreignFrames);
    sendCoupling(CouplingMsg::ANSWER, kTrailerB, 1u);
    sendCoupling(CouplingMsg::REQUEST, kTrailerB, 2u);
    runLinks(40u);
    TEST_ASSERT_TRUE(combus_links_view(kLinkIdx, v));
    TEST_ASSERT_EQUAL_UINT16(2u, v.pairing.foreignFrames);
    TEST_ASSERT_TRUE(v.pairing.state == PairingState::COUPLED);
}


// =============================================================================
// ACCESSORS OF THE LOGICAL VALUE
// =============================================================================

static constexpr AnalogComBusID kGearId  = AnalogComBusID::TEST_GEAR_BUS;       // zeroAt: neutral
static constexpr AnalogComBusID kBrakeId = AnalogComBusID::TEST_THROTTLE_BUS;   // without zeroAt: neutral (the other models of the test are centred)

static uint16_t rawOf(AnalogComBusID id) { return bus.analogBus[static_cast<uint8_t>(id)].value; }
static void     setRaw(AnalogComBusID id, uint16_t v) { bus.analogBus[static_cast<uint8_t>(id)].value = v; }


void test_zero_row1_flag_generated(void) {
    TEST_ASSERT_TRUE(bus.analogBus[static_cast<uint8_t>(kGearId)].zeroAtNeutral);
    TEST_ASSERT_FALSE(bus.analogBus[static_cast<uint8_t>(kBrakeId)].zeroAtNeutral);
}


void test_zero_row2_read_logical(void) {
    setRaw(kGearId, CbusNeutral);
    TEST_ASSERT_EQUAL_INT32(0, combus_get_analog(bus, kGearId));
    setRaw(kGearId, CbusNeutral + 2u);
    TEST_ASSERT_EQUAL_INT32(2, combus_get_analog(bus, kGearId));
    setRaw(kGearId, CbusNeutral - 767u);
    TEST_ASSERT_EQUAL_INT32(-767, combus_get_analog(bus, kGearId));      // negative: a real value
    setRaw(kGearId, 0u);
    TEST_ASSERT_EQUAL_INT32(-static_cast<int32_t>(CbusNeutral), combus_get_analog(bus, kGearId));
    setRaw(kGearId, CbusMaxVal);
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(CbusMaxVal) - static_cast<int32_t>(CbusNeutral),
                            combus_get_analog(bus, kGearId));
}


void test_zero_row3_write_logical(void) {
    TEST_ASSERT_TRUE(combus_set_analog(bus, kGearId, 3));
    TEST_ASSERT_EQUAL_UINT16(CbusNeutral + 3u, rawOf(kGearId));
    TEST_ASSERT_TRUE(combus_set_analog(bus, kGearId, -1));
    TEST_ASSERT_EQUAL_UINT16(CbusNeutral - 1u, rawOf(kGearId));
}


void test_zero_row4_write_is_bounded(void) {
    combus_set_analog(bus, kGearId, 70000);
    TEST_ASSERT_EQUAL_UINT16(CbusMaxVal, rawOf(kGearId));
    combus_set_analog(bus, kGearId, -40000);
    TEST_ASSERT_EQUAL_UINT16(0u, rawOf(kGearId));
}


void test_zero_row5_channel_without_zero_at_unchanged(void) {
    combus_set_analog(bus, kBrakeId, 111);
    TEST_ASSERT_EQUAL_UINT16(111u, rawOf(kBrakeId));
    TEST_ASSERT_EQUAL_INT32(111, combus_get_analog(bus, kBrakeId));
    combus_set_analog(bus, kBrakeId, -5);                // no negative without zeroAt: bounded at 0
    TEST_ASSERT_EQUAL_UINT16(0u, rawOf(kBrakeId));
}


void test_zero_row6_raw_accessors_never_offset(void) {
    TEST_ASSERT_TRUE(combus_set_raw_analog(bus, kGearId, 1234u));
    TEST_ASSERT_EQUAL_UINT16(1234u, rawOf(kGearId));
    TEST_ASSERT_EQUAL_UINT16(1234u, combus_get_raw_analog(bus, kGearId));
}


void test_zero_row7_layer_check_kept(void) {
    setRaw(AnalogComBusID::RUNLEVEL, 0u);
    TEST_ASSERT_FALSE(combus_link_set_raw_analog(bus, AnalogComBusID::RUNLEVEL, 5u, ChanLayer::BASE));   // a BASE link may not write SYSTEM
    TEST_ASSERT_EQUAL_UINT16(0u, rawOf(AnalogComBusID::RUNLEVEL));
}



// =============================================================================
// THE REMOTE LINK, A COMMAND SOURCE
// The link of the tractor with its remote (combus::peer::kRemoteLink, socket):
//   digital 0: TEST_COUPLER_BTN, the one input of the type (BOARD), received; no analog
//   channel: the remote sends the inputs only, a coupler relays none (R8).
// Declared a command source, it writes no bus: its module (remote_node_source.h)
// writes the snapshot with the identity of the board, through the source manager
// (remote_source.h).  What the remote sends is forged.
// =============================================================================

static constexpr ComDev kRemoteSourceDev = {
    "remote", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kProto, LinkActivation::ALWAYS, nullptr, &combus::peer::kRemoteLink, true
};

static RemoteNodeSource      s_remoteSrc;
static const RemoteSourceDev kRemoteSources[] = { { "remote", remote_node_poll, remote_node_apply, &s_remoteSrc } };
static RemoteSources         s_remoteBase;


/** The remote link as a command source on the loopback, its contract STABLE, the source manager ready. */
static void startRemoteSource(void) {
    resetBus();
    const ComDevMap map = { &kRemoteSourceDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    // No target: what combus_links_init() does for a command source
    combus_link_start(kLinkIdx, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);

    s_remoteSrc  = { kLinkIdx };
    s_remoteBase = {};
    s_remoteBase.devs   = kRemoteSources;
    s_remoteBase.count  = 1u;
    s_remoteBase.inputs = {
        { combus::peer::kRemoteAnalogInputs,  combus::peer::kRemoteAnalogInputCount },
        { combus::peer::kRemoteDigitalInputs, combus::peer::kRemoteDigitalInputCount },
    };

    // On the loopback the tractor hears itself: make it announce the remote side
    CombusHandshakeContext* ctx = &s_runtime.handshake;
    ctx->announced = combus::peer::kRemoteLink.expected;
    for (uint32_t t0 = millis(); !combus_handshake_is_contract_validated(ctx) && (millis() - t0) < 1500u; ) {
        combus_handshake_tx_update(ctx, s_port);
        delay(10u);
        combus_rx_update();
    }
    TEST_ASSERT_TRUE_MESSAGE(combus_handshake_is_contract_validated(ctx), "link not established - check TX<->RX jumper");
}

/** The remote sends one frame, in the wire order of the link; the tractor receives it. */
static void receiveFromRemote(bool couplerBtn, uint8_t seq) {
    static AnalogComBus  a[1];
    static DigitalComBus d[1];
    static ComBus remote = { .analogBus = a, .digitalBus = d };
    d[0].value = couplerBtn;
    remote.analogBusMaxVal = bus.analogBusMaxVal;
    const uint8_t len = combus_frame_encode({ 0u, 1u }, s_buf, &remote, seq, 0u, 1u);
    s_port->write(s_port->ctx, s_buf, len);
    delay(kRxPollMs);
    com_rx_update(bus);
}

/** One cycle of the source manager. */
static void sourcesCycle(void) { remote_sources_update(s_remoteBase, bus); }


/** Row 1: the inputs generated for this board, and the frames of a source stay in the snapshot. */
void test_source_row1_frames_stay_in_the_snapshot(void) {
    TEST_ASSERT_EQUAL_UINT8(0u, combus::peer::kRemoteAnalogInputCount);
    TEST_ASSERT_EQUAL_UINT8(1u, combus::peer::kRemoteDigitalInputCount);
    TEST_ASSERT_TRUE(combus::peer::kRemoteDigitalInputs[0] == DigitalComBusID::TEST_COUPLER_BTN);

    startRemoteSource();
    receiveFromRemote(true, 3u);

    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
    TEST_ASSERT_NOT_NULL(combus_rx_snapshot(kLinkIdx));
    TEST_ASSERT_FALSE_MESSAGE(bus.digitalBus[kCouplerBtn].value, "a command source must not write the bus");
}

/** Row 2: the module drives through the source manager: the input written. */
void test_source_row2_the_module_writes_the_snapshot(void) {
    startRemoteSource();
    receiveFromRemote(true, 4u);
    sourcesCycle();

    TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(s_remoteBase.watch.state));
    TEST_ASSERT_TRUE_MESSAGE(bus.digitalBus[kCouplerBtn].value, "the input (BOARD) must be written by the module");
}

/** Row 3: the loss: the input back to its safe value. */
void test_source_row3_loss_gives_the_safe_values_back(void) {
    startRemoteSource();
    receiveFromRemote(true, 5u);
    sourcesCycle();

    delay(kProto.linkTimeoutMs + 60u);
    com_rx_update(bus);
    sourcesCycle();

    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);
    TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::NONE), static_cast<int>(s_remoteBase.watch.state));
    TEST_ASSERT_FALSE(bus.digitalBus[kCouplerBtn].value);
}

/** Row 4: a lost source never counts in NODE_LINK_FAIL, and the supervisor takes nothing back. */
void test_source_row4_the_supervisor_leaves_a_source_alone(void) {
    startRemoteSource();
    TEST_ASSERT_FALSE_MESSAGE(combus_links_lost(LinkScope::INTER_NODE), "a source never seen must not count");

    receiveFromRemote(false, 6u);
    delay(kProto.linkTimeoutMs + 60u);
    bus.digitalBus[kCouplerBtn].value = true;   // written by the tractor after the loss
    com_rx_update(bus);                         // the supervisor sees the loss

    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTER_NODE));
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerBtn].value);
}

/** Row 5: a command source receives from another node, through its table, always active. */
void test_source_row5_the_check_of_a_source(void) {
    static constexpr ComDev kNoTable = {
        "source_no_table", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ALWAYS, nullptr, nullptr, true
    };
    static constexpr ComDev kBetweenBoards = {
        "source_between_boards", LinkScope::INTRA_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ALWAYS, nullptr, &combus::peer::kRemoteLink, true
    };
    static constexpr ComDev kSendOnly = {
        "source_send_only", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &kProto, LinkActivation::ALWAYS, nullptr, &combus::peer::kRemoteLink, true
    };

    TEST_ASSERT_FALSE(combus_link_check({ &kNoTable,       &s_portCfg, LinkEnd::TX_RX }));
    TEST_ASSERT_FALSE(combus_link_check({ &kBetweenBoards, &s_portCfg, LinkEnd::TX_RX }));
    TEST_ASSERT_FALSE(combus_link_check({ &kSendOnly,      &s_portCfg, LinkEnd::TX }));
    TEST_ASSERT_TRUE(combus_link_check({ &kRemoteSourceDev, &s_portCfg, LinkEnd::TX_RX }));
}



// =============================================================================
// THE REMOTE THAT DOES NOT DRIVE (review 08, finding 5; ComBus directions R8)
// The remote sends the inputs of the type only (here TEST_COUPLER_BTN): a coupler
// relays no command.  While the remote does not drive, its inputs are at their
// safe value, written by the source manager:
//   R1  two sources alive: the input back to its safe value;
//   R2  the remote back, waiting for its inputs at rest: nothing it sends passes
//       before it drives;
//   R3  the remote that drives: its input passes (row 2 above);
//   R4  another source that drives: the remote never overwrites it.
// A second, fake source stands for the PS4 controller: it writes the input of the
// type only (TEST_COUPLER_BTN).
// =============================================================================

struct FakeDriver {
    bool alive = false;
    bool btn   = false;
};

static FakeDriver s_fake;

static bool fakeDriverPoll(ComBus& /*bus*/, void* ctx)  { return static_cast<FakeDriver*>(ctx)->alive; }
static void fakeDriverApply(ComBus& b, void* ctx)       { combus_set_digital(b, DigitalComBusID::TEST_COUPLER_BTN, static_cast<FakeDriver*>(ctx)->btn); }

static const RemoteSourceDev kTwoSources[] = {
    { "remote", remote_node_poll, remote_node_apply, &s_remoteSrc },
    { "fake",   fakeDriverPoll,   fakeDriverApply,   &s_fake },
};

/** The remote and the fake source under the source manager. */
static void startTwoSources(void) {
    startRemoteSource();
    s_fake = {};
    s_remoteBase.devs  = kTwoSources;
    s_remoteBase.count = 2u;
}

static RemoteSourceState sourceState(void) { return s_remoteBase.watch.state; }


/** R1: two sources alive: the input of the remote back to its safe value. */
void test_not_driving_r1_two_sources_give_the_input_back(void) {
    startTwoSources();
    receiveFromRemote(true, 20u);
    sourcesCycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(sourceState()));
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerBtn].value);

    s_fake.alive = true;                                          // the PS4 switched on too
    receiveFromRemote(true, 21u);
    sourcesCycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::SEVERAL), static_cast<int>(sourceState()));
    TEST_ASSERT_FALSE_MESSAGE(bus.digitalBus[kCouplerBtn].value, "the input of the remote kept with two sources alive");
}

/** R2: the remote back, waiting for its inputs at rest: nothing it sends passes. */
void test_not_driving_r2_nothing_passes_during_the_wait(void) {
    static const DigitalComBusID kRest[] = { DigitalComBusID::TEST_COUPLER_BTN };
    startTwoSources();
    s_remoteBase.rest = { { nullptr, 0u }, { kRest, 1u } };

    receiveFromRemote(true, 30u);                                 // the coupler button held
    sourcesCycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::WAITING), static_cast<int>(sourceState()));
    TEST_ASSERT_FALSE_MESSAGE(bus.digitalBus[kCouplerBtn].value, "the input passed during the wait");

    uint8_t seq = 31u;                                            // released: it drives after the hold
    for (uint32_t t0 = millis(); (millis() - t0) < kRemoteRestHoldMs + 100u; ) {
        receiveFromRemote(false, seq++);
        sourcesCycle();
    }
    TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(sourceState()));
    receiveFromRemote(true, seq++);
    sourcesCycle();
    TEST_ASSERT_TRUE(bus.digitalBus[kCouplerBtn].value);
}

/** R4: another source drives, the remote silent: the remote never overwrites the driver. */
void test_not_driving_r4_the_driver_is_never_overwritten(void) {
    startTwoSources();                                            // the remote never sends
    s_fake.alive = true;
    s_fake.btn   = true;
    sourcesCycle();
    sourcesCycle();

    TEST_ASSERT_EQUAL(static_cast<int>(RemoteSourceState::ONE), static_cast<int>(sourceState()));
    TEST_ASSERT_EQUAL_UINT8(1u, s_remoteBase.watch.active);
    TEST_ASSERT_TRUE_MESSAGE(bus.digitalBus[kCouplerBtn].value, "the remote that does not drive overwrote the driver");
}


// =============================================================================
// LINK REFUSED AT INIT (review 08, finding 4)
// A configuration error makes combus_links_init() refuse a link: the link does
// not exist.  The board then acts as if the link never spoke:
//   R1  the main board whose link FROM an extension is refused: at the end of
//       the startup grace, BOARD_LINK_FAIL (SHUTDOWN), until a reboot;
//   R2  a machine whose link FROM another node (not the remote, not a trailer)
//       is refused: NODE_LINK_FAIL at once (no grace between nodes);
//   R3  a refused link this board only SENDS on: nothing raised here, the board
//       in front, which receives nothing, raises its own loss;
//   R4  the link of the remote refused: not counted by the link watch, the
//       source manager never sees the remote alive and raises the loss;
//   R5  a row of the table without its description (nullptr): from where, to
//       where, unknown: both losses raised;
//   R6  the hitch of a trailer whose link is refused: still watched; its fault
//       (CouplingDev::fail) is healthy with no trailer, at fault once a trailer
//       is hitched (no link can ever pair), healthy again once unhitched;
//   R7  a hitch without its CouplingDev: the channel of its fault is unknown,
//       nothing is written, the fault keeps its boot value.
// The protocol below is refused on both ends (txHz 0, linkTimeoutMs 0), with a
// startup grace of 300 ms.
// =============================================================================

static constexpr uint32_t       kRefusedGraceMs = 300u;
static constexpr ComProtocolCfg kRefusedProto   = { 115200u, 0u, 0u, kRefusedGraceMs };

static constexpr uint8_t kRefMax = 4u;
static CombusTxState  s_refTx[kRefMax];
static CombusRxState  s_refRx[kRefMax];
static ComLinkRuntime s_refRuntime[kRefMax];
static ComBusLink     s_refLinks[kRefMax];

/** Init a table whose links are all refused. */
static void initRefused(const ComDevMap* maps, uint8_t count) {
    resetBus();
    const ComLinksStorage storage = { s_refTx, s_refRx, s_refRuntime, s_refLinks };
    TEST_ASSERT_FALSE_MESSAGE(combus_links_init(maps, count, storage, nullptr, &bus), "a refused link reported as up");
}

/** The pools of the other rows, back in place. */
static void putBackThePools(void) {
    combus_tx_register_pool(s_txStates, 1);
    combus_rx_register_pool(s_rxStates, 1);
    combus_link_supervisor_start(&s_runtime, 0u);
}

/** Run the reception and the link watch for `ms`. */
static void runRefused(uint32_t ms) {
    for (uint32_t t0 = millis(); (millis() - t0) < ms; ) { com_rx_update(bus); delay(2u); }
}


/** R1: the main board whose link FROM an extension is refused: BOARD_LINK_FAIL at the end of the grace, for good. */
static void test_refused_r1_extension_silent_by_mistake(void) {
    static constexpr ComDev kFromExtension = {
        "refused_from_extension", LinkScope::INTRA_NODE, LinkType::BIDIRECTIONAL,
        &kRefusedProto, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap maps[] = { { &kFromExtension, &s_portCfg, LinkEnd::TX_RX } };
    initRefused(maps, 1u);

    TEST_ASSERT_FALSE_MESSAGE(combus_links_lost(LinkScope::INTRA_NODE), "lost before the end of the grace");
    runRefused(kRefusedGraceMs + 50u);
    TEST_ASSERT_TRUE_MESSAGE(combus_links_lost(LinkScope::INTRA_NODE), "a refused link from an extension is never lost");
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTER_NODE));

    runRefused(200u);
    TEST_ASSERT_TRUE(combus_links_lost(LinkScope::INTRA_NODE));
    putBackThePools();
}

/** R1, the other way to be refused: the description is sound, but its port does not open. */
static void test_refused_r1_the_port_does_not_open(void) {
    static constexpr ComProtocolCfg kSoundProto = { 115200u, 50u, 200u, kRefusedGraceMs };
    static constexpr ComDev kFromExtension = {
        "refused_port", LinkScope::INTRA_NODE, LinkType::UNIDIRECTIONAL,
        &kSoundProto, LinkActivation::ALWAYS, nullptr
    };
    static const ComPortCfg kNoPort;                                  // type NONE: no port to open
    const ComDevMap maps[] = { { &kFromExtension, &kNoPort, LinkEnd::RX } };
    TEST_ASSERT_TRUE_MESSAGE(combus_link_check(maps[0]), "refused by the check: the test does not reach the port");
    initRefused(maps, 1u);

    runRefused(kRefusedGraceMs + 50u);
    TEST_ASSERT_TRUE_MESSAGE(combus_links_lost(LinkScope::INTRA_NODE), "a link whose port does not open is never lost");
    putBackThePools();
}

/** R2: a machine whose link FROM another node is refused: NODE_LINK_FAIL at once. */
static void test_refused_r2_other_node_silent_by_mistake(void) {
    static constexpr ComDev kFromNode = {
        "refused_from_node", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &kRefusedProto, LinkActivation::ALWAYS, nullptr, &kLink
    };
    const ComDevMap maps[] = { { &kFromNode, &s_portCfg, LinkEnd::RX } };
    initRefused(maps, 1u);

    TEST_ASSERT_TRUE_MESSAGE(combus_links_lost(LinkScope::INTER_NODE), "a refused link from another node is not lost");
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTRA_NODE));
    putBackThePools();
}

/**
 * R10 (ComBus directions): a link between nodes goes through the table of its coupler.  Without one
 * it would shake hands, go ALIVE, leave NODE_LINK_FAIL healthy and write no channel at all.  Refused by
 * the check, so combus_links_init() treats it as any refused link (R1 to R5 above).
 */
static void test_refused_r10_check_a_link_between_nodes_needs_its_table(void) {
    static constexpr ComDev kNoTableInter = {
        "no_table_inter", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ALWAYS, nullptr
    };
    static constexpr ComDev kWithTable = {
        "with_table", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ALWAYS, nullptr, &kLink
    };
    static constexpr ComDev kBetweenBoards = {
        "between_boards", LinkScope::INTRA_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ALWAYS, nullptr
    };

    TEST_ASSERT_FALSE_MESSAGE(combus_link_check({ &kNoTableInter, &s_portCfg, LinkEnd::TX_RX }), "a link between nodes without its table accepted");
    TEST_ASSERT_TRUE_MESSAGE(combus_link_check({ &kWithTable, &s_portCfg, LinkEnd::TX_RX }), "a link between nodes with its table refused");
    TEST_ASSERT_TRUE_MESSAGE(combus_link_check({ &kBetweenBoards, &s_portCfg, LinkEnd::TX_RX }), "a link between boards needs no table");
}

/** R3 and R4: a refused link this board only sends on, and the refused link of the remote: never counted here. */
static void test_refused_r3_r4_send_only_and_remote_not_counted(void) {
    static constexpr ComDev kToExtension = {
        "refused_to_extension", LinkScope::INTRA_NODE, LinkType::UNIDIRECTIONAL,
        &kRefusedProto, LinkActivation::ALWAYS, nullptr
    };
    static constexpr ComDev kRemote = {
        "refused_remote", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &kRefusedProto, LinkActivation::ALWAYS, nullptr, &combus::peer::kRemoteLink, true
    };
    const ComDevMap maps[] = { { &kToExtension, &s_portCfg, LinkEnd::TX }, { &kRemote, &s_portCfg, LinkEnd::TX_RX } };
    initRefused(maps, 2u);

    runRefused(kRefusedGraceMs + 50u);
    TEST_ASSERT_FALSE_MESSAGE(combus_links_lost(LinkScope::INTRA_NODE), "a link this board only sends on counted");
    TEST_ASSERT_FALSE_MESSAGE(combus_links_lost(LinkScope::INTER_NODE), "the link of the remote counted by the link watch");
    putBackThePools();
}

/** R5: a row of the table without its description: both losses. */
static void test_refused_r5_empty_row_raises_both_losses(void) {
    const ComDevMap maps[] = { { nullptr, &s_portCfg, LinkEnd::TX_RX } };
    initRefused(maps, 1u);

    TEST_ASSERT_TRUE(combus_links_lost(LinkScope::INTRA_NODE));
    TEST_ASSERT_TRUE(combus_links_lost(LinkScope::INTER_NODE));
    putBackThePools();
}

/** R6: the hitch of a trailer whose link is refused: healthy with no trailer, at fault once hitched. */
static void test_refused_r6_hitch_healthy_until_a_trailer_is_hitched(void) {
    static constexpr ComDev kToTrailer = {
        "refused_to_trailer", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &kRefusedProto, LinkActivation::ON_COUPLING, &kHitch, &kLink
    };
    const ComDevMap maps[] = { { &kToTrailer, &s_portCfg, LinkEnd::TX_RX } };
    initRefused(maps, 1u);

    bus.digitalBus[kHitchFail].value = true;          // its boot value: fault until written
    bus.digitalBus[kHitched].value   = false;
    runRefused(20u);
    TEST_ASSERT_FALSE_MESSAGE(bus.digitalBus[kHitchFail].value, "no trailer, and the hitch is at fault");

    bus.digitalBus[kHitched].value = true;            // a trailer hitched: no link can ever pair
    runRefused(20u);
    TEST_ASSERT_TRUE_MESSAGE(bus.digitalBus[kHitchFail].value, "a trailer hitched, and the hitch is healthy");

    bus.digitalBus[kHitched].value = false;           // unhitched
    runRefused(20u);
    TEST_ASSERT_FALSE(bus.digitalBus[kHitchFail].value);
    TEST_ASSERT_FALSE_MESSAGE(combus_links_lost(LinkScope::INTER_NODE), "a hitch counted in NODE_LINK_FAIL");
    putBackThePools();
}

/** R7: a hitch without its CouplingDev: nothing written, the fault keeps its boot value. */
static void test_refused_r7_hitch_without_its_description(void) {
    static constexpr ComDev kNoCoupling = {
        "refused_no_coupling", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &kProto, LinkActivation::ON_COUPLING, nullptr, &kLink
    };
    const ComDevMap maps[] = { { &kNoCoupling, &s_portCfg, LinkEnd::TX_RX } };
    initRefused(maps, 1u);

    bus.digitalBus[kHitchFail].value = true;
    bus.digitalBus[kHitched].value   = false;
    runRefused(20u);
    TEST_ASSERT_TRUE_MESSAGE(bus.digitalBus[kHitchFail].value, "a fault written without the CouplingDev");
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTER_NODE));
    putBackThePools();
}

// =============================================================================
// RUNNER
// =============================================================================

void setup() {
    delay(2000u);
    UNITY_BEGIN();

    uart_port_register_pool(s_uartPool, 1);
    s_port = uart_port_init(&Serial2, 115200u, kTxPin, kRxPin, "test_peer_link");
    combus_tx_register_pool(s_txStates, 1);
    combus_rx_register_pool(s_rxStates, 1);

    RUN_TEST(test_row1_generated_descriptor);
    RUN_TEST(test_row2_emission_through_the_table);
    RUN_TEST(test_row3_reception_through_the_table);
    RUN_TEST(test_candidate_back_to_its_default_in_stable_mode);
    RUN_TEST(test_row5_contract_is_the_link_md5);
    RUN_TEST(test_row5b_two_sockets_refuse_each_other);
    RUN_TEST(test_row6_both_or_through_the_table);
    RUN_TEST(test_row7_end_to_end);
    RUN_TEST(test_loss_row1_to_3_received_positions_take_back_their_safe_value);
    RUN_TEST(test_loss_row8_declared_safe_value_given_back);
    RUN_TEST(test_loss_row9_take_back_per_channel);
    RUN_TEST(test_loss_row4_shared_fault_falls_back);
    RUN_TEST(test_loss_row5_reconnection);
    RUN_TEST(test_loss_row6_contract_dropped);
    RUN_TEST(test_loss_row7_late_pass_drops_the_backlog);
    RUN_TEST(test_transport_full_buffer_read_in_blocks);
    RUN_TEST(test_transport_available_counts_the_cache);

    RUN_TEST(test_zero_row1_flag_generated);
    RUN_TEST(test_zero_row2_read_logical);
    RUN_TEST(test_zero_row3_write_logical);
    RUN_TEST(test_zero_row4_write_is_bounded);
    RUN_TEST(test_zero_row5_channel_without_zero_at_unchanged);
    RUN_TEST(test_zero_row6_raw_accessors_never_offset);
    RUN_TEST(test_zero_row7_layer_check_kept);

    RUN_TEST(test_source_row1_frames_stay_in_the_snapshot);
    RUN_TEST(test_source_row2_the_module_writes_the_snapshot);
    RUN_TEST(test_source_row3_loss_gives_the_safe_values_back);
    RUN_TEST(test_source_row4_the_supervisor_leaves_a_source_alone);
    RUN_TEST(test_source_row5_the_check_of_a_source);
    RUN_TEST(test_not_driving_r1_two_sources_give_the_input_back);
    RUN_TEST(test_not_driving_r2_nothing_passes_during_the_wait);
    RUN_TEST(test_not_driving_r4_the_driver_is_never_overwritten);

    RUN_TEST(test_refused_r1_extension_silent_by_mistake);
    RUN_TEST(test_refused_r1_the_port_does_not_open);
    RUN_TEST(test_refused_r2_other_node_silent_by_mistake);
    RUN_TEST(test_refused_r10_check_a_link_between_nodes_needs_its_table);
    RUN_TEST(test_refused_r3_r4_send_only_and_remote_not_counted);
    RUN_TEST(test_refused_r5_empty_row_raises_both_losses);
    RUN_TEST(test_refused_r6_hitch_healthy_until_a_trailer_is_hitched);
    RUN_TEST(test_refused_r7_hitch_without_its_description);

    RUN_TEST(test_coupling_row1_unhitched_link_is_inactive);
    RUN_TEST(test_coupling_row2_unhitched_frame_not_applied);
    RUN_TEST(test_coupling_row3_hitched_within_grace);
    RUN_TEST(test_coupling_row4_hitched_alive_applies);
    RUN_TEST(test_coupling_row5_hitched_mute_after_grace);
    RUN_TEST(test_coupling_row6_unhitch_live_link);
    RUN_TEST(test_coupling_row7_rehitch_new_grace);
    RUN_TEST(test_coupling_row9_on_coupling_needs_its_coupling_dev);
    RUN_TEST(test_link_check_refuses_a_bad_table);

    RUN_TEST(test_cpl_frame_row1_round_trip);
    RUN_TEST(test_cpl_frame_row2_corrupted_is_refused);
    RUN_TEST(test_cpl_frame_across_the_end_of_the_ring);
    RUN_TEST(test_cpl_frame_row3_hitch_age_saturates);
    RUN_TEST(test_cpl_frame_row4_routed_to_the_coupling_module);
    RUN_TEST(test_cpl_frame_row5_handshake_after_it);
    RUN_TEST(test_cpl_frame_row6_live_link_unchanged);
    RUN_TEST(test_cpl_frame_row7_local_addr);

    RUN_TEST(test_pair_row1_five_answers_coupled);
    RUN_TEST(test_pair_row2_four_answers_coupled);
    RUN_TEST(test_pair_row3_three_answers_failed);
    RUN_TEST(test_pair_row4_two_trailers_conflict);
    RUN_TEST(test_pair_row5_old_hitch_ignored);
    RUN_TEST(test_pair_row6_requests_timing);
    RUN_TEST(test_pair_row7_no_self_pairing);
    RUN_TEST(test_pair_row9_off_while_pairing);
    RUN_TEST(test_pair_row10_conflict_then_new_pairing);
    RUN_TEST(test_pair_row11_coupled_ignores_coupling_frames);
    RUN_TEST(test_pair_row12_plug_answers);
    RUN_TEST(test_pair_row13_plug_ignores_old_request);
    RUN_TEST(test_pair_row14_plug_two_sockets);
    RUN_TEST(test_pair_row15_plug_coupled);
    RUN_TEST(test_pair_row16_short_drop_kept);
    RUN_TEST(test_pair_row17_long_drop_detached);
    RUN_TEST(test_pair_row18_retry_succeeds);
    RUN_TEST(test_pair_row19_retries_exhausted);
    RUN_TEST(test_pair_row20_socket_hears_a_socket);
    RUN_TEST(test_pair_row21_socket_ignores_an_old_request);
    RUN_TEST(test_pair_row22_socket_sends_one_request_back);
    RUN_TEST(test_pair_row23_no_identity_never_pairs);
    RUN_TEST(test_pair_row24_saturated_ages_never_agree);
    RUN_TEST(test_pair_row25_age_from_the_first_contact);
    RUN_TEST(test_pair_row26_plug_without_request_fails);

    RUN_TEST(test_chain_row1_press_latches_at_once);
    RUN_TEST(test_chain_row3_remote_loss_keeps_the_command);
    RUN_TEST(test_chain_row5_second_press_uncouples);
    RUN_TEST(test_chain_row6_held_button_toggles_once);
    RUN_TEST(test_chain_row10_no_coupling_without_the_switch);
    RUN_TEST(test_chain_row10b_held_button_couples_on_engagement);
    RUN_TEST(test_chain_row10c_bouncing_switch_never_couples);
    RUN_TEST(test_chain_row11_uncoupling_without_the_switch);

    RUN_TEST(test_tool_row3_detector_settles);
    RUN_TEST(test_tool_row4_bouncing_detector);
    RUN_TEST(test_tool_row5_row6_release);
    RUN_TEST(test_tool_row7_reader_identity);
    RUN_TEST(test_tool_row8_reader_fails_default);
    RUN_TEST(test_tool_row9_active_coupled_output);

    RUN_TEST(test_view_row1_coupled_link_snapshot);
    RUN_TEST(test_view_row2_passive_coupler_snapshot);

    RUN_TEST(test_peer_row1_handed_to_the_transport);
    RUN_TEST(test_peer_row2_cleared_when_detached);
    RUN_TEST(test_peer_row3_no_peer_when_failed);
    RUN_TEST(test_peer_row4_foreign_frames_counted);

    UNITY_END();
}

void loop() {}

// EOF test_peer_link.cpp
