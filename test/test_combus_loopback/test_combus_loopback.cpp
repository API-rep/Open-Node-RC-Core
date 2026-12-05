/******************************************************************************
 * @file test_combus_loopback.cpp
 * @brief ComBus codec + UART loopback test suite.
 *
 * @details Independent test groups:
 *
 *   Group A — codec round-trip (no hardware required):
 *     Fills the generated machine ComBus with random analog/digital data,
 *     encodes it into a binary frame via combus_frame_encode(), then
 *     decodes the result via combus_frame_decode() and asserts field-by-field
 *     equality between the ComBus and the decoded ComBusFrame.  Also checks
 *     that seq == 0 (handshake) is refused and that the flags byte is 0.
 *
 *   Group B — UART loopback (requires TX↔RX wire on Serial2):
 *     Uses combus_tx_update() and combus_rx_update() end-to-end.
 *     Sends N frames with random payloads, then polls combus_rx_snapshot()
 *     and asserts field equality. Also verifies SOF-scan re-sync by injecting
 *     garbage bytes before a valid frame.
 *
 *   Group H — RX write identity by link layer:
 *     Re-initialises the loopback link with a target ComBus and a layer, then
 *     checks which channels the received frame is allowed to write: a BASE
 *     link writes BASE channels only, a SYSTEM link writes BASE and SYSTEM
 *     channels, a BOARD link gets the SYSTEM identity.  Same TX↔RX jumper as
 *     Group B (runs after test_loopback_init).
 *
 *   Group I — links from their description:
 *     combus_link_check() and combus_link_build() turn a ComDevMap (a ComDev
 *     wired on a ComPortCfg) into a ComBusLink: layer from the scope, frame size
 *     from the matching view, TX / RX from the role of the end, and the
 *     refusals. No wiring needed: the port is never opened.
 *
 *   Group J — receiving link health:
 *     A receiving link is lost until its first frame and again after
 *     linkTimeoutMs of silence; com_rx_update() applies the received frames; a
 *     TX-only link never counts as lost.
 *     Same TX↔RX jumper as Group B.
 *
 *   Group K — denied writes are counted:
 *     A write refused by the layer check (a SYSTEM caller on a BOARD channel)
 *     increments combus_denied_writes(); an accepted write does not.
 *
 *   Group L — both_or merge, anti ping-pong:
 *     A frame from a "peer" carrying FAILSAFE = true makes the merged FAILSAFE
 *     true while this board's own value is false; it falls back when the peer
 *     clears or goes silent; the frame this board sends back does not echo the
 *     peer's value; a board that never wrote the channel does not contribute.
 *     Same TX↔RX jumper as Group B.
 *
 *   Group M — link loss by scope:
 *     Rows 1 to 6 of the table validated by the owner: per link, its scope
 *     (between boards -> BOARD_LINK_FAIL, to another node -> NODE_LINK_FAIL),
 *     its state (never seen, alive, lost), the 3 s startup grace of a link
 *     between boards (shortened here), and what com_rx_update() publishes.
 *     Same TX↔RX jumper as Group B.
 *
 *   Group N — link contract, ACK and blocking:
 *     Rows 1 to 12 of the table validated by the owner: a link is UNKNOWN until
 *     a handshake with the same MD5 and major version (a bidirectional end needs
 *     the ACK of its request, a receive-only end the request itself); data
 *     frames are not applied while UNKNOWN; a bidirectional end sends no data
 *     while UNKNOWN; requests go on every 250 ms; 1 s without ACK or a silence drop the
 *     contract; a request is always answered, an ACK never; FAILSAFE no longer
 *     touches the contract (P4 removed).  Peer frames are forged on the wire.
 *     Same TX↔RX jumper as Group B.
 *
 *   Group O — next / legacy mode:
 *     Rows of the table validated by the owner: without candidates, legacy
 *     requests only (without the "ComBus-next" channels); with candidates,
 *     NEXT requests first (burst then 3 retries), a NEXT ACK that does not
 *     match switches to legacy at once; the
 *     mode follows what the peer announces in its NEXT handshakes; periodic
 *     requests and ACK follow the mode; a loss starts again with NEXT; DEV is
 *     only logged.  No machine type has candidates: the tests give the link a
 *     fake next MD5 (enableCandidates()).  Same TX↔RX jumper as Group B.
 *
 *   Group P — receive buffers and frame limits:
 *     The RX buffers of a link are sized to the SYSTEM next set (the largest
 *     that travels), not the full view; a frame whose nAnalog or nDigital
 *     exceeds the set of its link is refused; only the nDigital bits announced
 *     are unpacked (the padding bits of the last byte never reach the buffer);
 *     a shorter frame is accepted.
 *
 *   Group Q — receive filter by direction:
 *     A received frame only writes a channel whose direction for the link
 *     includes Downlink: `flow.betweenNodes` on an inter-node link (BASE
 *     identity), `flow.betweenBoards` on an intra-node link.  The builder writes
 *     both in the
 *     generated arrays (BASE `downlink_pt`: Downlink in the node for a board
 *     not connected to another node).
 *
 *   Group C — view identity:
 *     Validates that the 3 view-specific enums (AnalogComBusID,
 *     AnalogComBusSystemID, AnalogComBusBaseID and their digital
 *     counterparts) reference the SAME runtime object in
 *     AnalogComBusArray[] / DigitalComBusArray[].
 *
 *   Group D — wire-end sizing:
 *     Verifies that combus_frame_encode() sizes the wire payload to the
 *     layer's prefix length (BASE shorter than FULL), with expected sizes
 *     computed from the generated CH_COUNT constants.
 *
 *   Group G — RUNLEVEL round-trip: RUNLEVEL is an ordinary channel of the frame.
 *
 *   Group E — MD5 pointer resolution by layer:
 *     Verifies that combus_link_start() resolves the per-link
 *     expected.stable pointer from link->layer (BASE / SYSTEM / BOARD),
 *     and that combus_handshake_compare() matches correctly when
 *     given the right local MD5 pointer.  Same pattern as Group D —
 *     verify the resolution at init, not the per-frame behaviour.
 *
 *   Group R — a handshake across the end of the receive ring buffer.
 *
 *   The loss of a link is tested by Group M (BOARD_LINK_FAIL, NODE_LINK_FAIL);
 *   their aggregation into FAILSAFE_SOFT belongs to the failsafe chains.
 *
 * @note Runs on the ESP32 board. Group B requires a physical TX↔RX jumper
 *   on the Serial2 pins (GPIO 17 ↔ 16). Run via: pio test -e test_combus_loopback
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>

#include <core/system/combus/protocol/frame/combus_frame.h>
#include <core/system/hw/transport/uart_port.h>
#include <core/system/combus/protocol/combus_tx.h>
#include <core/system/combus/protocol/combus_rx.h>
#include <core/system/combus/combus_defs.h>
#include <core/system/combus/protocol/frame/combus_frame_defs.h>
#include <core/system/combus/combus_access.h>          // combus_set_digital() — generic accessor
#include <core/system/combus/combus_res.h>             // CbusMaxVal — review 02
#include <core/system/combus/protocol/link/combus_link_defs.h> // ComBusLink, combus_link_start() — Group E
#include <core/system/combus/protocol/link/combus_link_setup.h>      // combus_link_check(), combus_link_build() — Group I
#include <core/system/combus/protocol/link/combus_link_supervisor.h> // combus_link_supervisor_start(), combus_link_state() — Group J
#include <core/system/com/com_manager.h>                 // com_rx_update() — Group J
#include <core/system/combus/protocol/handshake/combus_handshake.h> // CombusHandshakeContext — Groups E, N
#include <core/system/combus/protocol/handshake/combus_handshake_rx.h> // combus_handshake_compare() — Group E
#include <core/system/combus/protocol/handshake/combus_handshake_tx.h> // combus_handshake_tx_update() — Groups J, N

// Include combus.h (declares AnalogComBusArray / DigitalComBusArray) AND the
// view-specific ids headers so the runtime identity test can reference
// AnalogComBusID, AnalogComBusSystemID and AnalogComBusBaseID in the same
// translation unit.  combus.h includes combus_ids.h.
#include "combus.h"
#include "combus_system_ids.h"
#include "combus_base_ids.h"


// =============================================================================
// TEST CONFIGURATION
// =============================================================================

static constexpr uint32_t kLoopbackBaud = 115200u;

static constexpr int      kTxPin        = 17;     ///< Serial2 TX — connect to kRxPin
static constexpr int      kRxPin        = 16;     ///< Serial2 RX — connect to kTxPin
static constexpr uint32_t kRxPollMs     = 50u;    ///< poll budget per frame (ms)
static constexpr uint8_t  kMonkeyPasses = 8u;     ///< number of random frames to send


// =============================================================================
// SHARED TEST FIXTURES
// =============================================================================

// The fixtures use the generated machine ComBus (AnalogComBusArray,
// DigitalComBusArray and comBus, from combus_generated/combus.cpp): their
// sizes and channel layers match the real profile, so channel IDs such as
// AnalogComBusID::RUNLEVEL always index inside the arrays.
static constexpr uint8_t kNAnalog  = static_cast<uint8_t>(AnalogComBusID::CH_COUNT);
static constexpr uint8_t kNDigital = static_cast<uint8_t>(DigitalComBusID::CH_COUNT);

static constexpr ComBusFrameCfg kCfg      = { kNAnalog, kNDigital };
static constexpr ComBusFrameCfg kSmallCfg = { 4u, 6u };   ///< clamp test only

// --- ComBus A (source / TX side) ---
static ComBus& txComBus = comBus;

// --- ComBusFrame B (decode / RX side) ---
static uint16_t rxAnalogBuf[kNAnalog]   = {};
static bool     rxDigitalBuf[kNDigital] = {};
static ComBusFrame rxFrame = { .analog = rxAnalogBuf, .digital = rxDigitalBuf };

// --- Encode output buffer ---
static uint8_t encodeBuf[255u];

// --- Per-link state pools (caller-owned, registered once at boot) ---
static UartCtx       s_uartPool[1];
static CombusTxState s_txStates[1];
static CombusRxState s_rxStates[2];   ///< two: group R runs two links
static constexpr uint8_t kLinkIdx = 0u;
static ComPort*          s_port   = nullptr;   ///< loopback transport, shared by Groups B and H


// =============================================================================
// HELPERS
// =============================================================================

/** Expected wire length of a control frame: SOF + header, digital bytes, analog values, CRC. */
static constexpr uint8_t frameLen(uint8_t nAnalog, uint8_t nDigital) {
    return (uint8_t)(CombusFrameHeaderLen + (nDigital + 7u) / 8u + nAnalog * 2u + CombusFrameCrcLen);
}

/** Fill txComBus with deterministic pseudo-random values seeded by `seed`. */
static void fillRandom(uint32_t seed) {
    srand(seed);
    for (uint8_t i = 0u; i < kNAnalog; ++i) {
        txComBus.analogBus[i].value = (uint16_t)(rand() % 1001u);
    }
    for (uint8_t i = 0u; i < kNDigital; ++i) {
        txComBus.digitalBus[i].value = (rand() % 2) == 1;
    }
    // RUNLEVEL is an ordinary channel: write it via the generic analog accessor
    // (RUNLEVEL is a SYSTEM channel, so a SYSTEM caller may write it).
    combus_set_raw_analog(txComBus, AnalogComBusID::RUNLEVEL, (uint16_t)RunLevel::RUNNING);
}

/** Assert that the decoded frame matches txComBus, over the channels the frame carries. */
static void assertFrameMatchesBus(const ComBusFrame* frame, const ComBus* bus) {
    TEST_ASSERT_NOT_NULL(frame);
    // RUNLEVEL travels as a standard combus channel (scope SYSTEM), checked
    // by the channel loop below.
    // A frame carries a prefix of the bus (its wire-end), not always the full bus.
    for (uint8_t i = 0u; i < frame->header.cfg.nAnalog; ++i) {
        TEST_ASSERT_EQUAL_UINT16(bus->analogBus[i].value, frame->analog[i]);
    }
    for (uint8_t i = 0u; i < frame->header.cfg.nDigital; ++i) {
        TEST_ASSERT_EQUAL(bus->digitalBus[i].value, frame->digital[i]);
    }
}


// =============================================================================
// GROUP A — CODEC ROUND-TRIP (no hardware)
// =============================================================================

/** Single encode→decode round-trip with a fixed seed. */
static void test_codec_single_roundtrip(void) {
    fillRandom(0xDEADBEEFul);

    // encode takes analogWireEnd / digitalWireEnd.  Use the full
    // enum set so the codec iterates over every channel.  seq starts at 1:
    // 0 is reserved for the handshake and refused by the encoder.
    uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 1u, kNAnalog, kNDigital);
    TEST_ASSERT_EQUAL_UINT8(frameLen(kNAnalog, kNDigital), len);

    bool ok = combus_frame_decode(kCfg, &rxFrame, encodeBuf, len);
    TEST_ASSERT_TRUE(ok);

    assertFrameMatchesBus(&rxFrame, &txComBus);
}

/** seq == 0 is reserved for the handshake — the encoder must refuse it. */
static void test_codec_seq_zero_refused(void) {
    fillRandom(0x0BADF00Dul);

    uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 0u, kNAnalog, kNDigital);
    TEST_ASSERT_EQUAL_UINT8(0u, len);
}

/** The header flags byte is reserved (no failsafe bit) — it must decode as 0. */
static void test_codec_flags_reserved(void) {
    fillRandom(0x12345678ul);

    uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 1u, kNAnalog, kNDigital);
    TEST_ASSERT_GREATER_THAN_UINT8(0u, len);

    bool ok = combus_frame_decode(kCfg, &rxFrame, encodeBuf, len);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_UINT8(0u, rxFrame.header.flags);
}

/** Corrupt one payload byte — CRC must reject the frame. */
static void test_codec_crc_reject(void) {
    fillRandom(0xCAFEBABEul);

    uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 2u, kNAnalog, kNDigital);
    TEST_ASSERT_GREATER_THAN_UINT8(0u, len);

    encodeBuf[len / 2u] ^= 0xFFu;  // flip bits in the middle of the frame

    bool ok = combus_frame_decode(kCfg, &rxFrame, encodeBuf, len);
    TEST_ASSERT_FALSE(ok);  // CRC must catch the corruption
}

/** CRC-16/CCITT-FALSE: the reference check value of "123456789" is 0x29B1. */
static void test_codec_crc16_check_value(void) {
    const uint8_t data[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };

    TEST_ASSERT_EQUAL_HEX16(0x29B1u, combus_frame_crc16(data, sizeof(data)));
}

/** Every pair of flipped bits is refused, the layout bytes (nAnalog, nDigital) aside:
 *  they change the length, so the CRC is no longer read at the same place. */
static void test_codec_two_bit_errors_refused(void) {
    fillRandom(0x2B172B17ul);

    uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 3u, kNAnalog, kNDigital);
    TEST_ASSERT_GREATER_THAN_UINT8(0u, len);

    static uint8_t bad[255];
    const uint16_t nBits    = (uint16_t)len * 8u;
    uint32_t       pairs    = 0u;
    uint32_t       accepted = 0u;

    for (uint16_t i = 0u; i < nBits; ++i) {
        if (i / 8u == 1u || i / 8u == 2u) { continue; }   // layout bytes

        for (uint16_t j = (uint16_t)(i + 1u); j < nBits; ++j) {
            if (j / 8u == 1u || j / 8u == 2u) { continue; }

            memcpy(bad, encodeBuf, len);
            bad[i / 8u] ^= (uint8_t)(1u << (i % 8u));
            bad[j / 8u] ^= (uint8_t)(1u << (j % 8u));

            pairs++;
            if (combus_frame_decode(kCfg, &rxFrame, bad, len)) { accepted++; }
        }

        if ((i % 64u) == 0u) { yield(); }
    }

    char msg[80];
    snprintf(msg, sizeof(msg), "%lu pairs of flipped bits over %u bytes, %lu accepted",
             (unsigned long)pairs, (unsigned)len, (unsigned long)accepted);
    TEST_MESSAGE(msg);
    TEST_ASSERT_EQUAL_UINT32(0u, accepted);
}

/** Monkey test — N random seeds, each must round-trip cleanly. */
static void test_codec_monkey_roundtrip(void) {
    for (uint8_t pass = 0u; pass < kMonkeyPasses; ++pass) {
        fillRandom((uint32_t)pass * 0x9E3779B9ul);

        uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, (uint8_t)(pass + 1u),
                                          kNAnalog, kNDigital);
        TEST_ASSERT_GREATER_THAN_UINT8(0u, len);

        bool ok = combus_frame_decode(kCfg, &rxFrame, encodeBuf, len);
        TEST_ASSERT_TRUE_MESSAGE(ok, "Monkey round-trip failed");

        assertFrameMatchesBus(&rxFrame, &txComBus);
    }
}


// =============================================================================
// GROUP B — UART LOOPBACK (requires TX↔RX jumper on Serial2)
// =============================================================================

