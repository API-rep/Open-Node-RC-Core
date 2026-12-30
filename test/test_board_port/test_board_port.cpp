/******************************************************************************
 * @file test_board_port.cpp
 * @brief The ports of a board (core/system/hw/board_port.h): the check common to every device.
 *
 * @details Fake ports, one per kind of electronics, and the demands of fake devices:
 *   - each refusal of portProblem(): the capability, the natures in both directions, the power
 *     source;
 *   - the agreements: a motor on a bridge output, a servo on a servo connector, a relay module on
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
#include <core/system/hw/dev/bridge_out.h>
#include <core/system/hw/controllers/controller.h>

using namespace controller;



// =============================================================================
// FIXTURE
// =============================================================================

	// What is behind the fake ports
static const BridgeControl kControlA = { .brkPin = GPIO26, .enPin = GPIO33, .slpPin = GPIO25, .fltPin = GPIO34 };
static const BridgeOut     kBridge   = { .control = &kControlA, .pwmPin = GPIO32 };
static const DirectPins    kServoSig = { .pin = { GPIO19 },         .count = 1u };
static const DirectPins    kComPins  = { .pin = { GPIO18, GPIO13 }, .count = 2u };
static const PortExpander  kExpCh    = { .provider = 0u, .channel = 5u };

	// The fake ports, one per kind
static const BoardPort kMotorPort = {
	.infoName = "M-1A",   .caps = PortCap::TWO_WAY_PWM | PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
	.level    = PortLevel::POWER, .hasPowerSource = false, .hw = &kBridge };
static const BoardPort kServoPort = {
	.infoName = "SRV-1A", .caps = PortCap::SERVO_SIG | PortCap::ONE_WAY_PWM | PortCap::ON_OFF | PortCap::DIGITAL_IN | PortCap::PULSE_IN,
	.level    = PortLevel::LOGIC, .hasPowerSource = true,  .hw = &kServoSig };
static const BoardPort kComPort   = {
	.infoName = "COM/GPIO", .caps = PortCap::UART | PortCap::I2C | PortCap::ON_OFF | PortCap::DIGITAL_IN,
	.level    = PortLevel::LOGIC, .hasPowerSource = false, .hw = &kComPins };
static const BoardPort kExpPort   = {
	.infoName = "LAMP-5", .caps = PortCap::ONE_WAY_PWM | PortCap::ON_OFF,
	.level    = PortLevel::POWER, .hasPowerSource = false, .hw = &kExpCh };

	// The demands of fake devices
static const PortDemand kMotor       = { .cap = PortCap::TWO_WAY_PWM, .level = PortLevel::POWER };
static const PortDemand kServo       = { .cap = PortCap::SERVO_SIG,   .level = PortLevel::LOGIC, .needsPowerSource = true };
static const PortDemand kRelayModule = { .cap = PortCap::ON_OFF,      .level = PortLevel::LOGIC, .needsPowerSource = true };
static const PortDemand kRelayCoil   = { .cap = PortCap::ON_OFF,      .level = PortLevel::POWER };
static const PortDemand kLamp        = { .cap = PortCap::ONE_WAY_PWM, .level = PortLevel::POWER };
static const PortDemand kLink        = { .cap = PortCap::UART,        .level = PortLevel::LOGIC };
static const PortDemand kUnsetMotor  = { .cap = PortCap::NONE,        .level = PortLevel::POWER };



// =============================================================================
// TESTS: THE AGREEMENTS
// =============================================================================

	// Rb5: each device on the port made for it
void test_a_device_on_a_port_that_serves_it_is_right()
{
	TEST_ASSERT_NULL_MESSAGE(portProblem(kMotor,       kMotorPort), "a motor on a bridge output");
	TEST_ASSERT_NULL_MESSAGE(portProblem(kServo,       kServoPort), "a servo on a servo connector");
	TEST_ASSERT_NULL_MESSAGE(portProblem(kRelayModule, kServoPort), "a relay module on the signal of a servo connector");
	TEST_ASSERT_NULL_MESSAGE(portProblem(kRelayCoil,   kMotorPort), "a bare relay coil on a bridge output");
	TEST_ASSERT_NULL_MESSAGE(portProblem(kLamp,        kExpPort),   "a lamp on an expander");
	TEST_ASSERT_NULL_MESSAGE(portProblem(kLink,        kComPort),   "a serial link on COM/GPIO");
	TEST_ASSERT_NULL_MESSAGE(portProblem(kUnsetMotor,  kMotorPort), "no capability asked: nothing to check");
}



// =============================================================================
// TESTS: THE REFUSALS
// =============================================================================

	// Rb2, Rb5: a capability the port does not offer
void test_a_capability_the_port_lacks_is_refused()
{
	TEST_ASSERT_EQUAL_STRING("its port cannot deliver it", portProblem(kServo, kMotorPort));
	TEST_ASSERT_EQUAL_STRING("its port cannot deliver it", portProblem(kMotor, kExpPort));
	TEST_ASSERT_EQUAL_STRING("its port cannot deliver it", portProblem(kLink,  kServoPort));
}


	// Rb3, Rb5: a logic device on a power output, a power device on a logic signal
void test_the_natures_must_agree_both_ways()
{
	TEST_ASSERT_EQUAL_STRING("a logic device on a power output: its voltage", portProblem(kRelayModule, kMotorPort));
	TEST_ASSERT_EQUAL_STRING("a power device on a logic signal: its current", portProblem(kRelayCoil,   kServoPort));
	TEST_ASSERT_EQUAL_STRING("a power device on a logic signal: its current", portProblem(kLamp,        kServoPort));
}


	// Rb3, Rb5: a power source asked on a port that carries none
void test_a_power_source_the_port_lacks_is_refused()
{
	const PortDemand servoOnCom = { .cap = PortCap::ON_OFF, .level = PortLevel::LOGIC, .needsPowerSource = true };

	TEST_ASSERT_EQUAL_STRING("its port carries no power source", portProblem(servoOnCom, kComPort));
	TEST_ASSERT_NULL_MESSAGE(portProblem(servoOnCom, kServoPort), "the same device on a port with its rail");
}



// =============================================================================
// TESTS: THE PORT
// =============================================================================

	// Rb1: the kind behind a port is known by its type
void test_the_kind_behind_a_port_is_known_by_its_type()
{
	TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<const BridgeOut*>(kMotorPort.hw),    "M-1A: a bridge output");
	TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<const DirectPins*>(kServoPort.hw),   "SRV-1A: direct pins");
	TEST_ASSERT_TRUE_MESSAGE(std::holds_alternative<const PortExpander*>(kExpPort.hw),   "LAMP-5: an expander");

	const BridgeOut* bridge = std::get<const BridgeOut*>(kMotorPort.hw);

	TEST_ASSERT_EQUAL_UINT8(GPIO32, bridge->pwmPin);
	TEST_ASSERT_EQUAL_UINT8(GPIO26, *bridge->control->brkPin);
	TEST_ASSERT_EQUAL_UINT8(2u, std::get<const DirectPins*>(kComPort.hw)->count);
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
	RUN_TEST(test_a_power_source_the_port_lacks_is_refused);
	RUN_TEST(test_the_kind_behind_a_port_is_known_by_its_type);
	RUN_TEST(test_the_capabilities_of_the_dc_ports_keep_their_bits);

	UNITY_END();
}

void loop() {}

// EOF test_board_port.cpp
