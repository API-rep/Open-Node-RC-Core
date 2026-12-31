/******************************************************************************
 * @file  srv_device.h
 * @brief A servo device: a servo plugged into a port, and its settings.
 *
 * @details Instances live in the machine config array (`SrvDevArray[]`) and are initialised once by
 *   `servoInit()` (srv_dev.h), checked by `srv_dev_problem()`.
 *
 *   The settings of the servo (its signal, its mechanics, its limits) are in `SrvCfg`.  A field
 *   no code reads yet is kept as a comment, in its place: to implement or to remove (WIP Hardware
 *   ports, the cleanup).
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <optional>

#include <defs/defs.h>                        // SrvDevType
#include <core/system/combus/combus_res.h>    // SrvHwAngle
#include <core/system/hw/board_port.h>        // BoardPort

	// Forward declaration only: used below as a field type.
enum class AnalogComBusID : uint8_t;



// =============================================================================
// 1. STRUCTURES
// =============================================================================

/**
 * @brief The settings of a servo: its signal, its mechanics, its limits.
 */

struct SrvCfg {
		// Its signal
	std::optional<uint32_t> pwmFreq;              ///< output PWM frequency (Hz)
	uint16_t minUsTick = 500;                     ///< PWM µs at minHwAngle: hardware calibration, field-adjustable
	uint16_t maxUsTick = 2500;                    ///< PWM µs at maxHwAngle: hardware calibration, field-adjustable

		// Its mechanics
	SrvHwAngle hwAngle;                           ///< servo model angle range: mandatory; use a preset from servo_presets.h
//	bool isInverted = false;                      ///< servo sense inversion: not evaluated yet

		// Its hardware limits (safety): not evaluated yet
//	std::optional<float> maxSpeed;                ///< servo maximum speed (MotionRamp, A2)
//	std::optional<float> maxAccel;                ///< servo maximum acceleration (MotionRamp, A2)
};


/**
 * @brief One servo device.
 */

typedef struct {
		// The device, and its port
	const int8_t ID;                              ///< servo device ID
	const char* infoName;                         ///< device short description
	const BoardPort* port;                        ///< its port on the board (board_port.h): a servo signal, LOGIC

		// What it is: not evaluated yet
//	SrvDevType type = SrvDevType::UNDEFINED;      ///< device type wired to this servo output
//	std::optional<uint8_t> usage;                 ///< device usage role in the vehicle

		// Its command
	std::optional<AnalogComBusID> comChannel;     ///< ComBus channel used to set the servo angle; read only by a log, no servo backend yet

		// Its settings
	SrvCfg srvCfg;                                ///< its signal, its mechanics, its limits

		// Clone mode: not implemented
//	const std::optional<uint8_t> parentID;        ///< parent ID for clone mode
} SrvDevice;

// EOF srv_device.h
