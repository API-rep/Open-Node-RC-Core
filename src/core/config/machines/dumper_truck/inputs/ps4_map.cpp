/******************************************************************************
 * @file  ps4_map.cpp
 * @brief Mapper of the PS4 source for a dumper truck: the table of the type.
 *
 * @details The rows of the former PS4_dualshock_map.cpp, input by input.  L2 went to
 *   BRAKE_BUS, an output of the machine: it goes to the input BRAKE_STICK now, which the
 *   INPUT_BRAKE chain rescales to BRAKE_BUS.
 *****************************************************************************/

#if defined(HAS_REMOTE_PS4) && defined(MACHINE_TYPE_DUMPER_TRUCK)

#include "ps4_map.h"

#include <iterator>   // std::size



// =============================================================================
// 1. ROWS
// =============================================================================

static const RemoteAnalogRoute kAnalog[] = {
	// { channel of the source,  input of the type,               inverted }
	{ AnalogComBusID::PS4_LY,    AnalogComBusID::THROTTLE_STICK,  false },
	{ AnalogComBusID::PS4_LX,    AnalogComBusID::STEERING_STICK,  false },
	{ AnalogComBusID::PS4_RY,    AnalogComBusID::DUMP_STICK,      false },
	{ AnalogComBusID::PS4_L2,    AnalogComBusID::BRAKE_STICK,     false },
};

	/// The modifiers of the command matrix: CROSS, the lights (tapped alone: on or off).
static const RemoteModifier kModifiers[] = {
	// { button of the source,     input when tapped alone }
	{ DigitalComBusID::PS4_CROSS,  DigitalComBusID::LIGHT_SWITCH_BTN },   // kRemoteMod1
};

static const RemoteDigitalRoute kDigital[] = {
	// { channel of the source,     input of the type,                    inverted, modifiers held }
	{ DigitalComBusID::PS4_CIRCLE,   DigitalComBusID::HORN_BTN,           false },
	{ DigitalComBusID::PS4_TRIANGLE, DigitalComBusID::KEY_BTN,            false },
	{ DigitalComBusID::PS4_OPTIONS,  DigitalComBusID::DIRECT_DRIVE_BTN,   false },
	{ DigitalComBusID::PS4_SHARE,    DigitalComBusID::SUBGEAR_SET_BTN,    false },
	{ DigitalComBusID::PS4_RIGHT,    DigitalComBusID::GEAR_UP_BTN,        false },   // the gears: right and left
	{ DigitalComBusID::PS4_LEFT,     DigitalComBusID::GEAR_DOWN_BTN,      false },
	{ DigitalComBusID::PS4_UP,       DigitalComBusID::CRUISE_UP_BTN,      false },   // the speed: up and down
	{ DigitalComBusID::PS4_DOWN,     DigitalComBusID::CRUISE_DOWN_BTN,    false },
	{ DigitalComBusID::PS4_SQUARE,   DigitalComBusID::CRUISE_TOGGLE_BTN,  false },
	{ DigitalComBusID::PS4_UP,       DigitalComBusID::LIGHT_UP_BTN,       false, kRemoteMod1 },   // CROSS held: the lights
	{ DigitalComBusID::PS4_DOWN,     DigitalComBusID::LIGHT_DOWN_BTN,     false, kRemoteMod1 },
	{ DigitalComBusID::PS4_RIGHT,    DigitalComBusID::BEACON_BTN,         false, kRemoteMod1 },
	{ DigitalComBusID::PS4_LEFT,     DigitalComBusID::WORK_LIGHTS_BTN,    false, kRemoteMod1 },
	{ DigitalComBusID::PS4_L1,       DigitalComBusID::INDICATOR_LEFT_BTN,  false, kRemoteMod1 },   // the indicators by hand
	{ DigitalComBusID::PS4_R1,       DigitalComBusID::INDICATOR_RIGHT_BTN, false, kRemoteMod1 },
};



// =============================================================================
// 2. TABLES
// =============================================================================

const RemoteMapTable kPs4TypeMap = {
	.name      = "dumper_truck/ps4",
	.analog    = { kAnalog,    static_cast<uint8_t>(std::size(kAnalog))    },
	.digital   = { kDigital,   static_cast<uint8_t>(std::size(kDigital))   },
	.modifiers = { kModifiers, static_cast<uint8_t>(std::size(kModifiers)) },
};


	/// No table of the instance unless an instance defines one.
__attribute__((weak)) const RemoteMapTable* ps4_instance_map( void )
{
	return nullptr;
}

#endif  // HAS_REMOTE_PS4 && MACHINE_TYPE_DUMPER_TRUCK

// EOF ps4_map.cpp
