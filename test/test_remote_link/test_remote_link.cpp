/******************************************************************************
 * @file test_remote_link.cpp
 * @brief Remote: its link to the machine it drives.
 *
 * @details The board is a remote (IS_REMOTE) driving a dumper truck: its
 *   ComBus holds the inputs of that type (sticks and buttons) and no mirror
 *   of the BASE, which the machine computes.  The link carries only what the remote sends,
 *   with its own table and MD5: each end announces its side
 *   and expects the other.  On the TX<->RX jumper (GPIO 18 <-> 19, set by the env) the remote
 *   hears its own side and refuses it; made to announce the machine side, the
 *   handshake becomes STABLE and its frames make the link alive.  This does
 *   not prove the agreement with a real machine (pytest does, on the MD5).
 *
 *   Rows of the table validated by the owner: the link with the machine,
 *   plus the generated inputs seen from the C++ side.
 *   Run: pio test -e test_remote_link
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>

#include <core/system/combus/protocol/link/combus_link_supervisor.h>
#include <core/system/combus/protocol/handshake/combus_handshake.h>
#include <remotes/com/remote_links.h>
#include <remotes/config/driven_machines.h>

#include "combus.h"
#include "combus_base_ids.h"
#include "combus_peer_links.h"


// The BASE of the remote is the inputs of the type, and nothing else: no mirror of the buses
static_assert(static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT)  == 4u, "the remote holds the 4 sticks of the dumper truck");
static_assert(static_cast<uint8_t>(DigitalComBusBaseID::CH_COUNT) == 16u, "the remote holds the 16 buttons of the dumper truck (7 of the lights)");


/** Row 1: the remote holds the inputs of the machine, and no direction between its boards (it is alone). */
static void test_remote_row1_inputs_are_held(void) {
    const uint8_t brakeStick = static_cast<uint8_t>(AnalogComBusID::BRAKE_STICK);
    const uint8_t keyBtn     = static_cast<uint8_t>(DigitalComBusID::KEY_BTN);

    TEST_ASSERT_TRUE(comBus.analogBus[brakeStick].layer == ChanLayer::BASE);
    TEST_ASSERT_TRUE(comBus.digitalBus[keyBtn].layer == ChanLayer::BASE);
    TEST_ASSERT_TRUE(comBus.analogBus[brakeStick].flow.betweenBoards == Direction::None);
    TEST_ASSERT_TRUE(comBus.digitalBus[keyBtn].flow.betweenBoards == Direction::None);
}

/** Row 2: on the jumper, the remote hears its own side: the handshake refuses it. */
static void test_remote_row2_its_own_side_is_refused(void) {
    TEST_ASSERT_EQUAL_UINT8(1u, remote_links_init());
    ComLinkView v;
    for (uint32_t t0 = millis(); (millis() - t0) < 1000u; ) {
        remote_links_update();
        delay(5u);
    }
    TEST_ASSERT_TRUE(combus_links_view(0u, v));
    TEST_ASSERT_EQUAL_STRING("machine", v.name);
    TEST_ASSERT_NOT_NULL(v.peer);                                       // its own table, no pairing
    TEST_ASSERT_EQUAL_STRING("remote_dumper_truck", v.peer->coupler);
    TEST_ASSERT_TRUE(v.peer->role == ComLinkRole::PLUG);
    TEST_ASSERT_TRUE(remote_links_runtime(0u)->handshake.everReceived); // heard, and refused
    TEST_ASSERT_FALSE(v.contractStable);
}

/** Row 8: made to announce the machine side, the link to the machine: handshake STABLE, then alive. */
static void test_remote_row8_link_on_the_jumper(void) {
    remote_links_runtime(0u)->handshake.announced = combus::peer::kRemoteLink.expected;
    ComLinkView v;
    for (uint32_t t0 = millis(); (millis() - t0) < 2000u; ) {
        remote_links_update();
        delay(5u);
        if (combus_links_view(0u, v) && v.contractStable && v.state == ComLinkState::ALIVE) { break; }
    }
    TEST_ASSERT_TRUE(combus_links_view(0u, v));
    TEST_ASSERT_TRUE_MESSAGE(v.contractStable, "handshake not STABLE - check TX<->RX jumper");
    TEST_ASSERT_TRUE(v.state == ComLinkState::ALIVE);
}


void setup() {
    delay(2000u);
    UNITY_BEGIN();
    RUN_TEST(test_remote_row1_inputs_are_held);
    RUN_TEST(test_remote_row2_its_own_side_is_refused);
    RUN_TEST(test_remote_row8_link_on_the_jumper);
    UNITY_END();
}

void loop() {}

// EOF test_remote_link.cpp
