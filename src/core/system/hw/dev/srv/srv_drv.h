/******************************************************************************
 * @file srv_drv.h
 * @brief Servo device configuration check and initialization.
 *
 * @details Provides the generic entry points for servo outputs driven by a
 *   SrvDevice descriptor array contained in an EnvCfg.
 *   srvDevObj is the dynamically allocated ServoCore array; it is allocated
 *   by servoInit() and exposed extern for modules that need direct servo
 *   control (e.g. light_servo_beacon).
 *
 *   The configuration is checked by the early stage of the boot
 *   (check/srv_check.h); servoInit() allocates the array and sets up the
 *   hardware.
 ******************************************************************************/
#pragma once

#include <ServoCore.h>
#include <struct/machines_struct.h>
#include <core/system/hw/pin_reg.h>

// Forward declaration only — AnalogComBusID/DigitalComBusID used
// below solely as type parameters for SrvDevice structure.
enum class AnalogComBusID  : uint8_t;
enum class DigitalComBusID : uint8_t;


// =============================================================================
// 1. SERVO INSTANCE ARRAY  (defined in srv_drv.cpp)
// =============================================================================

/// Dynamic ServoCore array allocated by servoInit().  Nullptr until called.
/// Indexed by vehicle servo ID (SrvDevice::ID).
extern ServoCore* srvDevObj;


// =============================================================================
// 2. INITIALIZATION
// =============================================================================

/**
 * @brief Allocate and configure all servo outputs from a vehicle descriptor.
 *
 * @details The table is already checked, by the early stage (check/srv_check.h).
 *   Allocates srvDevObj[], claims each board pin via reg, applies the
 *   descriptor (PWM frequency, tick endpoints, hardware angle range), and
 *   parks each servo at centre (0.0f).
 *   No-op when config.srvDev is nullptr or config.srvDevCount is 0.
 *
 * @param config  Vehicle EnvCfg containing the srvDev array and srvDevCount.
 * @param reg     Board pin registry; a conflict is the clean stop (cfg_halt.h).
 */
void servoInit(const EnvCfg& config, PinReg& reg);

// EOF srv.h