/** Init combus_tx and combus_rx on the same Serial2 port (loopback). */
static void test_loopback_init(void) {
    // The UART port registry must be registered before any uart_port_init().
    uart_port_register_pool(s_uartPool, 1);

    ComPort* port = uart_port_init(&Serial2, kLoopbackBaud, kTxPin, kRxPin, "test_loopback");
    TEST_ASSERT_NOT_NULL(port);
    s_port = port;

    // Register the per-link state pools (caller-owned, registered once at boot).
    combus_tx_register_pool(s_txStates, 1);
    combus_rx_register_pool(s_rxStates, 2);

    // combus_tx_init() takes a ChanLayer parameter.  Use BASE for
    // the loopback test (matches the machine env default): the frames
    // carry the BASE prefix of the bus.
    combus_tx_init(kLinkIdx, port, kCfg, 50u, ChanLayer::BASE);   // 50 Hz TX
    combus_rx_init(kLinkIdx, port, kCfg, rxAnalogBuf, rxDigitalBuf);
}

/** Send one frame, poll RX, assert snapshot matches what was sent. */
static void test_loopback_single_frame(void) {
    fillRandom(0xABCD1234ul);

        // Force TX to fire on next call by resetting via a fresh init would be
        // heavier — instead we just wait one full period (20ms at 50Hz) + margin.
    delay(30u);
    combus_tx_update(&txComBus);
    delay(kRxPollMs);
    combus_rx_update();

    const ComBusFrame* snap = combus_rx_snapshot(kLinkIdx);
    TEST_ASSERT_NOT_NULL_MESSAGE(snap, "No snapshot after loopback — check TX↔RX jumper");
    assertFrameMatchesBus(snap, &txComBus);
}

/** Inject garbage before a valid frame — SOF-scan must re-sync and decode. */
static void test_loopback_resync_after_garbage(void) {
    // Push raw garbage bytes directly into Serial2 TX — they arrive on RX side.
    const uint8_t garbage[] = { 0x00u, 0x55u, 0xFFu, 0x12u, 0x34u };
    Serial2.write(garbage, sizeof(garbage));
    delay(5u);

    fillRandom(0xFEFEFEFEul);
    delay(30u);
    combus_tx_update(&txComBus);
    delay(kRxPollMs);
    combus_rx_update();

    const ComBusFrame* snap = combus_rx_snapshot(kLinkIdx);
    TEST_ASSERT_NOT_NULL_MESSAGE(snap, "No snapshot after re-sync — SOF scan may be broken");
    assertFrameMatchesBus(snap, &txComBus);
}

/** Monkey loopback — N random payloads, each must survive TX→RX intact. */
static void test_loopback_monkey(void) {
    for (uint8_t pass = 0u; pass < kMonkeyPasses; ++pass) {
        fillRandom((uint32_t)pass * 0x1234ABCDul);

        delay(30u);
        combus_tx_update(&txComBus);
        delay(kRxPollMs);
        combus_rx_update();

        const ComBusFrame* snap = combus_rx_snapshot(kLinkIdx);
        TEST_ASSERT_NOT_NULL_MESSAGE(snap, "Monkey loopback: no snapshot");
        assertFrameMatchesBus(snap, &txComBus);
    }
}


// =============================================================================
// GROUP H — RX WRITE IDENTITY BY LINK LAYER
//
// A frame received on a link is applied onto the target ComBus with the layer
// of that link as write identity (combus_rx_init() `layer` parameter):
//   - BASE link   -> writes BASE channels only;
//   - SYSTEM link -> writes BASE and SYSTEM channels.
//
// The target is a copy of the generated channel layout (layers, directions)
// with every value cleared. The TX side always sends the SYSTEM prefix, so the
// frame carries both a BASE channel (THROTTLE_BUS) and a SYSTEM channel
// (RUNLEVEL). Requires the TX↔RX jumper, like Group B.
// =============================================================================

static AnalogComBus  rxTargetAnalog[kNAnalog];
static DigitalComBus rxTargetDigital[kNDigital];
static ComBus        rxTargetBus = {
    .analogBus  = rxTargetAnalog,
    .digitalBus = rxTargetDigital
};

static constexpr uint8_t  kThrottleIdx  = static_cast<uint8_t>(AnalogComBusID::THROTTLE_BUS);   ///< BASE channel
static constexpr uint8_t  kRunLevelIdx  = static_cast<uint8_t>(AnalogComBusID::RUNLEVEL);       ///< SYSTEM channel
static constexpr uint16_t kThrottleVal  = 321u;

/** Clear rxTargetBus: same layout as the generated bus, every value at zero. */
static void resetRxTarget(void) {
    for (uint8_t i = 0u; i < kNAnalog; ++i) {
        rxTargetAnalog[i]       = AnalogComBusArray[i];
        rxTargetAnalog[i].value = 0u;
    }
    for (uint8_t i = 0u; i < kNDigital; ++i) {
        rxTargetDigital[i]              = DigitalComBusArray[i];
        rxTargetDigital[i].value        = false;
        rxTargetDigital[i].bothOr.local   = false;   // both_or state: not inherited from txComBus
        rxTargetDigital[i].bothOr.written = false;
        rxTargetDigital[i].bothOr.remote  = false;
    }
    rxTargetBus.analogBusMaxVal = txComBus.analogBusMaxVal;
}

/** Send one SYSTEM-prefix frame and let an RX link of layer `rxLayer` apply it onto rxTargetBus. */
static void sendAndApply(ChanLayer rxLayer) {
    TEST_ASSERT_NOT_NULL_MESSAGE(s_port, "Run test_loopback_init first");
    resetRxTarget();
        // Group H tests the write identity, not the direction: RUNLEVEL is
        // uplink on this test board (HAS_RUNLEVEL_MANAGER), so make it a
        // received channel here (direction filter, Group Q).
    rxTargetAnalog[kRunLevelIdx].flow.betweenNodes     = Direction::Downlink;
    rxTargetAnalog[kRunLevelIdx].flow.betweenBoards = Direction::Downlink;

    combus_tx_init(kLinkIdx, s_port, kCfg, 50u, ChanLayer::SYSTEM);
    combus_rx_init(kLinkIdx, s_port, kCfg, rxAnalogBuf, rxDigitalBuf, &rxTargetBus, rxLayer);

    fillRandom(0x5EEDC0DEul);
    txComBus.analogBus[kThrottleIdx].value = kThrottleVal;
    combus_set_raw_analog(txComBus, AnalogComBusID::RUNLEVEL, (uint16_t)RunLevel::RUNNING);

    delay(30u);
    combus_tx_update(&txComBus);
    delay(kRxPollMs);
    combus_rx_update();

    TEST_ASSERT_NOT_NULL_MESSAGE(combus_rx_snapshot(kLinkIdx), "No snapshot — check TX↔RX jumper");
    TEST_ASSERT_TRUE_MESSAGE(combus_rx_snapshot(kLinkIdx)->analog[kThrottleIdx] == kThrottleVal,
                             "Frame not received intact — check TX↔RX jumper");
}

/** SYSTEM link: the SYSTEM channel and the BASE channel are both applied. */
static void test_rx_system_link_applies_system_channels(void) {
    sendAndApply(ChanLayer::SYSTEM);

    TEST_ASSERT_EQUAL_UINT16(kThrottleVal, rxTargetBus.analogBus[kThrottleIdx].value);
    TEST_ASSERT_EQUAL_UINT16((uint16_t)RunLevel::RUNNING, rxTargetBus.analogBus[kRunLevelIdx].value);
}

/** BASE link: the BASE channel is applied, the SYSTEM channel is refused. */
static void test_rx_base_link_refuses_system_channels(void) {
    sendAndApply(ChanLayer::BASE);

    TEST_ASSERT_EQUAL_UINT16(kThrottleVal, rxTargetBus.analogBus[kThrottleIdx].value);
    TEST_ASSERT_EQUAL_UINT16(0u, rxTargetBus.analogBus[kRunLevelIdx].value);
}


// =============================================================================
// GROUP C — VIEW IDENTITY
//
// Validates the central invariant of Solution A: the 3 view-specific
// enums (AnalogComBusID, AnalogComBusSystemID, AnalogComBusBaseID and
// their digital counterparts) must reference the SAME runtime object
// in AnalogComBusArray[] / DigitalComBusArray[]. Comparing only the
// numeric values would NOT prove this — two independent arrays
// initialised identically would pass a value-only check. We compare
// POINTERS (TEST_ASSERT_EQUAL_PTR) to prove memory identity.
//
// This is the C++-runtime counterpart of the Python test
// `test_render_ids_header_emits_distinct_per_bus_values`. The Python
// test verifies the generator's output; this C++ test verifies the
// actual compiled code (and would catch any future build-system bug
// that re-mapped the enums independently).
//
// Channel choices (volvo_A60H_bruder / dumper_truck):
//   - BRAKE_BUS (BASE analog, id=0): present in all 3 views.
//   - RUNLEVEL (SYSTEM analog): present in combus + combus_system, absent
//     from combus_base (BASE-only view).
//   - LIGHTS (BASE digital): present in all 3 views.
//   - BRAKING (SYSTEM digital): present in combus + combus_system, absent
//     from combus_base.
//   The inputs of the type (*_STICK, *_BTN) are BOARD under HAS_REMOTE: not
//   generated in this env.
//
// The generated combus_generated/combus.cpp is added to the test env's
// source list via scripts/combus_test_add_generated_source.py (registered
// as `extra_scripts = pre:...` in the test_combus_loopback env section).
// This makes AnalogComBusArray / DigitalComBusArray available at link
// time, enabling the pointer-equality tests below.
// =============================================================================

/** Analog: a BASE channel must be the same object in all 3 views. */
static void test_same_memory_object_analog_base(void) {
    AnalogComBus& via_full   = AnalogComBusArray[static_cast<uint8_t>(AnalogComBusID::BRAKE_BUS)];
    AnalogComBus& via_base = AnalogComBusArray[static_cast<uint8_t>(AnalogComBusBaseID::BRAKE_BUS)];
    AnalogComBus& via_system  = AnalogComBusArray[static_cast<uint8_t>(AnalogComBusSystemID::BRAKE_BUS)];

    // Pointer identity: the 3 views must reference the same object.
    TEST_ASSERT_EQUAL_PTR(&via_full, &via_base);
    TEST_ASSERT_EQUAL_PTR(&via_full, &via_system);

    // Write via one view, read via the others.
    via_full.value = 12345u;
    TEST_ASSERT_EQUAL_UINT16(12345u, via_base.value);
    TEST_ASSERT_EQUAL_UINT16(12345u, via_system.value);

    via_base.value = 6789u;
    TEST_ASSERT_EQUAL_UINT16(6789u, via_full.value);
    TEST_ASSERT_EQUAL_UINT16(6789u, via_system.value);
}

/** Analog: a SYSTEM-only channel must be the same object in combus + combus_system. */
static void test_same_memory_object_analog_system_only(void) {
    AnalogComBus& via_full  = AnalogComBusArray[static_cast<uint8_t>(AnalogComBusID::RUNLEVEL)];
    AnalogComBus& via_system = AnalogComBusArray[static_cast<uint8_t>(AnalogComBusSystemID::RUNLEVEL)];

    // Pointer identity: combus and combus_system must share the object.
    TEST_ASSERT_EQUAL_PTR(&via_full, &via_system);

    // Write via one view, read via the other; RUNLEVEL is given back its value.
    const uint16_t saved = via_full.value;
    via_system.value = 999u;
    TEST_ASSERT_EQUAL_UINT16(999u, via_full.value);
    via_full.value = saved;
}

/** Digital: a BASE channel must be the same object in all 3 views. */
static void test_same_memory_object_digital_base(void) {
    DigitalComBus& via_full   = DigitalComBusArray[static_cast<uint8_t>(DigitalComBusID::LIGHTS)];
    DigitalComBus& via_base = DigitalComBusArray[static_cast<uint8_t>(DigitalComBusBaseID::LIGHTS)];
    DigitalComBus& via_system  = DigitalComBusArray[static_cast<uint8_t>(DigitalComBusSystemID::LIGHTS)];

    TEST_ASSERT_EQUAL_PTR(&via_full, &via_base);
    TEST_ASSERT_EQUAL_PTR(&via_full, &via_system);

    via_full.value = true;
    TEST_ASSERT_TRUE(via_base.value);
    TEST_ASSERT_TRUE(via_system.value);

    via_base.value = false;
    TEST_ASSERT_FALSE(via_full.value);
    TEST_ASSERT_FALSE(via_system.value);
}

/** Digital: a SYSTEM-only channel must be the same object in combus + combus_system. */
static void test_same_memory_object_digital_system_only(void) {
    DigitalComBus& via_full  = DigitalComBusArray[static_cast<uint8_t>(DigitalComBusID::BRAKING)];
    DigitalComBus& via_system = DigitalComBusArray[static_cast<uint8_t>(DigitalComBusSystemID::BRAKING)];

    TEST_ASSERT_EQUAL_PTR(&via_full, &via_system);

    via_system.value = true;
    TEST_ASSERT_TRUE(via_full.value);
    via_full.value = false;
}

/** Prefix alignment: the 3 enums must agree on numeric values for shared channels. */
static void test_id_prefix_alignment_analog(void) {
    // BASE channels: present in all 3 views, must have the same numeric id.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AnalogComBusID::BRAKE_BUS),
                            static_cast<uint8_t>(AnalogComBusBaseID::BRAKE_BUS));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AnalogComBusID::BRAKE_BUS),
                            static_cast<uint8_t>(AnalogComBusSystemID::BRAKE_BUS));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AnalogComBusID::THROTTLE_BUS),
                            static_cast<uint8_t>(AnalogComBusBaseID::THROTTLE_BUS));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AnalogComBusID::THROTTLE_BUS),
                            static_cast<uint8_t>(AnalogComBusSystemID::THROTTLE_BUS));

    // SYSTEM-only channels: present in combus + combus_system, must agree.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AnalogComBusID::RUNLEVEL),
                            static_cast<uint8_t>(AnalogComBusSystemID::RUNLEVEL));
}

/** Prefix alignment: digital counterpart. */
static void test_id_prefix_alignment_digital(void) {
    // BASE channels.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DigitalComBusID::HAZARDS),
                            static_cast<uint8_t>(DigitalComBusBaseID::HAZARDS));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DigitalComBusID::HAZARDS),
                            static_cast<uint8_t>(DigitalComBusSystemID::HAZARDS));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DigitalComBusID::LIGHTS),
                            static_cast<uint8_t>(DigitalComBusBaseID::LIGHTS));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DigitalComBusID::LIGHTS),
                            static_cast<uint8_t>(DigitalComBusSystemID::LIGHTS));

    // SYSTEM-only channels.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DigitalComBusID::BRAKING),
                            static_cast<uint8_t>(DigitalComBusSystemID::BRAKING));
}


// =============================================================================
// GROUP D — WIRE-END SIZING
//
// Verifies that combus_frame_encode() with a smaller analogWireEnd /
// digitalWireEnd produces a SHORTER buffer than with the full enum set:
// the wire payload is sized to the layer's prefix length instead of the
// full enum set.
//
// Expected sizes are computed from the generated CH_COUNT constants of
// each view (frameLen() helper), never hard-coded: they follow the
// profile when channels are added or removed.
// =============================================================================

static constexpr uint8_t kBaseAnalog    = static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT);
static constexpr uint8_t kBaseDigital   = static_cast<uint8_t>(DigitalComBusBaseID::CH_COUNT);
static constexpr uint8_t kSystemAnalog  = static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT);
static constexpr uint8_t kSystemDigital = static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT);

/** Encode with BASE wire-end — buffer must be shorter than FULL. */
static void test_wire_end_base_shorter_than_full(void) {
    fillRandom(0xD1D2D3D4ul);

    uint8_t lenBase = combus_frame_encode(kCfg, encodeBuf, &txComBus, 1u, kBaseAnalog, kBaseDigital);
    TEST_ASSERT_EQUAL_UINT8(frameLen(kBaseAnalog, kBaseDigital), lenBase);

    uint8_t lenFull = combus_frame_encode(kCfg, encodeBuf, &txComBus, 2u, kNAnalog, kNDigital);
    TEST_ASSERT_EQUAL_UINT8(frameLen(kNAnalog, kNDigital), lenFull);

    // The BASE buffer must be SHORTER than the FULL buffer.
    TEST_ASSERT_LESS_THAN_UINT8(lenFull, lenBase);
}

/** Encode with SYSTEM wire-end — buffer sized by the SYSTEM view, never longer than FULL. */
static void test_wire_end_system_sized_by_view(void) {
    fillRandom(0xE1E2E3E4ul);

    uint8_t lenSystem = combus_frame_encode(kCfg, encodeBuf, &txComBus, 3u, kSystemAnalog, kSystemDigital);
    TEST_ASSERT_EQUAL_UINT8(frameLen(kSystemAnalog, kSystemDigital), lenSystem);

    uint8_t lenFull = combus_frame_encode(kCfg, encodeBuf, &txComBus, 4u, kNAnalog, kNDigital);
    TEST_ASSERT_LESS_OR_EQUAL_UINT8(lenFull, lenSystem);
}

