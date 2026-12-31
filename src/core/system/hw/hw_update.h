/******************************************************************************
 * @file  hw_update.h
 * @brief The devices of the machine, applied once per loop, each by its mode for each state.
 *
 * @details One call per loop, `hw_update()`, applies every device of the machine.  On each new
 *   run level, every device takes the mode its mode for state gives for that level, and enters it at once.
 *   In the mode `DRIVEN`, the device is then applied from its bus on every loop.
 *
 *   Two layers:
 *   - this module knows the modes and the modes for state, never the hardware;
 *   - a backend, one per family of devices (the DC devices today, the servos later), knows how its
 *     hardware enters each mode and how it reads its bus (`HwBackend`).  What a hardware cannot do
 *     (a servo does not sleep) is the choice of its backend.
 *
 *   The mode for state of a DC motor is the behaviour main() had before this module:
 *   IDLE `STANDBY`, STARTING `ARMED`, RUNNING `DRIVEN`, TURNING_OFF `STANDBY`, SLEEPING and
 *   SHUTDOWN `SLEEP`; at boot, `SLEEP`.  With -D PATCH_MOTORS_FORCE_SLEEP, RUNNING is `SLEEP` too
 *   (a diagnostic patch, to remove once this module is proven on the truck).  A run level outside
 *   the enumeration changes nothing: main() turns it into SHUTDOWN, entered on the next loop.
 *
 *   To call right before the state machine of the run level in main(): both read the same value.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <defs/machines_defs.h>                  // RunLevel, DcDevType
#include <struct/machines_struct.h>              // EnvCfg
#include <core/config/machines/combus_types.h>   // ComBus



// =============================================================================
// 1. MODES AND POLICY
// =============================================================================

/**
 * @brief What a device does at a run level.  How its hardware does it is the choice of its backend.
 */

enum class HwDevMode : uint8_t {
	SLEEP,      ///< stopped, asleep, disabled (a DC driver: stop, sleep, disable)
	STANDBY,    ///< stopped, awake, disabled  (a DC driver: stop, wakeup, disable)
	ARMED,      ///< stopped, awake, enabled: ready (a DC driver: stop, wakeup, enable)
	DRIVEN      ///< awake, enabled, applied from its bus on every loop
};


	/// Number of run levels a mode for state covers (IDLE … SHUTDOWN).
inline constexpr uint8_t kHwRunLevelCount = static_cast<uint8_t>(RunLevel::COUNT);


/**
 * @brief The mode of a device for each state of the machine, indexed by `RunLevel`.
 *
 * @details The state is the run level of the machine (IDLE … SHUTDOWN).  A device follows the
 *   one of its type (hw_dc_mode_for_state()), or its own (`DcDevSpec::modeForState`).
 */

struct HwModeForState {
	HwDevMode mode[kHwRunLevelCount];
};


	/// A DC motor or actuator: the behaviour of main() before this module.
inline constexpr HwModeForState kHwMotorModeForState = {{
	HwDevMode::STANDBY,    // IDLE
	HwDevMode::ARMED,      // STARTING
#if defined(PATCH_MOTORS_FORCE_SLEEP)
	HwDevMode::SLEEP,      // RUNNING: the diagnostic patch keeps every motor asleep
#else
	HwDevMode::DRIVEN,     // RUNNING
#endif
	HwDevMode::STANDBY,    // TURNING_OFF
	HwDevMode::SLEEP,      // SLEEPING
	HwDevMode::SLEEP,      // SHUTDOWN
}};


	/// A light: alive at every level but sleep and shutdown (the priority of the states is in the
	/// chains of the lights: what a light shows at each level is their choice, not this table's).
inline constexpr HwModeForState kHwLightModeForState = {{
	HwDevMode::DRIVEN,     // IDLE: the parking lights, the warnings of a soft fault
	HwDevMode::DRIVEN,     // STARTING
	HwDevMode::DRIVEN,     // RUNNING
	HwDevMode::DRIVEN,     // TURNING_OFF
	HwDevMode::SLEEP,      // SLEEPING: everything off
	HwDevMode::SLEEP,      // SHUTDOWN: everything off
}};


	/// Driven at every level, SHUTDOWN included: a device that must act when everything else stops
	/// (the power switch POWER_SW, which cuts the power in SHUTDOWN).  Given to a device as its own
	/// (`DcDevSpec::modeForState`), never by a type.
inline constexpr HwModeForState kHwAlwaysModeForState = {{
	HwDevMode::DRIVEN,     // IDLE
	HwDevMode::DRIVEN,     // STARTING
	HwDevMode::DRIVEN,     // RUNNING
	HwDevMode::DRIVEN,     // TURNING_OFF
	HwDevMode::DRIVEN,     // SLEEPING
	HwDevMode::DRIVEN,     // SHUTDOWN
}};


/**
 * @brief The mode for state of a DC device type.
 *
 * @param type  The type of the device.
 * @return The mode for state of that type.
 */

const HwModeForState& hw_dc_mode_for_state(DcDevType type);


/**
 * @brief The mode for state of a DC device: its own one (`DcDevSpec::modeForState`), else the one of its type.
 *
 * @param dev  The device.
 * @return The mode for state it follows.
 */

const HwModeForState& hw_dc_mode_for_state_of(const DcDevice& dev);



// =============================================================================
// 2. THE BACKENDS
// =============================================================================

/**
 * @brief The backend of one family of devices, by the index of the device in its table.
 */

struct HwBackend {
	void (*enter)(uint8_t idx, HwDevMode mode);         ///< the device enters a mode, as its hardware can
	void (*apply)(uint8_t idx, const ComBus& bus);      ///< a device in `DRIVEN`: its bus, read and applied
};


/**
 * @brief The backend of each family of devices; null for a family the machine does not drive.
 */

struct HwBackends {
	const HwBackend* dc = nullptr;   ///< the DC devices (`EnvCfg::dcDev`)
};



// =============================================================================
// 3. API
// =============================================================================

/**
 * @brief Boot: every device enters `SLEEP`, and the backends to use from now on.
 *
 * @param config    The machine: its devices.
 * @param backends  The backend of each family; kept for the whole run.
 */

void hw_update_init(const EnvCfg& config, const HwBackends& backends);


/**
 * @brief Once per loop: a new run level puts every device in the mode its mode for state gives, then
 *   every device in `DRIVEN` is applied from its bus.
 *
 * @param config  The machine: its devices.
 * @param bus     The ComBus: RUNLEVEL, and the bus of each device.
 */

void hw_update(const EnvCfg& config, const ComBus& bus);

// EOF hw_update.h
