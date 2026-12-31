/******************************************************************************
 * @file test_one_type.cpp
 * @brief A node without any analog channel: its bus, and a link on it.
 *
 * @details The link is a link between boards: the target bus stands for an extension board,
 *   which receives the BASE the main board broadcasts.
 *   The board is a fictitious machine whose channels are all digital
 *   (core/config/machines/test_lights/).  The generated bus keeps one mute
 *   analog slot, out of reach of the IDs: the real core runs on it, contract,
 *   frames, loss and safe values.
 *
 *   TX<->RX jumper of the link (GPIO 18 <-> 19).
 *   Run: pio test -e test_one_type
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>

#include <core/system/hw/transport/uart_port.h>
#include <core/system/com/com_manager.h>
#include <core/system/combus/protocol/combus_rx.h>
#include <core/system/combus/protocol/combus_tx.h>
#include <core/system/combus/protocol/handshake/combus_handshake_tx.h>
#include <core/system/combus/protocol/link/combus_link_setup.h>
#include <core/system/combus/protocol/link/combus_link_supervisor.h>

#include "combus.h"
#include "combus_base_ids.h"
#include "combus_system_ids.h"


static constexpr uint8_t kLamp = static_cast<uint8_t>(DigitalComBusID::TEST_LAMP);
static constexpr uint8_t kFog  = static_cast<uint8_t>(DigitalComBusID::TEST_FOG);

	// No analog channel in any view, two digital ones
static_assert(static_cast<uint8_t>(AnalogComBusID::CH_COUNT)       == 0u, "the bus has an analog channel: the tests cannot bite");
static_assert(static_cast<uint8_t>(AnalogComBusSystemID::CH_COUNT) == 0u, "the SYSTEM view has an analog channel");
static_assert(static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT)   == 0u, "the BASE view has an analog channel");
static_assert(static_cast<uint8_t>(DigitalComBusID::CH_COUNT)      == 2u, "two digital channels expected");

	// The RX buffers of a link are never empty
static_assert(sizeof(ComLinkRuntime::analogRx) > 0u && sizeof(ComLinkRuntime::digitalRx) > 0u, "an empty RX buffer");


static constexpr ComProtocolCfg kProto = { 115200u, 50u, 100u, 200u };
static constexpr ComDev kDev = {
    "test_lights", LinkScope::INTRA_NODE, LinkType::BIDIRECTIONAL, &kProto, LinkActivation::ALWAYS, nullptr
};
	/// The connector of the test: TX then RX, joined by the jumper of the bench, a LOGIC UART.
static const DirectPins s_testPins      = { .pins = { 18u, 19u }, .pinCount = 2u };
static const BoardPort  s_testConnector = { .infoName = "test", .portCaps = PortCap::UART,
                                            .signalPower = SignalPower::LOGIC, .hw = &s_testPins };
static const ComPortCfg s_portCfg = ComPortCfg::makeUart("test", s_testConnector, { 2, 115200u });

static UartCtx        s_uartPool[1];
static CombusTxState  s_txStates[1];
static CombusRxState  s_rxStates[1];
static ComLinkRuntime s_runtime;
static ComBusLink     s_link;
static ComPort*       s_port = nullptr;

	// The bus the frames are applied to: the same layout as the one of the board
static AnalogComBus  s_analog[1]  = {};
static DigitalComBus s_digital[2] = {};
static ComBus        s_target     = { .analogBus = s_analog, .digitalBus = s_digital };


void setUp(void) {}
void tearDown(void) {}


/** One turn of the loop of a node: reception and watch, then emission. */
static void turn(void) {
    com_rx_update(s_target);
    combus_tx_update(&comBus);
    delay(5u);
}

/** The link alive on the loopback. */
static void runUntilAlive(void) {
    for (uint32_t t0 = millis(); combus_link_state(0u) != ComLinkState::ALIVE && (millis() - t0) < 2000u; ) { turn(); }
    TEST_ASSERT_TRUE_MESSAGE(combus_link_state(0u) == ComLinkState::ALIVE, "link not alive - check TX<->RX jumper");
}


/** The bus keeps one mute analog slot: its pointer is never null, and nothing reaches it. */
static void test_row1_the_bus_has_a_mute_slot(void) {
    TEST_ASSERT_NOT_NULL(comBus.analogBus);
    TEST_ASSERT_NOT_NULL(comBus.digitalBus);
    TEST_ASSERT_EQUAL_UINT32(sizeof(AnalogComBus), sizeof(AnalogComBusArray));
}

/** Contract, then frames: a digital channel crosses, only the received one is written, the mute slot is not. */
static void test_row2_a_frame_crosses_the_link(void) {
    uart_port_register_pool(s_uartPool, 1u);
    s_port = uart_port_init(&Serial2, 115200u, 18, 19, "test_one_type");
    TEST_ASSERT_NOT_NULL(s_port);
    combus_tx_register_pool(s_txStates, 1u);
    combus_rx_register_pool(s_rxStates, 1u);

    for (uint8_t i = 0u; i < 2u; ++i) { s_digital[i] = comBus.digitalBus[i]; }
    s_analog[0].value = 12345u;

        // The target stands for an extension board of the node: the lamp is received (the main board sends
        // the whole BASE), the fog it sends itself
    s_digital[kLamp].flow.betweenBoards = Direction::Downlink;
    s_digital[kFog].flow.betweenBoards  = Direction::Uplink;

    const ComDevMap map = { &kDev, &s_portCfg, LinkEnd::TX_RX };
    TEST_ASSERT_TRUE(combus_link_build(map, s_port, s_runtime, s_link));
    s_link.target = &s_target;
    combus_link_start(0u, &s_link);
    combus_link_supervisor_start(&s_runtime, 1u);

    comBus.digitalBus[kLamp].value = true;
    comBus.digitalBus[kFog].value  = true;
    runUntilAlive();

    TEST_ASSERT_TRUE_MESSAGE(s_digital[kLamp].value, "the lamp did not cross");
    TEST_ASSERT_FALSE_MESSAGE(s_digital[kFog].value, "a channel this node sends was written");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(12345u, s_analog[0].value, "the mute slot was written");
}

/** Loss: the received channel back to its safe value, the mute slot untouched. */
static void test_row3_the_loss_gives_the_safe_value_back(void) {
    TEST_ASSERT_TRUE(s_digital[kLamp].value);
    for (uint32_t t0 = millis(); (millis() - t0) < kProto.linkTimeoutMs * 3u; ) { com_rx_update(s_target); delay(5u); }

    TEST_ASSERT_TRUE(combus_link_state(0u) == ComLinkState::LOST);
    TEST_ASSERT_FALSE_MESSAGE(s_digital[kLamp].value, "the lamp kept its value after the loss");
    TEST_ASSERT_EQUAL_UINT16(12345u, s_analog[0].value);
}

/** Return: alive again, the lamp crosses again. */
static void test_row4_the_link_comes_back(void) {
    runUntilAlive();
    TEST_ASSERT_TRUE(s_digital[kLamp].value);
}


void setup() {
    delay(2000u);
    UNITY_BEGIN();
    RUN_TEST(test_row1_the_bus_has_a_mute_slot);
    RUN_TEST(test_row2_a_frame_crosses_the_link);
    RUN_TEST(test_row3_the_loss_gives_the_safe_value_back);
    RUN_TEST(test_row4_the_link_comes_back);
    UNITY_END();
}

void loop() {}

// EOF test_one_type.cpp