/** Encode with wire-end = 0 — buffer must be the minimum (header + CRC). */
static void test_wire_end_zero_is_minimum(void) {
    fillRandom(0xF1F2F3F4ul);

    uint8_t lenZero = combus_frame_encode(kCfg, encodeBuf, &txComBus, 5u, 0u, 0u);

    // Minimum frame: SOF + header, no digital byte, no analog value, CRC.
    TEST_ASSERT_EQUAL_UINT8(frameLen(0u, 0u), lenZero);
}

/** Encode with wire-end > cfg — must clamp to the cfg counts (no overflow). */
static void test_wire_end_clamped_to_cfg(void) {
    fillRandom(0xA1A2A3A4ul);

    uint8_t lenClamped = combus_frame_encode(kSmallCfg, encodeBuf, &txComBus, 6u, 200u, 200u);

    // Clamped to kSmallCfg (4 analog, 6 digital).
    TEST_ASSERT_EQUAL_UINT8(frameLen(kSmallCfg.nAnalog, kSmallCfg.nDigital), lenClamped);
}


// =============================================================================
// GROUP G — RUNLEVEL ROUND-TRIP
//
// Verifies that the RUNLEVEL analog channel survives an encode→decode
// round-trip without any special-cased handling in the codec. The
// codec stays 100% channel-agnostic — RUNLEVEL is just another
// analog channel like THROTTLE_STICK or DUMP_STICK.
// =============================================================================

/** RUNLEVEL round-trip — encode→decode preserves the RUNLEVEL analog value. */
static void test_runlevel_roundtrip_via_channel(void) {
    // Write RUNLEVEL via the generic analog accessor (mainboard pattern).
    bool written = combus_set_raw_analog(txComBus, AnalogComBusID::RUNLEVEL,
                                     (uint16_t)RunLevel::STARTING);
    TEST_ASSERT_TRUE_MESSAGE(written, "RUNLEVEL write denied (layer check)");

    uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 7u, kNAnalog, kNDigital);
    TEST_ASSERT_GREATER_THAN_UINT8(0u, len);

    bool ok = combus_frame_decode(kCfg, &rxFrame, encodeBuf, len);
    TEST_ASSERT_TRUE(ok);

    // The decoded analog[RUNLEVEL] must equal the encoded value.
    TEST_ASSERT_EQUAL_UINT16((uint16_t)RunLevel::STARTING,
                             rxFrame.analog[static_cast<uint8_t>(AnalogComBusID::RUNLEVEL)]);
}


// =============================================================================
// GROUP E — MD5 POINTER RESOLUTION BY LAYER
//
// Verifies that combus_link_start() resolves the per-link
// expected.stable pointer from link->layer (BASE / SYSTEM / BOARD), and
// that combus_handshake_compare() matches correctly when given
// the right local MD5 pointer.  Same pattern as Group D — verify the
// resolution at init, not the per-frame behaviour.
//
// The 3 MD5 arrays are generated by scripts/combus_builder/md5.py
// under <build_dir>/combus_generated/ and exposed via combus::wire:
//   - kCombusComBusMd5       (FULL view, machine node default)
//   - kCombusBaseComBusMd5 (BASE view, RF link)
//   - kCombusSystemComBusMd5  (SYSTEM view, extension board link)
//
// The 3 arrays MUST be distinct (different views hash different
// channel sets).  This is the structural invariant the resolution relies on — if
// two views ever produced the same MD5, the per-layer resolution
// would be a no-op and the test would catch it.
// =============================================================================

/** The 3 MD5 arrays must be distinct (different views hash different inputs). */
static void test_md5_arrays_are_distinct(void) {
    // Pointer identity: the 3 arrays live at different addresses.
    TEST_ASSERT_NOT_EQUAL(
        (const void*)combus::wire::kCombusComBusMd5,
        (const void*)combus::wire::kCombusBaseComBusMd5);
    TEST_ASSERT_NOT_EQUAL(
        (const void*)combus::wire::kCombusComBusMd5,
        (const void*)combus::wire::kCombusSystemComBusMd5);
    TEST_ASSERT_NOT_EQUAL(
        (const void*)combus::wire::kCombusBaseComBusMd5,
        (const void*)combus::wire::kCombusSystemComBusMd5);

    // Content identity: at least one byte must differ between any pair.
    bool baseDiffersFromFull = false;
    bool systemDiffersFromFull  = false;
    bool systemDiffersFromBase = false;
    for (uint8_t i = 0u; i < 16u; ++i) {
        if (combus::wire::kCombusComBusMd5[i]       != combus::wire::kCombusBaseComBusMd5[i]) { baseDiffersFromFull = true; }
        if (combus::wire::kCombusComBusMd5[i]       != combus::wire::kCombusSystemComBusMd5[i])  { systemDiffersFromFull  = true; }
        if (combus::wire::kCombusBaseComBusMd5[i] != combus::wire::kCombusSystemComBusMd5[i])  { systemDiffersFromBase = true; }
    }
    TEST_ASSERT_TRUE_MESSAGE(baseDiffersFromFull,  "BASE MD5 must differ from FULL MD5");
    TEST_ASSERT_TRUE_MESSAGE(systemDiffersFromFull,   "SYSTEM MD5 must differ from FULL MD5");
    TEST_ASSERT_TRUE_MESSAGE(systemDiffersFromBase, "SYSTEM MD5 must differ from BASE MD5");
}

/**
 * Placeholder transport for the MD5 resolution tests.
 *
 * combus_link_start() returns at once on a null `port`, before it resolves
 * the MD5 pointer, so the link needs a non-null transport. It is never called:
 * these links have neither TX nor RX configuration.
 */
static void unusedWrite(void*, const uint8_t*, size_t) {}   // never called: a whole port for combus_link_build()
static int  unusedRead(void*)      { return -1; }
static int  unusedAvailable(void*) { return 0; }
static ComPort s_unusedPort = { nullptr, unusedWrite, unusedRead, unusedAvailable, "test_unused" };

/** combus_link_start() with BASE layer must resolve to kCombusBaseComBusMd5. */
static void test_md5_resolution_base(void) {
    static CombusHandshakeContext ctx = {};
    static ComBusLink link = {};

    link.name        = "test_remote";
    link.port        = &s_unusedPort;  // non-null: combus_link_start() rejects a null transport
    link.txCfg       = std::nullopt;  // skip TX init
    link.rxCfg       = std::nullopt;  // skip RX init
    link.handshakeCtx = &ctx;
    link.layer       = ChanLayer::BASE;

    // The MD5 resolution happens BEFORE the TX/RX init, so the transport
    // is never used — the switch on link->layer runs first.
    combus_link_start(kLinkIdx, &link);

    // Content, not address: the generated MD5 arrays are `static constexpr`, so each
    // translation unit has its own copy at a different address.
    TEST_ASSERT_NOT_NULL(ctx.expected.stable);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(combus::wire::kCombusBaseComBusMd5, ctx.expected.stable, 16u);
}

/** combus_link_start() with SYSTEM layer must resolve to kCombusSystemComBusMd5. */
static void test_md5_resolution_system(void) {
    static CombusHandshakeContext ctx = {};
    static ComBusLink link = {};

    link.name        = "test_local";
    link.port        = &s_unusedPort;
    link.txCfg       = std::nullopt;
    link.rxCfg       = std::nullopt;
    link.handshakeCtx = &ctx;
    link.layer       = ChanLayer::SYSTEM;

    combus_link_start(kLinkIdx, &link);

    TEST_ASSERT_NOT_NULL(ctx.expected.stable);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(combus::wire::kCombusSystemComBusMd5, ctx.expected.stable, 16u);
}

// =============================================================================
// GROUP I — LINKS FROM THEIR DESCRIPTION
//
// combus_link_build() fills a ComBusLink from a ComDevMap without opening any
// port, so these tests need no wiring. s_unusedPort (Group E) stands for the
// transport that combus_links_init() would have opened.
// =============================================================================

static constexpr ComProtocolCfg kTestProtocol = { 115200u, 50u, 250u };

static constexpr ComDev kTestDevUni = {
    "test_uni", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
    &kTestProtocol, LinkActivation::ALWAYS, nullptr
};
static constexpr ComDev kTestDevBi = {
    "test_bi", LinkScope::INTRA_NODE, LinkType::BIDIRECTIONAL,
    &kTestProtocol, LinkActivation::ALWAYS, nullptr
};

static const ComPortCfg s_testPort = ComPortCfg::makeUart("test", { 2, kTxPin, kRxPin, 115200u });

static ComLinkRuntime s_testRuntime;

/** One-way INTER_NODE link wired TX: BASE layer, BASE frame size, TX only. */
static void test_link_build_inter_node_tx(void) {
    const ComDevMap map = { &kTestDevUni, &s_testPort, LinkEnd::TX };
    ComBusLink link{};

    TEST_ASSERT_TRUE(combus_link_build(map, &s_unusedPort, s_testRuntime, link));

    TEST_ASSERT_TRUE(link.layer == ChanLayer::BASE);
    TEST_ASSERT_TRUE(link.port == &s_unusedPort);
    TEST_ASSERT_TRUE(link.handshakeCtx == &s_testRuntime.handshake);
    TEST_ASSERT_EQUAL_STRING("test_uni", link.name);
    TEST_ASSERT_TRUE(link.txCfg.has_value());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT),  link.txCfg->nAnalog);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DigitalComBusBaseID::CH_COUNT), link.txCfg->nDigital);
    TEST_ASSERT_EQUAL_UINT32(50u, link.txHz);
    TEST_ASSERT_FALSE(link.rxCfg.has_value());
}

/** One-way link wired RX: RX only, with the runtime buffers. */
static void test_link_build_rx_only(void) {
    const ComDevMap map = { &kTestDevUni, &s_testPort, LinkEnd::RX };
    ComBusLink link{};

    TEST_ASSERT_TRUE(combus_link_build(map, &s_unusedPort, s_testRuntime, link));

    TEST_ASSERT_FALSE(link.txCfg.has_value());
    TEST_ASSERT_TRUE(link.rxCfg.has_value());
    TEST_ASSERT_TRUE(link.analogBuf  == s_testRuntime.analogRx);
    TEST_ASSERT_TRUE(link.digitalBuf == s_testRuntime.digitalRx);
}

/** Two-way INTRA_NODE link wired TX_RX: SYSTEM layer, SYSTEM frame size, TX and RX. */
static void test_link_build_intra_node_tx_rx(void) {
    const ComDevMap map = { &kTestDevBi, &s_testPort, LinkEnd::TX_RX };
    ComBusLink link{};

    TEST_ASSERT_TRUE(combus_link_build(map, &s_unusedPort, s_testRuntime, link));

    TEST_ASSERT_TRUE(link.layer == ChanLayer::SYSTEM);
    TEST_ASSERT_TRUE(link.txCfg.has_value());
    TEST_ASSERT_TRUE(link.rxCfg.has_value());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT),  link.txCfg->nAnalog);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT), link.rxCfg->nDigital);
}

/** The scope-to-layer conversion is the single bridge to ChanLayer. */
static void test_link_scope_layer(void) {
    TEST_ASSERT_TRUE(linkScopeLayer(LinkScope::INTER_NODE) == ChanLayer::BASE);
    TEST_ASSERT_TRUE(linkScopeLayer(LinkScope::INTRA_NODE) == ChanLayer::SYSTEM);
}

