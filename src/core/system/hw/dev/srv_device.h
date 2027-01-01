/******************************************************************************
 * @file  srv_device.h
 * @brief A servo device: a servo plugged into a port, and its settings.
 *
 * @details Instances live in the machine config array (`SrvDevArray[]`) and are initialised once by
 *   `servoInit()` (srv_dev.h), checked by `srv_dev_problem()` (check/srv_check.h).
 *
 *   The settings of the servo (its signal, its mechanics, its limits) are in its config
 *   (`SrvCfg`), shared by the servos that are the same model.  A servo without a config does not
 *   compile.  A field no code reads yet is kept as a comment, in its place: to implement or to
 *   remove (WIP Hardware ports, the cleanup).
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <optional>

#include <defs/defs.h>                        // SrvDevType
#include <core/system/combus/combus_res.h>    // SrvHwAngle
#include <core/system/hw/board_port.h>        // BoardPort
#include <core/system/hw/dev/dev_channel.h>   // DevChannel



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

		// Its hardware limits (safety): not evaluated yet
//	std::optional<float> maxSpeed;                ///< servo maximum speed (MotionRamp, A2)
//	std::optional<float> maxAccel;                ///< servo maximum acceleration (MotionRamp, A2)
};


/**
 * @brief One servo device.
 */

typedef struct {
		// The device
	const int8_t ID;                              ///< servo device ID
	const char* infoName;                         ///< device short description

		// Its command
	DevChannel channel;                           ///< the ComBus channel that sets its angle (dev_channel.h): analog; a digital one is refused at boot for now; read only by a log, no servo backend yet

		// What it is, its spec (`spec`, as DcDevSpec; its input is always LOGIC): not evaluated yet
//	SrvDevType type = SrvDevType::UNDEFINED;      ///< device type wired to this servo output
//	std::optional<uint8_t> usage;                 ///< device usage role in the vehicle
//	bool inverted = false;                        ///< its mounting inverts its sense

		// Its port
	const BoardPort* port;                        ///< its port on the board (board_port.h): a servo signal, LOGIC

		// What it does
	const SrvCfg& cfg;                            ///< its config: its signal, its mechanics, its limits; shared by the same model
} SrvDevice;

// EOF srv_device.h
