/******************************************************************************
 * @file test_board_port.cpp
 * @brief The ports of a board (core/system/hw/board_port.h): the check common to every device.
 *
 * @details Fake ports, one per kind of electronics, and the demands of fake devices:
 *   - each refusal of board_port_problem(): the capability, the natures in both directions;
 *   - the agreements: a motor on a DC driver output, a servo on a servo connector, a relay module on
 *     the signal of a servo connector, a lamp on an expander;
 *   - the kind behind a port is known by its type;
 *   - the four capabilities of the DC ports keep their bits, moved from machines_defs.h.
 *   What a family of devices accepts behind a port is checked by its module, not here.
 *
 *   No jumper needed.  Run: pio test -e test_board_port
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>

#include <core/system/hw/board_port.h>
#include <core/system/hw/controllers/controller.h>

using namespace controller;



// =============================================================================
// FIXTURE
// =============================================================================

	// What is behind the fake ports
	// A DC driver output: only its type matters here (board_port_problem never reads the electronics)
static const DcDrvPins* const kDrvOut = nullptr;
static const DirectPins    kServoSig = { .pins = { GPIO19 },         .pinCount = 1u };
static const DirectPins    kComPins  = { .pins = { GPIO18, GPIO13 }, .pinCount = 2u };
static const PortExpander  kExpCh    = { .provider = 0u, .channel = 5u };

	// The fake ports, one per kind
static const BoardPort kMotorPort = {
	.infoName = "M-1A",   .portCaps = PortCap::TWO_WAY_PWM | PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
	.signalPower    = SignalPower::POWER, .hw = kDrvOut };
static const BoardPort kServoPort = {
	.infoName = "SRV-1A", .portCaps = PortCap::SERVO_SIG | PortCap::ONE_WAY_PWM | PortCap::ON_OFF | PortCap::DIGITAL_IN | PortCap::PULSE_IN,
	.signalPower    = SignalPower::LOGIC, .hw = &kServoSig };
static const BoardPort kComPort   = {
	.infoName = "COM/GPIO", .portCaps = PortCap::UART | PortCap::I2C | PortCap::ON_OFF | PortCap::DIGITAL_IN,
	.signalPower    = SignalPower::LOGIC, .hw = &kComPins };
static const BoardPort kExpPort   = {
	.infoName = "LAMP-5", .portCaps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
	.signalPower    = SignalPower::POWER, .hw = &kExpCh };

	// The demands of fake devices
static const PortDemand kMotor       = { .portCap = PortCap::TWO_WAY_PWM, .inputPower = SignalPower::POWER };
static const PortDemand kServo       = { .portCap = PortCap::SERVO_SIG,   .inputPower = SignalPower::LOGIC };
static const PortDemand kRelayModule = { .portCap = PortCap::ON_OFF,      .inputPower = SignalPower::LOGIC };
static const PortDemand kRelayCoil   = { .portCap = PortCap::ON_OFF,      .inputPower = SignalPower::POWER };
static const PortDemand kLamp        = { .portCap = PortCap::ONE_WAY_PWM, .inputPower = SignalPower::POWER };
static const PortDemand kLink        = { .portCap = PortCap::UART,        .inputPower = SignalPower::LOGIC };
static const PortDemand kUnsetMotor  = { .portCap = PortCap::NONE,        .inputPower = SignalPower::POWER };



// =============================================================================
// TESTS: THE AGREEMENTS
// =============================================================================

	// Rb5: each device on the port made for it
void test_a_device_on_a_port_that_serves_it_is_right()
{
	TEST_ASSERT_NULL_MESSAGE(board_port_problem(kMotor,       kMotorPort), "a motor on a DC driver output");
	TEST_ASSERT_NULL_MESSAGE(board_port_problem(kServo,       kServoPort), "a servo on a servo connector");
	TEST_ASSERT_NULL_MESSAGE(board_port_problem(kRelayModule, kServoPort), "a relay module on the signal of a servo connector");
	TEST_ASSERT_NULL_MESSAGE(board_port_problem(kRelayCoil,   kMotorPort), "a bare relay coil on a DC driver output");
	TEST_ASSERT_NULL_MESSAGE(board_port_problem(kLamp,        kExpPort),   "a lamp on an expander");
	TEST_ASSERT_NULL_MESSAGE(board_port_problem(kLink,        kComPort),   "a serial link on COM/GPIO");
	TEST_ASSERT_NULL_MESSAGE(board_port_problem(kUnsetMotor,  kMotorPort), "no capability asked: nothing to check");
}



// =============================================================================
// TESTS: THE REFUSALS
// =============================================================================

	// Rb2, Rb5: a capability the port does not offer
void test_a_capability_the_port_lacks_is_refused()
{
	TEST_ASSERT_EQUAL_STRING("its port cannot deliver it", board_port_problem(kServo, kMotorPort));
	TEST_ASSERT_EQUAL_STRING("its port cannot deliver it", board_port_problem(kMotor, kExpPort));
	TEST_ASSERT_EQUAL_STRING("its port cannot deliver it", board_port_problem(kLink,  kServoPort));
}


	// Rb3, Rb5: a logic device on a power output, a power device on a logic signal
void test_the_natures_must_agree_both_ways()
{
	TEST_ASSERT_EQUAL_STRING("a logic device on a power output: its voltage", board_port_problem(kRelayModule, kMotorPort));
	TEST_ASSERT_EQUAL_STRING("a power device on a logic signal: its current", board_port_problem(kRelayCoil,   kServoPort));
	TEST_ASSERT_EQUAL_STRING("a power device on a logic signal: its current", board_port_problem(kLamp,        kServoPort));
}



// =============================================================================
// TESTS: THE PORT
// =============================================================================

	// Rb1: the kind behind a port is known by its type
void test_the_kind_behind_a_port_is_known_by_its_type()
{
	TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<const DcDrvPins*>(kMotorPort.hw),    "M-1A: a DC driver output");
	TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<const DirectPins*>(kServoPort.hw),   "SRV-1A: direct pins");
	TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<const PortExpander*>(kExpPort.hw),   "LAMP-5: an expander");

	TEST_ASSERT_EQUAL_UINT8(2u, std::get<const DirectPins*>(kComPort.hw)->pinCount);
}


	// Rb2: the four capabilities of the DC ports keep their bits, moved from machines_defs.h
void test_the_capabilities_of_the_dc_ports_keep_their_bits()
{
	TEST_ASSERT_EQUAL_UINT16(1u, PortCap::TWO_WAY_PWM);
	TEST_ASSERT_EQUAL_UINT16(2u, PortCap::ONE_WAY_PWM);
	TEST_ASSERT_EQUAL_UINT16(4u, PortCap::ON_OFF);
	TEST_ASSERT_EQUAL_UINT16(8u, PortCap::SERVO_SIG);
}



void setup() {
	delay(2000u);
	UNITY_BEGIN();

	RUN_TEST(test_a_device_on_a_port_that_serves_it_is_right);
	RUN_TEST(test_a_capability_the_port_lacks_is_refused);
	RUN_TEST(test_the_natures_must_agree_both_ways);
	RUN_TEST(test_the_kind_behind_a_port_is_known_by_its_type);
	RUN_TEST(test_the_capabilities_of_the_dc_ports_keep_their_bits);

	UNITY_END();
}

void loop() {}

// EOF test_board_port.cpp