/** Wirings that must be refused, and a descriptor left untouched on refusal. */
static void test_link_build_refuses_bad_wiring(void) {
    ComBusLink link{};
    link.name = "untouched";

    // Bidirectional link not wired TX_RX.
    const ComDevMap biOnTx = { &kTestDevBi, &s_testPort, LinkEnd::TX };
    TEST_ASSERT_FALSE(combus_link_check(biOnTx));

    // Unidirectional link wired TX_RX.
    const ComDevMap uniOnTxRx = { &kTestDevUni, &s_testPort, LinkEnd::TX_RX };
    TEST_ASSERT_FALSE(combus_link_check(uniOnTxRx));

    // Activation other than ALWAYS (not supported yet).
    static constexpr ComDev coupled = {
        "test_coupled", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &kTestProtocol, LinkActivation::ON_COUPLING, nullptr
    };
    const ComDevMap onCoupling = { &coupled, &s_testPort, LinkEnd::TX };
    TEST_ASSERT_FALSE(combus_link_check(onCoupling));

    // Line rate above the port ceiling.
    static constexpr ComProtocolCfg tooFast = { 921600u, 50u, 250u };
    static constexpr ComDev fast = {
        "test_fast", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &tooFast, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap overRate = { &fast, &s_testPort, LinkEnd::TX };
    TEST_ASSERT_FALSE(combus_link_check(overRate));

    // Transmitting end without a transmit rate.
    static constexpr ComProtocolCfg noHz = { 115200u, 0u, 250u };
    static constexpr ComDev silent = {
        "test_silent", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &noHz, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap noTxHz = { &silent, &s_testPort, LinkEnd::TX };
    TEST_ASSERT_FALSE(combus_link_check(noTxHz));

    // Transmit rate whose period in ms would be 0: the link would stay silent.  1000 Hz is the limit.
    // A fast line (never opened), so that the load of the line does not refuse first.
    static const ComPortCfg fastPort = ComPortCfg::makeUart("test_fast", { 2, kTxPin, kRxPin, 5000000u });
    static constexpr ComProtocolCfg hz1000 = { 5000000u, 1000u, 250u };
    static constexpr ComDev fastestDev = {
        "test_1000hz", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &hz1000, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap atLimit = { &fastestDev, &fastPort, LinkEnd::TX };
    TEST_ASSERT_TRUE(combus_link_check(atLimit));

    static constexpr ComProtocolCfg hz1001 = { 5000000u, 1001u, 250u };
    static constexpr ComDev tooFastDev = {
        "test_1001hz", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &hz1001, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap overHz = { &tooFastDev, &fastPort, LinkEnd::TX };
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check(overHz), "a rate above 1000 Hz leaves the link silent");

    // Receiving end without a link timeout.
    static constexpr ComProtocolCfg noTimeout = { 115200u, 50u, 0u };
    static constexpr ComDev deaf = {
        "test_deaf", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &noTimeout, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap noLinkTimeout = { &deaf, &s_testPort, LinkEnd::RX };
    TEST_ASSERT_FALSE(combus_link_check(noLinkTimeout));

    // Null transport: combus_link_build() refuses and does not write the descriptor.
    const ComDevMap fine = { &kTestDevUni, &s_testPort, LinkEnd::TX };
    TEST_ASSERT_FALSE(combus_link_build(fine, nullptr, s_testRuntime, link));
    TEST_ASSERT_EQUAL_STRING("untouched", link.name);
}

/** Load of the line: accepted below the margin, accepted with a warning up to 100 %, refused above. */
static void test_link_load_warned_then_refused(void) {
    static ComProtocolCfg proto = { 115200u, 50u, 250u };
    static const ComDev dev = {
        "test_load", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &proto, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap tx = { &dev, &s_testPort, LinkEnd::TX };
    const ComDevMap rx = { &dev, &s_testPort, LinkEnd::RX };

    proto.txHz = 50u;
    const uint32_t at50 = combus_link_load_pct(tx);
    TEST_ASSERT_GREATER_THAN_UINT32(0u, at50);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(kCombusLinkLoadWarnPct, at50);
    TEST_ASSERT_TRUE(combus_link_check(tx));
    TEST_ASSERT_EQUAL_UINT32(0u, combus_link_load_pct(rx));             // a receiving end sends no frame

    // Raise the rate until the margin is passed: still accepted up to 100 %
    while (combus_link_load_pct(tx) <= kCombusLinkLoadWarnPct) { proto.txHz++; }
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(kCombusLinkLoadMaxPct, combus_link_load_pct(tx));
    TEST_ASSERT_TRUE_MESSAGE(combus_link_check(tx), "refused below 100 %");

    // Above 100 %: refused
    while (combus_link_load_pct(tx) <= kCombusLinkLoadMaxPct) { proto.txHz++; }
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check(tx), "a line loaded above 100 % accepted");

    char msg[64];
    snprintf(msg, sizeof(msg), "50 Hz: %lu %%, refused from %u Hz", (unsigned long)at50, (unsigned)proto.txHz);
    TEST_MESSAGE(msg);
    proto.txHz = 50u;
}

/** Timeout of a receiving end against the period: refused up to one period, warned below three. */
static void test_link_timeout_against_period(void) {
    static ComProtocolCfg proto = { 115200u, 50u, 250u };
    static const ComDev dev = {
        "test_timeout", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &proto, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap rx = { &dev, &s_testPort, LinkEnd::RX };
    const ComDevMap tx = { &dev, &s_testPort, LinkEnd::TX };

    proto.txHz = 50u; proto.linkTimeoutMs = 20u;                         // period 20 ms
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check(rx), "timeout equal to the period accepted");
    proto.linkTimeoutMs = 15u;
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check(rx), "timeout below the period accepted");
    TEST_ASSERT_TRUE_MESSAGE(combus_link_check(tx), "a sending end has no timeout to check");
    proto.linkTimeoutMs = 21u;
    TEST_ASSERT_TRUE_MESSAGE(combus_link_check(rx), "timeout above the period refused (warned only)");
    proto.linkTimeoutMs = 60u;
    TEST_ASSERT_TRUE(combus_link_check(rx));

    proto.txHz = 3u; proto.linkTimeoutMs = 250u;                         // the bench case: period 333 ms
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check(rx), "3 Hz with a 250 ms timeout accepted");

    proto.txHz = 50u; proto.linkTimeoutMs = 250u;
}

/** The load at the rate really sent (review F07): 600 Hz leaves every 1 ms, as 1000 Hz does. */
static void test_link_load_at_the_rate_sent(void) {
    static ComProtocolCfg proto = { 115200u, 600u, 250u };
    static const ComDev dev = {
        "test_load600", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &proto, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap tx = { &dev, &s_testPort, LinkEnd::TX };

    const uint32_t at600 = combus_link_load_pct(tx);
    proto.txHz = 1000u;
    const uint32_t at1000 = combus_link_load_pct(tx);
    proto.txHz = 600u;
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(at1000, at600, "the load counts the rate declared, not the one sent");
}

/** 333 Hz leaves every 3 ms, 333.3 frames per second: the load is never below the real one (F07, review 03). */
static void test_link_load_never_below_the_real_one(void) {
    static const uint8_t md5[16] = {};
    static ComProtocolCfg proto = { 115200u, 333u, 250u };
    static constexpr ComPeerLink empty = {                          // no channel: the frame is its header and CRC
        "test", ComLinkRole::SOCKET, { md5, md5 }, { md5, md5 }, { 0u, 0u, nullptr, nullptr }, { 0u, 0u, nullptr, nullptr }
    };
    static const ComDev dev = {
        "test_load333", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
        &proto, LinkActivation::ALWAYS, nullptr, &empty
    };
    const ComDevMap tx = { &dev, &s_testPort, LinkEnd::TX_RX };

    const double frameLen = CombusFrameHeaderLen + CombusFrameCrcLen;
    const double hsPerSec = 2.0 * CombusFrameHandshakeMinLen * 1000.0 / kCombusHandshakePeriodMs;
    const double realPct  = (frameLen * 1000.0 / 3.0 + hsPerSec) * 10.0 * 100.0 / proto.rate;

    const uint32_t load = combus_link_load_pct(tx);
    char msg[64];
    snprintf(msg, sizeof(msg), "load %lu %% below the real %.2f %%", (unsigned long)load, realPct);
    TEST_ASSERT_TRUE_MESSAGE((double)load >= realPct, msg);
}

/** A zero line rate is refused (review F08): the load would read 0 %, and the port would open at 0 baud. */
static void test_link_zero_rate_refused(void) {
    static constexpr ComProtocolCfg zeroRate = { 0u, 50u, 250u };
    static constexpr ComDev mute = {
        "test_zero_rate", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &zeroRate, LinkActivation::ALWAYS, nullptr
    };
    const ComDevMap tx = { &mute, &s_testPort, LinkEnd::TX };
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check(tx), "a zero line rate accepted");
}

/** A table with a pointer missing is refused at the check (review F09), not met at the start. */
static void test_link_table_with_a_pointer_missing_refused(void) {
    static const uint8_t  md5[16] = {};
    static const uint8_t  ids[1]  = { 0u };
    static const bool     rx[1]   = { true };
    static constexpr ComProtocolCfg proto = { 115200u, 50u, 250u };

    static constexpr ComPeerLink whole = {
        "test", ComLinkRole::SOCKET, { md5, md5 }, { md5, md5 }, { 1u, 1u, ids, rx }, { 0u, 0u, nullptr, nullptr }
    };
    static constexpr ComPeerLink noNext = {
        "test", ComLinkRole::SOCKET, { md5, md5 }, { md5, nullptr }, { 1u, 1u, ids, rx }, { 0u, 0u, nullptr, nullptr }
    };
    static constexpr ComPeerLink noIds = {
        "test", ComLinkRole::SOCKET, { md5, md5 }, { md5, md5 }, { 1u, 1u, nullptr, rx }, { 0u, 0u, nullptr, nullptr }
    };
    static constexpr ComDev wholeDev  = { "test_whole",   LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL, &proto, LinkActivation::ALWAYS, nullptr, &whole };
    static constexpr ComDev noNextDev = { "test_no_next", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL, &proto, LinkActivation::ALWAYS, nullptr, &noNext };
    static constexpr ComDev noIdsDev  = { "test_no_ids",  LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL, &proto, LinkActivation::ALWAYS, nullptr, &noIds };

    TEST_ASSERT_TRUE_MESSAGE(combus_link_check({ &wholeDev, &s_testPort, LinkEnd::TX_RX }), "a whole table refused: the test cannot bite");
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check({ &noNextDev, &s_testPort, LinkEnd::TX_RX }), "a table without its next MD5 accepted");
    TEST_ASSERT_FALSE_MESSAGE(combus_link_check({ &noIdsDev, &s_testPort, LinkEnd::TX_RX }), "a table without its channel IDs accepted");
}


// =============================================================================
// GROUP J — RECEIVING LINK HEALTH
//
// A TX↔RX link is built from its description on the loopback port, with
// rxTargetBus (Group H) as the node ComBus. The link is lost until its first
// frame and after linkTimeoutMs of silence. Requires the TX↔RX jumper.
// =============================================================================

static constexpr ComProtocolCfg kHealthProtocol = { 115200u, 50u, 100u, 200u };   ///< lost after 100 ms of silence, 200 ms startup grace

static constexpr ComDev kHealthDev = {
    "test_health", LinkScope::INTRA_NODE, LinkType::BIDIRECTIONAL,
    &kHealthProtocol, LinkActivation::ALWAYS, nullptr
};

static ComLinkRuntime s_healthRuntime;
static ComBusLink     s_healthLink;

/** A link that receives and is not alive: a link that only transmits cannot be lost. */
static bool healthLinkLost(void) {
    ComLinkView view;
    TEST_ASSERT_TRUE(combus_links_view(0u, view));
    return view.receives && view.state != ComLinkState::ALIVE;
}

/** Build the health link on the loopback port, apply its frames to rxTargetBus and put it under watch. */
static void startHealthLink(LinkEnd end, const ComDev& dev) {
    TEST_ASSERT_NOT_NULL_MESSAGE(s_port, "Run test_loopback_init first");
    resetRxTarget();

    const ComDevMap map = { &dev, &s_testPort, end };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_healthRuntime, s_healthLink));
    if (s_healthLink.rxCfg.has_value()) { s_healthLink.target = &rxTargetBus; }

    combus_link_start(kLinkIdx, &s_healthLink);
    combus_link_supervisor_start(&s_healthRuntime, 1u);
}

/** Run the handshake on the loopback until the contract is STABLE (request, then its ACK). */
static void ensureStable(void) {
    CombusHandshakeContext* ctx = &s_healthRuntime.handshake;
    const uint32_t t0 = millis();
    while (!combus_handshake_is_contract_validated(ctx) && (millis() - t0) < 1500u) {
        combus_handshake_tx_update(ctx, s_port);
        delay(10u);
        combus_rx_update();
    }
    TEST_ASSERT_TRUE_MESSAGE(combus_handshake_is_contract_validated(ctx), "link not established — check TX↔RX jumper");
}

/** Establish the link if needed, send one frame from txComBus and let com_rx_update() receive it. */
static void sendOneFrameAndReceive(void) {
    ensureStable();
    fillRandom(0x4EA17Bul);
    delay(30u);
    combus_tx_update(&txComBus);
    delay(kRxPollMs);
    com_rx_update(rxTargetBus);
}

/** Nothing received yet: the link is lost (failsafe by default). */
static void test_link_health_lost_until_first_frame(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    com_rx_update(rxTargetBus);

    TEST_ASSERT_TRUE(healthLinkLost());
}

/** A frame arrives: the link is alive and its channels are applied. */
static void test_link_health_alive_after_frame(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    sendOneFrameAndReceive();

    TEST_ASSERT_FALSE(healthLinkLost());
    TEST_ASSERT_EQUAL_UINT16(txComBus.analogBus[kThrottleIdx].value, rxTargetBus.analogBus[kThrottleIdx].value);
}

/** The peer goes silent for longer than linkTimeoutMs: the link is lost again. */
static void test_link_health_lost_after_silence(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    sendOneFrameAndReceive();
    TEST_ASSERT_FALSE(healthLinkLost());

    delay(kHealthProtocol.linkTimeoutMs + 60u);
    com_rx_update(rxTargetBus);

    TEST_ASSERT_TRUE(healthLinkLost());
}

/** A TX-only link cannot know its peer: it never counts as lost. */
static void test_link_health_ignores_tx_only_link(void) {
    startHealthLink(LinkEnd::TX, kTestDevUni);

    com_rx_update(rxTargetBus);

    TEST_ASSERT_FALSE(healthLinkLost());

    combus_link_supervisor_start(nullptr, 0u);
}


// =============================================================================
// GROUP K — DENIED WRITES ARE COUNTED
//
// NODE_LINK_FAIL is a BOARD-scope channel: a SYSTEM caller is refused. This is
// the mistake that kept FAILSAFE_SOFT stuck on the Volvo; the count makes
// it visible (it is also shown on the dashboard).
// =============================================================================

/** A refused write is counted each time, an accepted one is not. */
static void test_denied_write_is_counted(void) {
    const uint32_t before = combus_denied_writes();

    TEST_ASSERT_FALSE(combus_link_set_digital(txComBus, DigitalComBusID::NODE_LINK_FAIL, true, ChanLayer::SYSTEM));
    TEST_ASSERT_FALSE(combus_link_set_digital(txComBus, DigitalComBusID::NODE_LINK_FAIL, true, ChanLayer::SYSTEM));
    TEST_ASSERT_EQUAL_UINT32(before + 2u, combus_denied_writes());

    TEST_ASSERT_TRUE(combus_set_digital(txComBus, DigitalComBusID::NODE_LINK_FAIL, false));
    TEST_ASSERT_EQUAL_UINT32(before + 2u, combus_denied_writes());
}


// =============================================================================
// GROUP L — BOTH_OR MERGE, ANTI PING-PONG
//
// The health link of Group J (TX↔RX on the loopback port, frames applied to
// rxTargetBus) receives frames built from peerBus, as a remote board would send
// them. FAILSAFE is a both_or channel: value = this board's value OR the live
// links, a frame never overwrites it, and what is sent on a link never echoes
// what that link sent (see src/core/system/failsafe/failsafe_module.md#shared-across-the-node).
// =============================================================================

static AnalogComBus  peerAnalog[kNAnalog];
static DigitalComBus peerDigital[kNDigital];
static ComBus        peerBus = {
    .analogBus  = peerAnalog,
    .digitalBus = peerDigital
};

static constexpr uint8_t kFailsafeIdx = static_cast<uint8_t>(DigitalComBusID::FAILSAFE_HARD);

/** Write on the wire one frame as a remote peer would send it, with FAILSAFE as given. */
static void sendPeerFrame(bool failsafe) {
    for (uint8_t i = 0u; i < kNAnalog; ++i)  { peerAnalog[i]  = AnalogComBusArray[i]; }
    for (uint8_t i = 0u; i < kNDigital; ++i) { peerDigital[i] = DigitalComBusArray[i]; peerDigital[i].value = false; }
    peerBus.analogBusMaxVal         = txComBus.analogBusMaxVal;
    peerDigital[kFailsafeIdx].value = failsafe;

    const ComBusFrameCfg sysCfg = {
        static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT),
        static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT)
    };
    static uint8_t seq = 0u;
    seq = (seq == 255u) ? 1u : (uint8_t)(seq + 1u);

    uint8_t buf[CombusRxBufSize];
    const uint8_t len = combus_frame_encode(sysCfg, buf, &peerBus, seq, sysCfg.nAnalog, sysCfg.nDigital);
    TEST_ASSERT_TRUE_MESSAGE(len > 0u, "peer frame not encoded");

    s_port->write(s_port->ctx, buf, len);
    delay(kRxPollMs);
}

static bool failsafeOnBus(void) {
    return rxTargetBus.digitalBus[kFailsafeIdx].value;
}

/** A peer in fault makes the merged value true while this board's own value is false. */
static void test_both_or_merges_peer_value(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    ensureStable();
    combus_set_digital(rxTargetBus, DigitalComBusID::FAILSAFE_HARD, false);   // this board: no fault

    sendPeerFrame(true);
    com_rx_update(rxTargetBus);

    TEST_ASSERT_TRUE(failsafeOnBus());
    TEST_ASSERT_FALSE(rxTargetBus.digitalBus[kFailsafeIdx].bothOr.local);   // the local value is kept apart
}

/** The peer clears its fault: the merged value falls back to false. */
static void test_both_or_falls_back_when_peer_clears(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    ensureStable();
    combus_set_digital(rxTargetBus, DigitalComBusID::FAILSAFE_HARD, false);

    sendPeerFrame(true);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_TRUE(failsafeOnBus());

    sendPeerFrame(false);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_FALSE(failsafeOnBus());
}

/** The peer goes silent: its last value is stale and no longer counts. */
static void test_both_or_ignores_silent_peer(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    ensureStable();
    combus_set_digital(rxTargetBus, DigitalComBusID::FAILSAFE_HARD, false);

    sendPeerFrame(true);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_TRUE(failsafeOnBus());

    delay(kHealthProtocol.linkTimeoutMs + 60u);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_FALSE(failsafeOnBus());
}

/** The frame sent back on the link does not echo the peer's value (anti ping-pong). */
static void test_both_or_sends_no_echo(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    ensureStable();
    combus_set_digital(rxTargetBus, DigitalComBusID::FAILSAFE_HARD, false);

    sendPeerFrame(true);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_TRUE(failsafeOnBus());                  // merged: true

    delay(30u);
    combus_tx_update(&rxTargetBus);                     // loops back on the same link
    delay(kRxPollMs);
    combus_rx_update();

    const ComBusFrame* snap = combus_rx_snapshot(kLinkIdx);
    TEST_ASSERT_NOT_NULL(snap);
    TEST_ASSERT_FALSE_MESSAGE(snap->digital[kFailsafeIdx], "the peer's FAILSAFE was echoed back to it");
}

/** A board that never wrote the channel does not contribute its default value. */
static void test_both_or_board_never_writing_does_not_contribute(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

        // A diffused copy never written by this board: still at its default value, high (fault)
    rxTargetBus.digitalBus[kFailsafeIdx].value = true;
    TEST_ASSERT_FALSE(rxTargetBus.digitalBus[kFailsafeIdx].bothOr.written);

    com_rx_update(rxTargetBus);                       // no peer frame, never written locally

    TEST_ASSERT_FALSE(failsafeOnBus());

    combus_link_supervisor_start(nullptr, 0u);
}


// =============================================================================
// GROUP M — LINK LOSS BY SCOPE
//
// Table validated by the owner: onLoss is removed; each receiving
// link reports its loss according to its scope.  A link between the boards of
// the node feeds BOARD_LINK_FAIL (lost, or never seen once its startup grace
// has elapsed); a link to another node feeds NODE_LINK_FAIL (not alive, never
// seen included, no grace).  The severity is decided by the failsafe chain that
// reads the contributor.  The link is built on the loopback port (Group J
// helpers); its startup grace is 200 ms and its timeout 100 ms
// (kHealthProtocol) instead of 3 s and 250 ms.
// =============================================================================

static constexpr ComDev kInterDev = {             ///< link to another node
    "test_inter", LinkScope::INTER_NODE, LinkType::BIDIRECTIONAL,
    &kHealthProtocol, LinkActivation::ALWAYS, nullptr
};

static bool nodeLinkFailOnBus(void) {
    return rxTargetBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::NODE_LINK_FAIL)].value;
}

static bool boardLinkFailOnBus(void) {
    return rxTargetBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::BOARD_LINK_FAIL)].value;
}

/** Row 1: link between boards, no frame yet, within the grace: no effect. */
static void test_loss_row1_board_link_in_grace(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    com_rx_update(rxTargetBus);

    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::NEVER_SEEN);
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTRA_NODE));
    TEST_ASSERT_FALSE(boardLinkFailOnBus());
}

/** Row 2: link between boards, still no frame after the grace: BOARD_LINK_FAIL. */
static void test_loss_row2_board_link_never_seen_after_grace(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    delay(kHealthProtocol.startupGraceMs + 60u);
    com_rx_update(rxTargetBus);

    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::NEVER_SEEN);
    TEST_ASSERT_TRUE(combus_links_lost(LinkScope::INTRA_NODE));
    TEST_ASSERT_TRUE(boardLinkFailOnBus());
    TEST_ASSERT_FALSE(nodeLinkFailOnBus());
}

/** Row 3: link between boards alive, then silent, then back. */
static void test_loss_row3_board_link_alive_lost_back(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    sendOneFrameAndReceive();
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTRA_NODE));
    TEST_ASSERT_FALSE(boardLinkFailOnBus());

    delay(kHealthProtocol.linkTimeoutMs + 60u);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);
    TEST_ASSERT_TRUE(combus_links_lost(LinkScope::INTRA_NODE));
    TEST_ASSERT_TRUE(boardLinkFailOnBus());

    sendOneFrameAndReceive();
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTRA_NODE));
    TEST_ASSERT_FALSE(boardLinkFailOnBus());
}

/**
 * Row 3b: a link between boards has no table: lost, the channels it brings still get back
 * their declared safe value, like those of a link with a table (review F01).
 */
static void test_loss_row3b_board_link_takes_back_its_safe_values(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    sendOneFrameAndReceive();
    const uint16_t safe = rxTargetBus.analogBus[kThrottleIdx].safe;
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
    TEST_ASSERT_EQUAL_UINT16(txComBus.analogBus[kThrottleIdx].value, rxTargetBus.analogBus[kThrottleIdx].value);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(safe, rxTargetBus.analogBus[kThrottleIdx].value, "the value received is the safe one: the test cannot bite");

    delay(kHealthProtocol.linkTimeoutMs + 60u);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(safe, rxTargetBus.analogBus[kThrottleIdx].value, "a lost link between boards keeps the value it brought");
}

/** Row 4: link to another node, no frame yet: NODE_LINK_FAIL at once (no grace), never BOARD_LINK_FAIL. */
static void test_loss_row4_node_link_never_seen(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    com_rx_update(rxTargetBus);

    TEST_ASSERT_TRUE(combus_links_lost(LinkScope::INTER_NODE));
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTRA_NODE));
    TEST_ASSERT_TRUE(nodeLinkFailOnBus());
    TEST_ASSERT_FALSE(boardLinkFailOnBus());
}

/** Row 5: link to another node alive, then silent, then back. */
static void test_loss_row5_node_link_alive_lost_back(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);

    sendOneFrameAndReceive();
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTER_NODE));
    TEST_ASSERT_FALSE(nodeLinkFailOnBus());

    delay(kHealthProtocol.linkTimeoutMs + 60u);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_TRUE(combus_links_lost(LinkScope::INTER_NODE));
    TEST_ASSERT_TRUE(nodeLinkFailOnBus());
    TEST_ASSERT_FALSE(boardLinkFailOnBus());

    sendOneFrameAndReceive();
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTER_NODE));
    TEST_ASSERT_FALSE(nodeLinkFailOnBus());
}

/** Row 6: a TX-only link is not watched: it never contributes. */
static void test_loss_row6_tx_only_link_never_contributes(void) {
    startHealthLink(LinkEnd::TX, kTestDevUni);
    delay(kHealthProtocol.startupGraceMs + 60u);
    com_rx_update(rxTargetBus);

    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTER_NODE));
    TEST_ASSERT_FALSE(combus_links_lost(LinkScope::INTRA_NODE));

    combus_link_supervisor_start(nullptr, 0u);
}


// =============================================================================
// GROUP N — LINK CONTRACT, ACK AND BLOCKING
//
// One test per row of the table validated by the owner.  The link is built on
// the loopback port (Group J helpers).  What a remote peer would send is forged
// on the wire (handshake or data frame); what this board sends comes back on
// its own RX, so a request of its own is answered by itself.
// =============================================================================

static constexpr ComDev kRxOnlyDev = {            ///< one-way intra-node link, wired RX here
    "test_rx_only", LinkScope::INTRA_NODE, LinkType::UNIDIRECTIONAL,
    &kHealthProtocol, LinkActivation::ALWAYS, nullptr
};

static CombusHandshakeContext* linkCtx(void) { return &s_healthRuntime.handshake; }

static bool isStable(void) { return combus_handshake_is_contract_validated(linkCtx()); }

/** Throw away every byte waiting on the loopback RX. */
static void drainWire(void) {
    while (s_port->available(s_port->ctx) > 0) { (void)s_port->readByte(s_port->ctx); }
}

/** Read everything waiting on the loopback RX: true if it is only whole handshake frames. */
static bool wireHasOnlyHandshakes(void) {
    uint8_t buf[CombusRxBufSize];
    uint16_t n = 0u;
    while (s_port->available(s_port->ctx) > 0 && n < sizeof(buf)) {
        buf[n++] = (uint8_t)s_port->readByte(s_port->ctx);
    }
    if ((n % CombusFrameHandshakeMinLen) != 0u) { return false; }
    for (uint16_t i = 0u; i < n; i += CombusFrameHandshakeMinLen) {
        if (buf[i] != CombusFrameSof || buf[i + 3u] != 0u) { return false; }   // seq 0 = handshake
    }
    return true;
}

/** Write on the wire a handshake as a remote peer would send it (NEXT: with the next MD5 of the link). */
static void sendForgedHandshake(bool ack, bool goodMd5, uint8_t major, uint8_t minor,
                                bool next = false, uint8_t dev = combus::wire::kProjectVersionDev) {
    uint8_t frame[CombusFrameHandshakeMinLen];
    const uint8_t payload = sizeof(CombusFrameSof) + sizeof(CombusFrameHeader);
    const uint8_t* md5 = next ? linkCtx()->expected.next : linkCtx()->expected.stable;

    frame[0] = CombusFrameSof;
    frame[1] = 0u;                                          // nAnalog
    frame[2] = 0u;                                          // nDigital
    frame[3] = 0u;                                          // seq 0 = handshake
    frame[4] = (uint8_t)((ack ? kCombusHandshakeFlagAck : 0u) | (next ? kCombusHandshakeFlagNext : 0u));
    for (uint8_t i = 0u; i < 16u; ++i) { frame[payload + i] = md5[i]; }
    if (!goodMd5) { frame[payload] ^= 0xFFu; }
    frame[payload + 16u] = major;
    frame[payload + 17u] = minor;
    frame[payload + 18u] = dev;
    combus_frame_crc_put(frame, (uint8_t)(payload + 19u));

    s_port->write(s_port->ctx, frame, sizeof(frame));
    delay(kRxPollMs);
}

static void sendGoodAck(void) {
    sendForgedHandshake(true, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);
}

/** Let the RX module read what is on the wire. */
static void pumpRx(void) { combus_rx_update(); }

/** Row 1: both ends start together: request, ACK, STABLE; the periodic ACK keeps it STABLE. */
static void test_contract_row1_request_ack_stable(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    TEST_ASSERT_FALSE(isStable());

    for (uint32_t t0 = millis(); (millis() - t0) < 300u; ) {
        combus_tx_update(&txComBus);
        delay(10u);
        pumpRx();
    }
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_NOT_NULL(combus_rx_snapshot(kLinkIdx));             // the data flows

    for (uint32_t t0 = millis(); (millis() - t0) < 3500u; ) {       // longer than 3 missed ACKs
        combus_tx_update(&txComBus);
        delay(10u);
        pumpRx();
    }
    TEST_ASSERT_TRUE(isStable());
}

/** Row 2: no answer: only requests go out, never data; the peer that shows up answers. */
static void test_contract_row2_peer_late(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    for (uint32_t t0 = millis(); (millis() - t0) < 1000u; ) {       // burst then requests, nobody answers
        combus_tx_update(&txComBus);
        delay(20u);
        TEST_ASSERT_TRUE_MESSAGE(wireHasOnlyHandshakes(), "data sent while the contract is UNKNOWN");
    }
    TEST_ASSERT_FALSE(isStable());

    ensureStable();                                                 // the next request is answered
}

/** Row 3: other MD5: refused, a request is still answered, data frames are not applied. */
static void test_contract_row3_md5_mismatch(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    sendForgedHandshake(false, false, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);
    pumpRx();
    TEST_ASSERT_FALSE(isStable());
    TEST_ASSERT_TRUE(linkCtx()->ackPending);

    sendForgedHandshake(true, false, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);
    pumpRx();
    TEST_ASSERT_FALSE(isStable());

    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_NULL(combus_rx_snapshot(kLinkIdx));
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::NEVER_SEEN);
}

/** Row 4: same MD5 and major, other minor: STABLE. */
static void test_contract_row4_minor_differs(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    sendForgedHandshake(true, true, combus::wire::kProjectVersionMajor,
                        (uint8_t)(combus::wire::kProjectVersionMinor + 1u));
    pumpRx();
    TEST_ASSERT_TRUE(isStable());
}

/** Row 5: same MD5, other major: refused. */
static void test_contract_row5_major_differs(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    sendForgedHandshake(true, true, (uint8_t)(combus::wire::kProjectVersionMajor + 1u),
                        combus::wire::kProjectVersionMinor);
    pumpRx();
    TEST_ASSERT_FALSE(isStable());
}

/** Row 6: data before the contract is not applied and the link is not alive; after the ACK it is. */
static void test_contract_row6_data_ignored_until_stable(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_NULL(combus_rx_snapshot(kLinkIdx));
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::NEVER_SEEN);

    sendGoodAck();
    pumpRx();
    TEST_ASSERT_TRUE(isStable());

    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_NOT_NULL(combus_rx_snapshot(kLinkIdx));
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
}

/** Row 7: silence drops the contract; the data that comes back waits for a new handshake. */
static void test_contract_row7_silence_then_renegotiation(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    sendGoodAck();
    pumpRx();
    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);

    delay(kHealthProtocol.linkTimeoutMs + 60u);
    pumpRx();
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);
    TEST_ASSERT_FALSE(isStable());

    sendPeerFrame(false);                                           // the peer is back, data first
    pumpRx();
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);

    sendGoodAck();
    pumpRx();
    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
}

/** Row 13: a contract dropped then renegotiated, the last frame still recent: not alive
 *  before a data frame under the new contract, so the safe values never pass for live. */
static void test_contract_row13_alive_again_at_the_first_frame(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    sendGoodAck();
    pumpRx();
    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);

    combus_handshake_internal::dropContract(linkCtx(), "test");     // an ACK lost, say
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);

    sendGoodAck();                                                  // within linkTimeoutMs of the frame
    pumpRx();
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_LESS_THAN_UINT32(kHealthProtocol.linkTimeoutMs, combus_rx_age_ms(kLinkIdx));
    TEST_ASSERT_TRUE_MESSAGE(combus_link_state(kLinkIdx) == ComLinkState::LOST, "alive before a frame");

    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE);
}

/** Row 8: STABLE, a handshake with another MD5 arrives: back to UNKNOWN. */
static void test_contract_row8_bad_handshake_while_stable(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    sendGoodAck();
    pumpRx();
    TEST_ASSERT_TRUE(isStable());

    sendForgedHandshake(false, false, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);
    pumpRx();
    TEST_ASSERT_FALSE(isStable());
}

/** Row 9: data still arrives but no ACK for 1 s: the peer no longer receives me, the link is lost. */
static void test_contract_row9_no_ack_means_lost(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    sendGoodAck();
    pumpRx();

    bool stableAt600ms = false;
    for (uint32_t t0 = millis(); (millis() - t0) < 1300u; ) {
        sendPeerFrame(false);                                       // data, never an ACK
        pumpRx();
        if ((millis() - t0) > 500u && (millis() - t0) < 700u) { stableAt600ms = isStable(); }
    }
    TEST_ASSERT_TRUE_MESSAGE(stableAt600ms, "dropped too early");
    TEST_ASSERT_FALSE_MESSAGE(isStable(), "still STABLE after more than 1 s without ACK");
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::LOST);
}

/** Row 10: a receive-only end ignores data until the request of its peer, never answers it. */
static void test_contract_row10_rx_only_end(void) {
    startHealthLink(LinkEnd::RX, kRxOnlyDev);

    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_NULL(combus_rx_snapshot(kLinkIdx));

    sendForgedHandshake(false, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);
    pumpRx();
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_FALSE(linkCtx()->ackPending);

    sendPeerFrame(false);
    pumpRx();
    TEST_ASSERT_NOT_NULL(combus_rx_snapshot(kLinkIdx));
}

static constexpr ComProtocolCfg kSlowRxProtocol = { 115200u, 50u, 1000u, 200u };   ///< 1 s timeout: the frames below fit one pass
static constexpr ComDev kSlowRxOnlyDev = {        ///< one-way intra-node link, wired RX here
    "test_slow_rx_only", LinkScope::INTRA_NODE, LinkType::UNIDIRECTIONAL,
    &kSlowRxProtocol, LinkActivation::ALWAYS, nullptr
};

/**
 * Row 3c: in one pass of the reception, a request makes the contract STABLE, a data frame
 * is applied, then a refused request drops the contract.  The supervisor never saw the
 * link alive: the value applied still gets back its safe value (review F02).
 */
static void test_loss_row3c_applied_then_dropped_in_one_pass(void) {
    startHealthLink(LinkEnd::RX, kSlowRxOnlyDev);
    const uint16_t safe  = rxTargetBus.analogBus[kThrottleIdx].safe;
    const uint16_t value = (uint16_t)(safe ^ 0x0F0Fu);
    pumpRx();

    sendForgedHandshake(false, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);

    for (uint8_t i = 0u; i < kNAnalog; ++i)  { peerAnalog[i]  = AnalogComBusArray[i]; }
    for (uint8_t i = 0u; i < kNDigital; ++i) { peerDigital[i] = DigitalComBusArray[i]; }
    peerBus.analogBusMaxVal           = txComBus.analogBusMaxVal;
    peerAnalog[kThrottleIdx].value    = value;
    const ComBusFrameCfg sysCfg = {
        static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT),
        static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT)
    };
    uint8_t buf[CombusRxBufSize];
    const uint8_t len = combus_frame_encode(sysCfg, buf, &peerBus, 7u, sysCfg.nAnalog, sysCfg.nDigital);
    s_port->write(s_port->ctx, buf, len);
    delay(kRxPollMs);

    sendForgedHandshake(false, false, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);

    com_rx_update(rxTargetBus);                                     // one pass: STABLE, applied, UNKNOWN, then the supervisor
    TEST_ASSERT_FALSE(isStable());
    TEST_ASSERT_TRUE_MESSAGE(combus_rx_age_ms(kLinkIdx) != UINT32_MAX, "the data frame was not applied: the test cannot bite");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(safe, rxTargetBus.analogBus[kThrottleIdx].value, "a value applied, then dropped before the supervisor saw it, stays");
}

/** Row 11: a transmit-only end sends its data at once and a request every period. */
static void test_contract_row11_tx_only_end(void) {
    startHealthLink(LinkEnd::TX, kTestDevUni);
    drainWire();

    combus_tx_update(&txComBus);                                    // burst request + data
    delay(kRxPollMs);
    drainWire();

    delay(30u);                                                     // data due, no request due
    combus_tx_update(&txComBus);
    delay(kRxPollMs);
    TEST_ASSERT_EQUAL_INT(frameLen(static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT),
                                   static_cast<uint8_t>(DigitalComBusBaseID::CH_COUNT)),
                          s_port->available(s_port->ctx));
    drainWire();

    for (uint32_t t0 = millis(); (millis() - t0) < 300u; ) {        // end of the burst
        combus_handshake_tx_update(linkCtx(), s_port);
        delay(20u);
    }
    drainWire();

    for (uint32_t t0 = millis(); (millis() - t0) < kCombusHandshakePeriodMs + 50u; ) {   // the next request
        combus_handshake_tx_update(linkCtx(), s_port);
        delay(10u);
        if (s_port->available(s_port->ctx) > 0) { break; }
    }
    delay(kRxPollMs);
    TEST_ASSERT_EQUAL_INT(CombusFrameHandshakeMinLen, s_port->available(s_port->ctx));
    drainWire();

    combus_handshake_tx_update(linkCtx(), s_port);                   // at once: not due yet
    delay(kRxPollMs);
    TEST_ASSERT_EQUAL_INT(0, s_port->available(s_port->ctx));

    combus_link_supervisor_start(nullptr, 0u);
}

/** Row 12: a request is answered, an ACK never is. */
static void test_contract_row12_no_reply_to_ack(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);

    sendGoodAck();
    pumpRx();
    TEST_ASSERT_FALSE(linkCtx()->ackPending);

    sendForgedHandshake(false, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);
    pumpRx();
    TEST_ASSERT_TRUE(linkCtx()->ackPending);
}

/** A handshake whose channel counts are not 0 is refused (review F10); the same with 0 is taken. */
static void test_contract_handshake_with_counts_refused(void) {
    startHealthLink(LinkEnd::RX, kRxOnlyDev);

    auto sendRequest = [](uint8_t nAnalog) {
        uint8_t frame[CombusFrameHandshakeMinLen] = {};
        const uint8_t payload = sizeof(CombusFrameSof) + sizeof(CombusFrameHeader);
        frame[0] = CombusFrameSof;
        frame[1] = nAnalog;                                         // nAnalog: 0 by the format of a handshake
        for (uint8_t i = 0u; i < 16u; ++i) { frame[payload + i] = linkCtx()->expected.stable[i]; }
        frame[payload + 16u] = combus::wire::kProjectVersionMajor;
        frame[payload + 17u] = combus::wire::kProjectVersionMinor;
        frame[payload + 18u] = combus::wire::kProjectVersionDev;
        combus_frame_crc_put(frame, (uint8_t)(payload + 19u));
        s_port->write(s_port->ctx, frame, sizeof(frame));
        delay(kRxPollMs);
        pumpRx();
    };

    sendRequest(1u);
    TEST_ASSERT_FALSE_MESSAGE(isStable(), "a handshake with a channel count accepted");
    sendRequest(0u);
    TEST_ASSERT_TRUE_MESSAGE(isStable(), "the same handshake with counts at 0 refused: the test cannot bite");
}

// --- Review 02: frame, reception, emission ---

/** A data frame that carries neither the stable nor the whole set of its link is refused (review 02, BUG01). */
static void test_rx_frame_with_another_set_refused(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    ensureStable();
    drainWire();

    uint8_t buf[CombusRxBufSize];
    const uint8_t len = combus_frame_encode(kCfg, buf, &txComBus, 5u, 0u, 0u);   // no channel at all
    s_port->write(s_port->ctx, buf, len);
    delay(kRxPollMs);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(UINT32_MAX, combus_rx_age_ms(kLinkIdx), "an empty frame accepted: it keeps the link alive");

    sendOneFrameAndReceive();                                       // the whole set: accepted
    TEST_ASSERT_TRUE_MESSAGE(combus_link_state(kLinkIdx) == ComLinkState::ALIVE, "the whole set refused: the test cannot bite");
}

/** The snapshot is not applied once the contract is lost (review 02, BUG03). */
static void test_rx_snapshot_not_applied_without_contract(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    sendOneFrameAndReceive();
    TEST_ASSERT_TRUE_MESSAGE(combus_rx_apply_snapshot(kLinkIdx, rxTargetBus, ChanLayer::SYSTEM), "a live snapshot refused: the test cannot bite");

    delay(kHealthProtocol.linkTimeoutMs + 60u);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_FALSE(isStable());
    TEST_ASSERT_FALSE_MESSAGE(combus_rx_apply_snapshot(kLinkIdx, rxTargetBus, ChanLayer::SYSTEM), "a snapshot applied without contract");

        // A new contract: the snapshot of the previous one is not applied before a new frame
    ensureStable();
    TEST_ASSERT_FALSE_MESSAGE(combus_rx_apply_snapshot(kLinkIdx, rxTargetBus, ChanLayer::SYSTEM),
                              "the snapshot of the previous contract applied under the new one");
    sendOneFrameAndReceive();
    TEST_ASSERT_TRUE_MESSAGE(combus_rx_apply_snapshot(kLinkIdx, rxTargetBus, ChanLayer::SYSTEM), "a new snapshot refused");
}

/** A header that announces more channels than the link carries is dropped at once (review 02, BUG04). */
static void test_rx_false_sof_larger_than_the_link_dropped_at_once(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    ensureStable();
    drainWire();
    TEST_ASSERT_TRUE_MESSAGE(static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT) < 124u, "the link carries 124 analogs: the test cannot bite");

    const uint8_t falseHeader[] = { CombusFrameSof, 124u, 0u, 1u, 0u };   // 255 bytes announced, more than the link
    s_port->write(s_port->ctx, falseHeader, sizeof(falseHeader));
    txComBus.analogBus[kThrottleIdx].value = (uint16_t)(rxTargetBus.analogBus[kThrottleIdx].safe ^ 0x0F0Fu);
    delay(30u);
    combus_tx_update(&txComBus);                                    // a valid frame right behind it
    delay(kRxPollMs);
    for (uint8_t pass = 0u; pass < 3u; ++pass) { com_rx_update(rxTargetBus); }

    TEST_ASSERT_EQUAL_UINT16_MESSAGE(txComBus.analogBus[kThrottleIdx].value, rxTargetBus.analogBus[kThrottleIdx].value,
                                     "the valid frame behind a false SOF waits for 255 bytes");
}

/** combus_set_analog() bounds an extreme logical value without overflowing (review 02, BUG05). */
static void test_access_logical_value_bounded_without_overflow(void) {
    AnalogComBus& slot = rxTargetBus.analogBus[kThrottleIdx];
    const bool zeroAt = slot.zeroAtNeutral;
    slot.zeroAtNeutral = true;                                      // no channel of this env has its zero at neutral

    combus_set_analog(rxTargetBus, AnalogComBusID::THROTTLE_BUS, INT32_MAX);
    const uint16_t high = slot.value;
    combus_set_analog(rxTargetBus, AnalogComBusID::THROTTLE_BUS, INT32_MIN);
    const uint16_t low = slot.value;
    slot.zeroAtNeutral = zeroAt;

    TEST_ASSERT_EQUAL_UINT16_MESSAGE(CbusMaxVal, high, "INT32_MAX did not give the top of the range");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(0u, low, "INT32_MIN did not give the bottom of the range");
}

/** An UNDEFINED writer never writes, a BASE channel neither (review 02, BUG06). */
static void test_access_undefined_writer_refused(void) {
    resetRxTarget();
    const uint16_t before = rxTargetBus.analogBus[kThrottleIdx].value;
    TEST_ASSERT_FALSE(combus_link_set_raw_analog(rxTargetBus, AnalogComBusID::THROTTLE_BUS, (uint16_t)(before ^ 0x0F0Fu), ChanLayer::UNDEFINED));
    TEST_ASSERT_EQUAL_UINT16(before, rxTargetBus.analogBus[kThrottleIdx].value);
    TEST_ASSERT_TRUE_MESSAGE(combus_link_set_raw_analog(rxTargetBus, AnalogComBusID::THROTTLE_BUS, 1234u, ChanLayer::BASE),
                             "a BASE writer refused: the test cannot bite");
}

/** A port without its functions is refused when the link is built (review 02, BUG09). */
static void test_link_port_without_functions_refused(void) {
    static ComPort emptyPort = { nullptr, nullptr, nullptr, nullptr, "test_empty" };
    ComLinkRuntime rt;
    ComBusLink     link;
    const ComDevMap map = { &kHealthDev, &s_testPort, LinkEnd::TX_RX };
    TEST_ASSERT_FALSE_MESSAGE(combus_link_build(map, &emptyPort, rt, link), "a port without read, write, available accepted");
    TEST_ASSERT_TRUE_MESSAGE(combus_link_build(map, s_port, rt, link), "a whole port refused: the test cannot bite");
}

/** P4 removed: an active FAILSAFE does not drop the contract. */
static void test_contract_failsafe_keeps_contract(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    sendGoodAck();
    pumpRx();
    TEST_ASSERT_TRUE(isStable());

    combus_set_digital(rxTargetBus, DigitalComBusID::FAILSAFE_HARD, true);
    pumpRx();
    TEST_ASSERT_TRUE(isStable());
}


// =============================================================================
// GROUP O — NEXT / LEGACY MODE
//
// No machine type has candidates yet: enableCandidates() gives the link a fake
// next MD5, as if this board had candidates.  On the loopback, a NEXT request
// of the board comes back to it and is answered with its own next MD5: same
// release on both ends.  What another release would send is forged.
// =============================================================================

static const uint8_t kFakeNextMd5[16] = {
    0x4Eu, 0x45u, 0x58u, 0x54u, 0x01u, 0x02u, 0x03u, 0x04u,
    0x05u, 0x06u, 0x07u, 0x08u, 0x09u, 0x0Au, 0x0Bu, 0x0Cu
};

/** Give the link candidates (a next MD5 different from the stable one), contract UNKNOWN. */
static void enableCandidates(void) {
    linkCtx()->expected.next = kFakeNextMd5;
    linkCtx()->hasCandidates   = true;
    combus_handshake_internal::clearContractValidated(linkCtx());   // re-arms the NEXT requests
}

/** One handshake read back from the loopback: its flags and the first byte of its MD5. */
struct WireHandshake {
    uint8_t flags;
    uint8_t md5First;
};

/** Read the handshakes waiting on the loopback RX (data frames are not expected here). */
static uint8_t readHandshakes(WireHandshake* out, uint8_t max) {
    uint8_t n = 0u;
    while (s_port->available(s_port->ctx) >= (int)CombusFrameHandshakeMinLen && n < max) {
        uint8_t frame[CombusFrameHandshakeMinLen];
        for (uint8_t i = 0u; i < CombusFrameHandshakeMinLen; ++i) { frame[i] = (uint8_t)s_port->readByte(s_port->ctx); }
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(CombusFrameSof, frame[0], "not a handshake on the wire");
        out[n].flags    = frame[4];
        out[n].md5First = frame[sizeof(CombusFrameSof) + sizeof(CombusFrameHeader)];
        ++n;
    }
    return n;
}

static bool isNextFlag(uint8_t flags) { return (flags & kCombusHandshakeFlagNext) != 0u; }

/** Row 12 of the table: a link between the boards of a node has no separate candidates. */
static void test_mode_system_link_has_no_separate_candidates(void) {
    startHealthLink(LinkEnd::TX_RX, kHealthDev);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(linkCtx()->expected.stable, linkCtx()->expected.next, 16u);
    TEST_ASSERT_FALSE(linkCtx()->hasCandidates);
}

/** Row 1: no candidate: legacy requests only, STABLE in legacy mode. */
static void test_mode_row1_no_candidate_is_legacy(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    TEST_ASSERT_FALSE(linkCtx()->hasCandidates);

    for (uint32_t t0 = millis(); (millis() - t0) < 400u; ) {        // the burst, read back unanswered
        combus_handshake_tx_update(linkCtx(), s_port);
        delay(20u);
        WireHandshake hs[4];
        const uint8_t n = readHandshakes(hs, 4u);
        for (uint8_t i = 0u; i < n; ++i) { TEST_ASSERT_FALSE_MESSAGE(isNextFlag(hs[i].flags), "NEXT request without candidate"); }
    }
    ensureStable();
    TEST_ASSERT_FALSE(linkCtx()->nextMode);
}

/** Row 2: same release with candidates on both ends: NEXT request, NEXT ACK: next mode. */
static void test_mode_row2_same_candidates_is_next(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    enableCandidates();

    ensureStable();
    TEST_ASSERT_TRUE(linkCtx()->nextMode);
}

/** Retries: with candidates and no answer, 6 NEXT requests (burst of 3, then 3 retries), then legacy. */
static void test_mode_next_requests_then_legacy(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    enableCandidates();
    drainWire();

    uint8_t nNext = 0u, nLegacy = 0u;
    bool legacyBeforeNext = false;
    for (uint32_t t0 = millis(); (millis() - t0) < 1500u; ) {
        combus_handshake_tx_update(linkCtx(), s_port);
        delay(20u);
        WireHandshake hs[4];
        const uint8_t n = readHandshakes(hs, 4u);
        for (uint8_t i = 0u; i < n; ++i) {
            if (isNextFlag(hs[i].flags)) { ++nNext; if (nLegacy > 0u) { legacyBeforeNext = true; } }
            else                         { ++nLegacy; }
        }
    }
    TEST_ASSERT_EQUAL_UINT8(6u, nNext);
    TEST_ASSERT_GREATER_THAN_UINT8(0u, nLegacy);
    TEST_ASSERT_FALSE_MESSAGE(legacyBeforeNext, "a NEXT request after a legacy one");
}

/** Row 3: the NEXT ACK carries another next MD5: legacy at once, legacy ACK: stable mode. */
static void test_mode_row3_other_next_falls_back_to_legacy_at_once(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    enableCandidates();

    sendForgedHandshake(true, false, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor, true);
    pumpRx();
    TEST_ASSERT_FALSE(isStable());
    TEST_ASSERT_EQUAL_UINT8(0u, linkCtx()->nextTriesLeft);

    drainWire();
    combus_handshake_tx_update(linkCtx(), s_port);                   // first burst request: legacy already
    delay(kRxPollMs);
    WireHandshake hs[2];
    TEST_ASSERT_EQUAL_UINT8(1u, readHandshakes(hs, 2u));
    TEST_ASSERT_FALSE(isNextFlag(hs[0].flags));

    pumpRx();                                                       // the loop runs on: a pass later than the loss timeout drops its backlog
    sendGoodAck();
    pumpRx();
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_FALSE(linkCtx()->nextMode);
}

/** Rows 4, 5 and 10: in stable mode, a matching NEXT handshake moves to next; the requests follow the mode. */
static void test_mode_row5_matching_next_moves_to_next(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    enableCandidates();
    sendGoodAck();                                                  // legacy ACK: stable mode
    pumpRx();
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_FALSE(linkCtx()->nextMode);

    drainWire();
    delay(kCombusHandshakePeriodMs + 20u);                          // row 10: periodic request is legacy
    combus_handshake_tx_update(linkCtx(), s_port);
    delay(kRxPollMs);
    WireHandshake hs[2];
    TEST_ASSERT_EQUAL_UINT8(1u, readHandshakes(hs, 2u));
    TEST_ASSERT_FALSE(isNextFlag(hs[0].flags));

    pumpRx();                                                       // the loop runs on: a pass later than the loss timeout drops its backlog
    sendForgedHandshake(false, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor, true);
    pumpRx();                                                       // the peer announces the same next
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_TRUE(linkCtx()->nextMode);

    drainWire();
    delay(kCombusHandshakePeriodMs + 20u);                          // row 10: periodic request is NEXT now
    combus_handshake_tx_update(linkCtx(), s_port);
    delay(kRxPollMs);
    const uint8_t n = readHandshakes(hs, 2u);
    TEST_ASSERT_GREATER_THAN_UINT8(0u, n);
    TEST_ASSERT_TRUE(isNextFlag(hs[n - 1u].flags));
}

/** Row 6: in next mode, a NEXT handshake with another next MD5: back to stable mode, contract kept. */
static void test_mode_row6_other_next_while_next_back_to_stable(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    enableCandidates();
    ensureStable();
    TEST_ASSERT_TRUE(linkCtx()->nextMode);

    sendForgedHandshake(false, false, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor, true);
    pumpRx();
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_FALSE(linkCtx()->nextMode);
}

/**
 * A third node that announces another next set (lever 3, F3): it only flips the mode.
 * Its NEXT ACK does not refresh the ACK window, the next NEXT of the peer brings the
 * next mode back, and the contract never drops.  Its request is still answered.
 */
static void test_mode_intruder_next_only_flips_the_mode(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    enableCandidates();
    ensureStable();
    TEST_ASSERT_TRUE(linkCtx()->nextMode);
    drainWire();

    uint32_t lastAck = linkCtx()->lastAckMs;
    for (uint8_t i = 0u; i < 3u; ++i) {
        sendForgedHandshake(true, false, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor, true);
        pumpRx();                                                   // the intruder: another next set
        TEST_ASSERT_TRUE_MESSAGE(isStable(), "a foreign NEXT dropped the contract");
        TEST_ASSERT_FALSE(linkCtx()->nextMode);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(lastAck, linkCtx()->lastAckMs, "a foreign NEXT ACK refreshed the ACK window");

        sendForgedHandshake(true, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor, true);
        pumpRx();                                                   // the peer: the same next set
        TEST_ASSERT_TRUE(isStable());
        TEST_ASSERT_TRUE_MESSAGE(linkCtx()->nextMode, "the peer did not bring the next mode back");
        TEST_ASSERT_NOT_EQUAL_UINT32(lastAck, linkCtx()->lastAckMs);
        lastAck = linkCtx()->lastAckMs;
    }

    linkCtx()->ackPendingNext = false;
    sendForgedHandshake(false, false, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor, true);
    pumpRx();                                                       // a foreign NEXT request
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_TRUE_MESSAGE(linkCtx()->ackPendingNext, "a foreign NEXT request left unanswered");
}

/** Row 9: the contract is lost: next requests again, from the start. */
static void test_mode_row9_loss_restarts_with_next(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    enableCandidates();
    ensureStable();
    TEST_ASSERT_TRUE(linkCtx()->nextMode);

    delay(kCombusHandshakeAckTimeoutMs + 100u);                     // no ACK: contract dropped
    pumpRx();
    TEST_ASSERT_FALSE(isStable());
    TEST_ASSERT_FALSE(linkCtx()->nextMode);
    TEST_ASSERT_EQUAL_UINT8(kCombusHandshakeBurstCount + kCombusHandshakeNextRetries, linkCtx()->nextTriesLeft);
}

/** A NEXT request is answered by a NEXT ACK carrying the next MD5. */
static void test_mode_next_request_gets_next_ack(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    enableCandidates();
    linkCtx()->burstActive = false;                                 // only the ACK goes out
    linkCtx()->lastRequestMs = millis();

    sendForgedHandshake(false, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor, true);
    pumpRx();
    TEST_ASSERT_TRUE(linkCtx()->ackPendingNext);
    TEST_ASSERT_FALSE(linkCtx()->ackPending);

    drainWire();
    combus_handshake_tx_update(linkCtx(), s_port);
    delay(kRxPollMs);
    WireHandshake hs[2];
    TEST_ASSERT_EQUAL_UINT8(1u, readHandshakes(hs, 2u));
    TEST_ASSERT_EQUAL_HEX8(kCombusHandshakeFlagAck | kCombusHandshakeFlagNext, hs[0].flags);
    TEST_ASSERT_EQUAL_HEX8(kFakeNextMd5[0], hs[0].md5First);
}

static constexpr ComDev kRxOnlyInterDev = {      ///< one-way link to another node, wired RX here
    "test_rx_only_inter", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
    &kHealthProtocol, LinkActivation::ALWAYS, nullptr
};

/**
 * Row 13: a receive-only end follows the requests of its peer.  A sender alone is never
 * STABLE, so it never enters next mode: after its NEXT tries, it only sends legacy
 * requests, and its frames carry the stable channels.  STABLE in next mode on its NEXT
 * request, the receiving end goes to stable mode on the legacy one, contract kept.
 */
static void test_mode_row13_receive_only_follows_a_legacy_request(void) {
    startHealthLink(LinkEnd::RX, kRxOnlyInterDev);
    enableCandidates();

    sendForgedHandshake(false, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor, true);
    pumpRx();                                                       // NEXT request, the same next set
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_TRUE(linkCtx()->nextMode);

    sendForgedHandshake(false, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor);
    pumpRx();                                                       // legacy request: the sender is in stable mode
    TEST_ASSERT_TRUE(isStable());
    TEST_ASSERT_FALSE_MESSAGE(linkCtx()->nextMode, "a receive-only end stays in next mode on a legacy request");
}

/** Row 11: another DEV is only logged. */
static void test_mode_row11_dev_is_only_logged(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);

    sendForgedHandshake(true, true, combus::wire::kProjectVersionMajor, combus::wire::kProjectVersionMinor,
                        false, (uint8_t)(combus::wire::kProjectVersionDev + 1u));
    pumpRx();
    TEST_ASSERT_TRUE(isStable());
}


// =============================================================================
// GROUP P — RECEIVE BUFFERS AND FRAME LIMITS
//
// Codec rows need no wiring; the inter-node row uses the loopback link of
// Group J.  Counts are always channel counts, never bytes: the digital
// channels are packed 8 per byte, the last byte padded with zeros.
// =============================================================================

static constexpr uint8_t kSysA  = static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT);
static constexpr uint8_t kSysD  = static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT);
static constexpr uint8_t kBaseA = static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT);
static constexpr uint8_t kBaseD = static_cast<uint8_t>(DigitalComBusBaseID::CH_COUNT);

/** Row 1: the RX buffers of a link are sized to the SYSTEM next set, not the full view. */
static void test_buffers_sized_to_system_next_set(void) {
    TEST_ASSERT_EQUAL_UINT32(kSysA, sizeof(s_healthRuntime.analogRx)  / sizeof(s_healthRuntime.analogRx[0]));
    TEST_ASSERT_EQUAL_UINT32(kSysD, sizeof(s_healthRuntime.digitalRx) / sizeof(s_healthRuntime.digitalRx[0]));
}

/** Rows 2 and 3: a frame larger than the set of the link is refused, digital as analog. */
static void test_frame_larger_than_the_set_is_refused(void) {
    fillRandom(0x2A3B4C5Dul);
    const ComBusFrameCfg sysCfg  = { kSysA, kSysD };
    const ComBusFrameCfg narrowD = { kSysA, (uint8_t)(kSysD - 1u) };
    const ComBusFrameCfg narrowA = { (uint8_t)(kSysA - 1u), kSysD };

    const uint8_t len = combus_frame_encode(sysCfg, encodeBuf, &txComBus, 3u, kSysA, kSysD);
    TEST_ASSERT_GREATER_THAN_UINT8(0u, len);
    TEST_ASSERT_TRUE(combus_frame_decode(sysCfg, &rxFrame, encodeBuf, len));
    TEST_ASSERT_FALSE_MESSAGE(combus_frame_decode(narrowD, &rxFrame, encodeBuf, len), "one digital too many: must be refused");
    TEST_ASSERT_FALSE(combus_frame_decode(narrowA, &rxFrame, encodeBuf, len));
}

/** Row 4: the padding bits of the last digital byte never reach the buffer. */
static void test_padding_bits_do_not_reach_the_buffer(void) {
    fillRandom(0x600DF00Dul);
    const uint8_t nDig = 1u;                                        // 1 byte, 7 padding bits
    TEST_ASSERT_TRUE(kNDigital >= 8u);                              // the 7 padding positions are in the buffer
    const uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 4u, kNAnalog, nDig);

    for (uint8_t i = 0u; i < kNDigital; ++i) { rxDigitalBuf[i] = true; }   // sentinel
    TEST_ASSERT_TRUE(combus_frame_decode(kCfg, &rxFrame, encodeBuf, len));
    TEST_ASSERT_EQUAL_UINT8(nDig, rxFrame.header.cfg.nDigital);
    for (uint8_t i = nDig; i < kNDigital; ++i) {
        TEST_ASSERT_TRUE_MESSAGE(rxDigitalBuf[i], "a padding bit was written in the buffer");
    }
}

/** Row 5: a frame shorter than the set of the link is accepted. */
static void test_shorter_frame_is_accepted(void) {
    fillRandom(0x51DE51DEul);
    const uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 5u, 4u, 9u);
    TEST_ASSERT_TRUE(combus_frame_decode(kCfg, &rxFrame, encodeBuf, len));
    TEST_ASSERT_EQUAL_UINT8(4u, rxFrame.header.cfg.nAnalog);
    TEST_ASSERT_EQUAL_UINT8(9u, rxFrame.header.cfg.nDigital);
}

/** Row 2 on a real link: an intra-node size frame on an inter-node link is refused, not cut. */
static void test_inter_node_link_refuses_more_digitals_than_base(void) {
    startHealthLink(LinkEnd::TX_RX, kInterDev);
    sendGoodAck();
    pumpRx();
    TEST_ASSERT_TRUE(isStable());

    for (uint8_t i = 0u; i < kNAnalog; ++i)  { peerAnalog[i]  = AnalogComBusArray[i]; }
    for (uint8_t i = 0u; i < kNDigital; ++i) { peerDigital[i] = DigitalComBusArray[i]; }
    const ComBusFrameCfg wide = { kBaseA, kSysD };                  // BASE analogs, SYSTEM digitals
    uint8_t buf[CombusRxBufSize];
    const uint8_t len = combus_frame_encode(wide, buf, &peerBus, 7u, kBaseA, kSysD);
    TEST_ASSERT_TRUE(kSysD > kBaseD);
    s_port->write(s_port->ctx, buf, len);
    delay(kRxPollMs);
    pumpRx();

    TEST_ASSERT_NULL(combus_rx_snapshot(kLinkIdx));
    TEST_ASSERT_TRUE(combus_link_state(kLinkIdx) == ComLinkState::NEVER_SEEN);
}


// =============================================================================
// GROUP Q — RECEIVE FILTER BY DIRECTION
//
// No wiring: a frame is encoded from txComBus, decoded, then applied onto
// rxTargetBus with the identity of an inter-node link (BASE) or of an
// intra-node link (SYSTEM).  The directions of the target channel are set
// by each test, as the builder would have generated them for the board.
// =============================================================================

/** Encode txComBus with THROTTLE_BUS = value, decode it and apply it with the identity `caller`. */
static void applyThrottleFrame(uint16_t value, ChanLayer caller) {
    fillRandom(0x0D1EC7ul);
    txComBus.analogBus[kThrottleIdx].value = value;
    const uint8_t len = combus_frame_encode(kCfg, encodeBuf, &txComBus, 9u, kNAnalog, kNDigital);
    TEST_ASSERT_TRUE(combus_frame_decode(kCfg, &rxFrame, encodeBuf, len));
    combus_frame_apply(kCfg, &rxTargetBus, &rxFrame, caller);
}

/** Set the two directions of THROTTLE_BUS on the receiving board, its value at 0. */
static void throttleOnTarget(Direction direction, Direction nodeDirection) {
    resetRxTarget();
    rxTargetAnalog[kThrottleIdx].flow.betweenNodes     = direction;
    rxTargetAnalog[kThrottleIdx].flow.betweenBoards = nodeDirection;
}

/** Row 5: inter-node link, the remote sends THROTTLE_BUS (downlink for the node): applied. */
static void test_filter_inter_node_downlink_is_applied(void) {
    throttleOnTarget(Direction::Downlink, Direction::Uplink);
    applyThrottleFrame(777u, ChanLayer::BASE);
    TEST_ASSERT_EQUAL_UINT16(777u, rxTargetBus.analogBus[kThrottleIdx].value);
}

/** Inter-node link, a channel the node does not receive (none): not applied. */
static void test_filter_inter_node_none_is_not_applied(void) {
    throttleOnTarget(Direction::None, Direction::Downlink);
    applyThrottleFrame(777u, ChanLayer::BASE);
    TEST_ASSERT_EQUAL_UINT16(0u, rxTargetBus.analogBus[kThrottleIdx].value);
}

/** Inter-node link, a channel the node sends (uplink): its peer never overwrites it. */
static void test_filter_inter_node_uplink_is_not_applied(void) {
    throttleOnTarget(Direction::Uplink, Direction::Downlink);
    applyThrottleFrame(777u, ChanLayer::BASE);
    TEST_ASSERT_EQUAL_UINT16(0u, rxTargetBus.analogBus[kThrottleIdx].value);
}

/** Row 1: intra-node link, a board not connected receives a downlink_pt channel: applied. */
static void test_filter_intra_node_downlink_is_applied(void) {
    throttleOnTarget(Direction::Downlink, Direction::Downlink);
    applyThrottleFrame(555u, ChanLayer::SYSTEM);
    TEST_ASSERT_EQUAL_UINT16(555u, rxTargetBus.analogBus[kThrottleIdx].value);
}

/** Rows 2 and 4: intra-node link, the connected board (node uplink) keeps its own value. */
static void test_filter_intra_node_uplink_is_not_applied(void) {
    throttleOnTarget(Direction::Downlink, Direction::Uplink);
    rxTargetBus.analogBus[kThrottleIdx].value = 123u;               // its own value (from the PS4)
    applyThrottleFrame(555u, ChanLayer::SYSTEM);
    TEST_ASSERT_EQUAL_UINT16(123u, rxTargetBus.analogBus[kThrottleIdx].value);
}

/** Rows 6 and 8: intra-node link, a channel that does not circulate in the node (none): not applied. */
static void test_filter_intra_node_none_is_not_applied(void) {
    throttleOnTarget(Direction::Downlink, Direction::None);
    applyThrottleFrame(555u, ChanLayer::SYSTEM);
    TEST_ASSERT_EQUAL_UINT16(0u, rxTargetBus.analogBus[kThrottleIdx].value);
}

/** The generated arrays: THROTTLE_BUS (BASE downlink_pt) on a board not connected, RUNLEVEL produced here. */
static void test_filter_generated_directions(void) {
    TEST_ASSERT_TRUE(AnalogComBusArray[kThrottleIdx].flow.betweenNodes     == Direction::Downlink);
    TEST_ASSERT_TRUE(AnalogComBusArray[kThrottleIdx].flow.betweenBoards == Direction::Downlink);
    TEST_ASSERT_TRUE(AnalogComBusArray[kRunLevelIdx].flow.betweenNodes     == Direction::Uplink);
    TEST_ASSERT_TRUE(AnalogComBusArray[kRunLevelIdx].flow.betweenBoards == Direction::Uplink);
}



/** combus_handshake_compare() must match when given the right local MD5. */
static void test_md5_compare_match_with_correct_local(void) {
    // Wire MD5 = BASE view (simulating a peer that speaks BASE).
    const uint8_t* wireMd5 = combus::wire::kCombusBaseComBusMd5;

    // Compare against the BASE local MD5 — must match.
    bool match = combus_handshake_compare(
        combus::wire::kCombusBaseComBusMd5,
        wireMd5,
        combus::wire::kProjectVersionMajor);
    TEST_ASSERT_TRUE_MESSAGE(match, "BASE local MD5 must match BASE wire MD5");

    // Compare against the FULL local MD5 — must NOT match (different views).
    match = combus_handshake_compare(
        combus::wire::kCombusComBusMd5,
        wireMd5,
        combus::wire::kProjectVersionMajor);
    TEST_ASSERT_FALSE_MESSAGE(match, "FULL local MD5 must NOT match BASE wire MD5");

    // Compare against the SYSTEM local MD5 — must NOT match (different views).
    match = combus_handshake_compare(
        combus::wire::kCombusSystemComBusMd5,
        wireMd5,
        combus::wire::kProjectVersionMajor);
    TEST_ASSERT_FALSE_MESSAGE(match, "SYSTEM local MD5 must NOT match BASE wire MD5");
}


// =============================================================================
// RUNNER
// =============================================================================

// =============================================================================
// Group R: a handshake across the end of the ring buffer
// =============================================================================
// No wiring: the frame is forged in a ring and decoded directly.

    // Forge a valid handshake from ring position `head`, decode it, check it is taken and consumed.
static void checkHandshakeAtRingHead(uint8_t head) {
    static CombusHandshakeContext ctx;
    ctx = CombusHandshakeContext{};
    ctx.name            = "test_ring";
    ctx.expected.stable = combus::wire::kCombusBaseComBusMd5;

    uint8_t frame[CombusFrameHandshakeMinLen] = {};
    frame[0] = CombusFrameSof;
    memcpy(&frame[CombusFrameHeaderLen], combus::wire::kCombusBaseComBusMd5, 16u);
    frame[CombusFrameHeaderLen + 16u] = combus::wire::kProjectVersionMajor;
    frame[CombusFrameHeaderLen + 17u] = combus::wire::kProjectVersionMinor;
    frame[CombusFrameHeaderLen + 18u] = combus::wire::kProjectVersionDev;
    combus_frame_crc_put(frame, (uint8_t)(sizeof(frame) - CombusFrameCrcLen));

    static uint8_t ring[CombusRxBufSize];
    for (uint8_t i = 0u; i < sizeof(frame); ++i) {
        ring[(head + i) % CombusRxBufSize] = frame[i];
    }

    uint8_t ringHead  = head;
    uint8_t ringCount = sizeof(frame);
    TEST_ASSERT_EQUAL_UINT8(sizeof(frame), combus_handshake_tryDecode(&ctx, ring, CombusRxBufSize, ringHead, ringCount));
    TEST_ASSERT_TRUE(ctx.contractValidated);
    TEST_ASSERT_EQUAL_UINT8((head + sizeof(frame)) % CombusRxBufSize, ringHead);
    TEST_ASSERT_EQUAL_UINT8(0u, ringCount);
}

/** Inside the ring: the reference case. */
static void test_ring_handshake_inside(void) {
    checkHandshakeAtRingHead(0u);
}

/** Across the end of the ring, the read index going past 255. */
static void test_ring_handshake_read_across_the_end(void) {
    checkHandshakeAtRingHead(240u);
}

/** Read up to the end of the ring, only the consumed index going past 255. */
static void test_ring_handshake_consumed_across_the_end(void) {
    checkHandshakeAtRingHead(231u);
}


// =============================================================================
// GROUP R — TWO LINKS BETWEEN BOARDS ON ONE BOARD (review 03, F01)
//
// Link 0: the health link on the loopback, answering itself.  Link 1: a receive-
// only link on a port in memory, which the test fills as another board would.
// Without a table, a direction says that this board receives a channel, not from
// which link: the loss of one link must leave what the other brings.
// Run last: link 1 stays in the RX pool, switched off at the end.
// =============================================================================

struct MemPort {
    uint8_t  buf[512];
    uint16_t head  = 0u;
    uint16_t count = 0u;
};
static MemPort s_mem;

static void memWrite(void* ctx, const uint8_t* data, size_t len) {
    MemPort& m = *static_cast<MemPort*>(ctx);
    for (size_t i = 0u; i < len && m.count < sizeof(m.buf); ++i) {
        m.buf[(m.head + m.count) % sizeof(m.buf)] = data[i];
        ++m.count;
    }
}
static int memRead(void* ctx) {
    MemPort& m = *static_cast<MemPort*>(ctx);
    if (m.count == 0u) { return -1; }
    const uint8_t b = m.buf[m.head];
    m.head = (uint16_t)((m.head + 1u) % sizeof(m.buf));
    --m.count;
    return b;
}
static int memAvailable(void* ctx) { return static_cast<MemPort*>(ctx)->count; }

static ComPort        s_memPort = { &s_mem, memWrite, memRead, memAvailable, "test_mem" };
static ComLinkRuntime s_twoRuntime[2];
static ComBusLink     s_twoLink[2];

/** A request of the other board on link 1, with the MD5 that link expects. */
static void memRequest(void) {
    uint8_t frame[CombusFrameHandshakeMinLen] = {};
    const uint8_t payload = sizeof(CombusFrameSof) + sizeof(CombusFrameHeader);
    frame[0] = CombusFrameSof;
    for (uint8_t i = 0u; i < 16u; ++i) { frame[payload + i] = s_twoRuntime[1].handshake.expected.stable[i]; }
    frame[payload + 16u] = combus::wire::kProjectVersionMajor;
    frame[payload + 17u] = combus::wire::kProjectVersionMinor;
    frame[payload + 18u] = combus::wire::kProjectVersionDev;
    combus_frame_crc_put(frame, (uint8_t)(payload + 19u));
    memWrite(&s_mem, frame, sizeof(frame));
}

/** A data frame of the other board on link 1: the SYSTEM view, the throttle at `throttle`. */
static void memData(uint16_t throttle, uint8_t seq) {
    for (uint8_t i = 0u; i < kNAnalog; ++i)  { peerAnalog[i]  = AnalogComBusArray[i]; }
    for (uint8_t i = 0u; i < kNDigital; ++i) { peerDigital[i] = DigitalComBusArray[i]; }
    peerBus.analogBusMaxVal        = txComBus.analogBusMaxVal;
    peerAnalog[kThrottleIdx].value = throttle;
    const ComBusFrameCfg sysCfg = {
        static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT),
        static_cast<uint8_t>(DigitalComBusSystemID::CH_COUNT)
    };
    uint8_t buf[CombusRxBufSize];
    const uint8_t len = combus_frame_encode(sysCfg, buf, &peerBus, seq, sysCfg.nAnalog, sysCfg.nDigital);
    memWrite(&s_mem, buf, len);
}

/**
 * Row 1: link 0 brings the throttle, then link 1 brings it too and stays alive; link 0
 * goes silent and is lost.  Its safe values must not take back what link 1 brings: the
 * throttle stays the value of link 1, on every pass, the pass of the loss included.
 */
static void test_two_links_the_loss_of_one_leaves_the_other(void) {
    TEST_ASSERT_NOT_NULL_MESSAGE(s_port, "Run test_loopback_init first");
    resetRxTarget();
    s_mem = {};

    const ComDevMap mapA = { &kHealthDev, &s_testPort, LinkEnd::TX_RX };
    const ComDevMap mapB = { &kRxOnlyDev, &s_testPort, LinkEnd::RX };
    TEST_ASSERT_TRUE(combus_link_build(mapA, s_port,     s_twoRuntime[0], s_twoLink[0]));
    TEST_ASSERT_TRUE(combus_link_build(mapB, &s_memPort, s_twoRuntime[1], s_twoLink[1]));
    s_twoLink[0].target = &rxTargetBus;
    s_twoLink[1].target = &rxTargetBus;
    combus_link_start(0u, &s_twoLink[0]);
    combus_link_start(1u, &s_twoLink[1]);
    combus_link_supervisor_start(s_twoRuntime, 2u);

        // Both contracts STABLE: link 0 answers itself, link 1 takes the request of the other board
    CombusHandshakeContext* ctxA = &s_twoRuntime[0].handshake;
    memRequest();
    for (uint32_t t0 = millis(); !combus_handshake_is_contract_validated(ctxA) && (millis() - t0) < 1500u; ) {
        combus_handshake_tx_update(ctxA, s_port);
        delay(10u);
        combus_rx_update();
    }
    TEST_ASSERT_TRUE_MESSAGE(combus_handshake_is_contract_validated(ctxA), "link 0 not established - check TX<->RX jumper");
    TEST_ASSERT_TRUE_MESSAGE(combus_handshake_is_contract_validated(&s_twoRuntime[1].handshake), "link 1 not established");

        // Link 0 brings the throttle, then link 1
    const uint16_t safe  = rxTargetBus.analogBus[kThrottleIdx].safe;
    const uint16_t fromB = (uint16_t)(safe ^ 0x0F0Fu);
    txComBus.analogBus[kThrottleIdx].value = (uint16_t)(safe ^ 0x3030u);
    delay(30u);
    combus_tx_update(&txComBus);
    delay(kRxPollMs);
    memData(fromB, 1u);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_TRUE(combus_link_state(0u) == ComLinkState::ALIVE);
    TEST_ASSERT_TRUE(combus_link_state(1u) == ComLinkState::ALIVE);
    TEST_ASSERT_EQUAL_UINT16(fromB, rxTargetBus.analogBus[kThrottleIdx].value);

        // Link 0 silent, link 1 goes on: the throttle never leaves the value of link 1
    uint8_t seq = 2u;
    bool    lostSeen = false;
    for (uint32_t t0 = millis(); (millis() - t0) < kHealthProtocol.linkTimeoutMs * 3u; ) {
        delay(30u);
        memData(fromB, seq++);
        com_rx_update(rxTargetBus);
        TEST_ASSERT_TRUE_MESSAGE(combus_link_state(1u) == ComLinkState::ALIVE, "link 1 lost: the test cannot bite");
        if (combus_link_state(0u) == ComLinkState::LOST) { lostSeen = true; }
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(fromB, rxTargetBus.analogBus[kThrottleIdx].value,
                                         "the loss of link 0 took back what link 1 brings");
    }
    TEST_ASSERT_TRUE_MESSAGE(lostSeen, "link 0 never lost: the test cannot bite");

        // Leave the pool as the other groups expect it
    combus_rx_set_mode(1u, CombusRxMode::OFF);
    combus_link_supervisor_start(nullptr, 0u);
}

/**
 * Row 2, mixed: link 0 to another node without a table, link 1 to another node through
 * a table that brings the same channel.  The loss of link 0 must leave what link 1
 * brings, through its table (verification 03, F01).
 */
static void test_two_links_mixed_the_table_link_is_applied_again(void) {
    TEST_ASSERT_NOT_NULL_MESSAGE(s_port, "Run test_loopback_init first");
    resetRxTarget();
    s_mem = {};

    static const uint8_t md5[16] = { 0x7Au, 0x62u };
    static const uint8_t ids[1]  = { kThrottleIdx };
    static const bool    rx[1]   = { true };
    static constexpr ComPeerLink table = {
        "test_mixed", ComLinkRole::SOCKET, { md5, md5 }, { md5, md5 }, { 1u, 1u, ids, rx }, { 0u, 0u, nullptr, nullptr }
    };
    static constexpr ComDev kTableRxDev = {
        "test_table_rx", LinkScope::INTER_NODE, LinkType::UNIDIRECTIONAL,
        &kHealthProtocol, LinkActivation::ALWAYS, nullptr, &table
    };

    const ComDevMap mapA = { &kInterDev,   &s_testPort, LinkEnd::TX_RX };
    const ComDevMap mapB = { &kTableRxDev, &s_testPort, LinkEnd::RX };
    TEST_ASSERT_TRUE(combus_link_build(mapA, s_port,     s_twoRuntime[0], s_twoLink[0]));
    TEST_ASSERT_TRUE(combus_link_build(mapB, &s_memPort, s_twoRuntime[1], s_twoLink[1]));
    s_twoLink[0].target = &rxTargetBus;
    s_twoLink[1].target = &rxTargetBus;
    combus_link_start(0u, &s_twoLink[0]);
    combus_link_start(1u, &s_twoLink[1]);
    combus_link_supervisor_start(s_twoRuntime, 2u);

        // Both contracts STABLE
    CombusHandshakeContext* ctxA = &s_twoRuntime[0].handshake;
    memRequest();
    for (uint32_t t0 = millis(); !combus_handshake_is_contract_validated(ctxA) && (millis() - t0) < 1500u; ) {
        combus_handshake_tx_update(ctxA, s_port);
        delay(10u);
        combus_rx_update();
    }
    TEST_ASSERT_TRUE_MESSAGE(combus_handshake_is_contract_validated(ctxA), "link 0 not established - check TX<->RX jumper");
    TEST_ASSERT_TRUE_MESSAGE(combus_handshake_is_contract_validated(&s_twoRuntime[1].handshake), "link 1 not established");

        // A frame of the table: one analog position, the throttle
    const uint16_t safe  = rxTargetBus.analogBus[kThrottleIdx].safe;
    const uint16_t fromB = (uint16_t)(safe ^ 0x0F0Fu);
    auto tableData = [fromB](uint8_t seq) {
        static AnalogComBus  a[1];
        static DigitalComBus d[1];
        static ComBus far = { .analogBus = a, .digitalBus = d };
        a[0].value = fromB;
        far.analogBusMaxVal = txComBus.analogBusMaxVal;
        uint8_t buf[CombusRxBufSize];
        const uint8_t len = combus_frame_encode({ 1u, 0u }, buf, &far, seq, 1u, 0u);
        memWrite(&s_mem, buf, len);
    };

    txComBus.analogBus[kThrottleIdx].value = (uint16_t)(safe ^ 0x3030u);
    delay(30u);
    combus_tx_update(&txComBus);
    delay(kRxPollMs);
    tableData(1u);
    com_rx_update(rxTargetBus);
    TEST_ASSERT_TRUE(combus_link_state(0u) == ComLinkState::ALIVE);
    TEST_ASSERT_TRUE(combus_link_state(1u) == ComLinkState::ALIVE);
    TEST_ASSERT_EQUAL_UINT16(fromB, rxTargetBus.analogBus[kThrottleIdx].value);

        // Link 0 silent, link 1 goes on
    uint8_t seq = 2u;
    bool    lostSeen = false;
    for (uint32_t t0 = millis(); (millis() - t0) < kHealthProtocol.linkTimeoutMs * 3u; ) {
        delay(30u);
        tableData(seq++);
        com_rx_update(rxTargetBus);
        TEST_ASSERT_TRUE_MESSAGE(combus_link_state(1u) == ComLinkState::ALIVE, "link 1 lost: the test cannot bite");
        if (combus_link_state(0u) != ComLinkState::ALIVE) { lostSeen = true; }
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(fromB, rxTargetBus.analogBus[kThrottleIdx].value,
                                         "the loss of link 0 took back what the table of link 1 brings");
    }
    TEST_ASSERT_TRUE_MESSAGE(lostSeen, "link 0 never lost: the test cannot bite");

    combus_rx_set_mode(1u, CombusRxMode::OFF);
    combus_link_supervisor_start(nullptr, 0u);
}


void setup() {
    delay(2000u);  // let the board stabilize before Unity starts
    UNITY_BEGIN();

    // --- Group A: codec round-trip (no hardware needed) ---
    RUN_TEST(test_codec_single_roundtrip);
    RUN_TEST(test_codec_seq_zero_refused);
    RUN_TEST(test_codec_flags_reserved);
    RUN_TEST(test_codec_crc_reject);
    RUN_TEST(test_codec_crc16_check_value);
    RUN_TEST(test_codec_two_bit_errors_refused);
    RUN_TEST(test_codec_monkey_roundtrip);

    // --- Group B: UART loopback (TX↔RX jumper required) ---
    RUN_TEST(test_loopback_init);
    RUN_TEST(test_loopback_single_frame);
    RUN_TEST(test_loopback_resync_after_garbage);
    RUN_TEST(test_loopback_monkey);

    // --- Group H: RX write identity by link layer ---
    RUN_TEST(test_rx_system_link_applies_system_channels);
    RUN_TEST(test_rx_base_link_refuses_system_channels);

    // --- Group C: view identity ---
    // Memory identity (pointer equality) + prefix alignment (numeric).
    // The generated combus_generated/combus.cpp is added to the test
    // env's source list via scripts/combus_test_add_generated_source.py.
    RUN_TEST(test_same_memory_object_analog_base);
    RUN_TEST(test_same_memory_object_analog_system_only);
    RUN_TEST(test_same_memory_object_digital_base);
    RUN_TEST(test_same_memory_object_digital_system_only);
    RUN_TEST(test_id_prefix_alignment_analog);
    RUN_TEST(test_id_prefix_alignment_digital);

    // --- Group D: wire-end sizing ---
    RUN_TEST(test_wire_end_base_shorter_than_full);
    RUN_TEST(test_wire_end_system_sized_by_view);
    RUN_TEST(test_wire_end_zero_is_minimum);
    RUN_TEST(test_wire_end_clamped_to_cfg);

    // --- Group G: RUNLEVEL round-trip ---
    // Verifies that the RUNLEVEL analog channel survives an encode→decode
    // round-trip without any special-cased handling in the codec.
    RUN_TEST(test_runlevel_roundtrip_via_channel);

    // --- Group E: MD5 pointer resolution by layer ---
    RUN_TEST(test_md5_arrays_are_distinct);
    RUN_TEST(test_md5_resolution_base);
    RUN_TEST(test_md5_resolution_system);
    RUN_TEST(test_md5_compare_match_with_correct_local);

    // --- Group I: links from their description ---
    RUN_TEST(test_link_build_inter_node_tx);
    RUN_TEST(test_link_build_rx_only);
    RUN_TEST(test_link_build_intra_node_tx_rx);
    RUN_TEST(test_link_scope_layer);
    RUN_TEST(test_link_build_refuses_bad_wiring);
    RUN_TEST(test_link_load_warned_then_refused);
    RUN_TEST(test_link_timeout_against_period);
    RUN_TEST(test_link_load_at_the_rate_sent);
    RUN_TEST(test_link_load_never_below_the_real_one);
    RUN_TEST(test_link_zero_rate_refused);
    RUN_TEST(test_link_table_with_a_pointer_missing_refused);

    // --- Group J: receiving link health ---
    RUN_TEST(test_link_health_lost_until_first_frame);
    RUN_TEST(test_link_health_alive_after_frame);
    RUN_TEST(test_link_health_lost_after_silence);
    RUN_TEST(test_link_health_ignores_tx_only_link);

    // --- Group K: denied writes are counted ---
    RUN_TEST(test_denied_write_is_counted);

    // --- Group L: both_or merge, anti ping-pong ---
    RUN_TEST(test_both_or_merges_peer_value);
    RUN_TEST(test_both_or_falls_back_when_peer_clears);
    RUN_TEST(test_both_or_ignores_silent_peer);
    RUN_TEST(test_both_or_sends_no_echo);
    RUN_TEST(test_both_or_board_never_writing_does_not_contribute);

    // --- Group M: link loss by scope ---
    RUN_TEST(test_loss_row1_board_link_in_grace);
    RUN_TEST(test_loss_row2_board_link_never_seen_after_grace);
    RUN_TEST(test_loss_row3_board_link_alive_lost_back);
    RUN_TEST(test_loss_row3b_board_link_takes_back_its_safe_values);
    RUN_TEST(test_loss_row4_node_link_never_seen);
    RUN_TEST(test_loss_row5_node_link_alive_lost_back);
    RUN_TEST(test_loss_row6_tx_only_link_never_contributes);

    // --- Group N: link contract, ACK and blocking ---
    RUN_TEST(test_contract_row1_request_ack_stable);
    RUN_TEST(test_contract_row2_peer_late);
    RUN_TEST(test_contract_row3_md5_mismatch);
    RUN_TEST(test_contract_row4_minor_differs);
    RUN_TEST(test_contract_row5_major_differs);
    RUN_TEST(test_contract_row6_data_ignored_until_stable);
    RUN_TEST(test_contract_row7_silence_then_renegotiation);
    RUN_TEST(test_contract_row8_bad_handshake_while_stable);
    RUN_TEST(test_contract_row13_alive_again_at_the_first_frame);
    RUN_TEST(test_contract_row9_no_ack_means_lost);
    RUN_TEST(test_contract_row10_rx_only_end);
    RUN_TEST(test_loss_row3c_applied_then_dropped_in_one_pass);
    RUN_TEST(test_contract_row11_tx_only_end);
    RUN_TEST(test_contract_row12_no_reply_to_ack);
    RUN_TEST(test_contract_handshake_with_counts_refused);
    RUN_TEST(test_rx_frame_with_another_set_refused);
    RUN_TEST(test_rx_snapshot_not_applied_without_contract);
    RUN_TEST(test_rx_false_sof_larger_than_the_link_dropped_at_once);
    RUN_TEST(test_access_logical_value_bounded_without_overflow);
    RUN_TEST(test_access_undefined_writer_refused);
    RUN_TEST(test_link_port_without_functions_refused);
    RUN_TEST(test_contract_failsafe_keeps_contract);

    // --- Group O: next / legacy mode ---
    RUN_TEST(test_mode_system_link_has_no_separate_candidates);
    RUN_TEST(test_mode_row1_no_candidate_is_legacy);
    RUN_TEST(test_mode_row2_same_candidates_is_next);
    RUN_TEST(test_mode_next_requests_then_legacy);
    RUN_TEST(test_mode_row3_other_next_falls_back_to_legacy_at_once);
    RUN_TEST(test_mode_row5_matching_next_moves_to_next);
    RUN_TEST(test_mode_row6_other_next_while_next_back_to_stable);
    RUN_TEST(test_mode_intruder_next_only_flips_the_mode);
    RUN_TEST(test_mode_row9_loss_restarts_with_next);
    RUN_TEST(test_mode_next_request_gets_next_ack);
    RUN_TEST(test_mode_row11_dev_is_only_logged);
    RUN_TEST(test_mode_row13_receive_only_follows_a_legacy_request);

    // --- Group P: receive buffers and frame limits ---
    RUN_TEST(test_buffers_sized_to_system_next_set);
    RUN_TEST(test_frame_larger_than_the_set_is_refused);
    RUN_TEST(test_padding_bits_do_not_reach_the_buffer);
    RUN_TEST(test_shorter_frame_is_accepted);
    RUN_TEST(test_inter_node_link_refuses_more_digitals_than_base);

    // --- Group Q: receive filter by direction ---
    RUN_TEST(test_filter_inter_node_downlink_is_applied);
    RUN_TEST(test_filter_inter_node_none_is_not_applied);
    RUN_TEST(test_filter_inter_node_uplink_is_not_applied);
    RUN_TEST(test_filter_intra_node_downlink_is_applied);
    RUN_TEST(test_filter_intra_node_uplink_is_not_applied);
    RUN_TEST(test_filter_intra_node_none_is_not_applied);
    RUN_TEST(test_filter_generated_directions);

    // --- Group R: a handshake across the end of the ring buffer ---
    RUN_TEST(test_ring_handshake_inside);
    RUN_TEST(test_ring_handshake_read_across_the_end);
    RUN_TEST(test_ring_handshake_consumed_across_the_end);

    // --- Group R: two links between boards on one board (last: link 1 stays in the pool) ---
    RUN_TEST(test_two_links_the_loss_of_one_leaves_the_other);
    RUN_TEST(test_two_links_mixed_the_table_link_is_applied_again);


    UNITY_END();
}

void loop() {}

// EOF test_combus_loopback.cpp