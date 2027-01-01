/******************************************************************************
 * @file srv_dev.h
 * @brief Servo device configuration check and initialization.
 *
 * @details Provides the generic entry points for servo outputs driven by a
 *   SrvDevice descriptor array contained in an EnvCfg.
 *   srvDevObj is the dynamically allocated ServoCore array; it is allocated
 *   by servoInit() and exposed extern for modules that need direct servo
 *   control (e.g. light_servo_beacon).
 *
 *   The configuration is checked by the early stage of the boot
 *   (checkSrvHwConfig()); servoInit() allocates the array and sets up the
 *   hardware.
 ******************************************************************************/
#pragma once

#include <ServoCore.h>
#include <struct/machines_struct.h>
#include <core/system/hw/pin_reg.h>
#include <core/system/hw/cfg_check.h>   // CfgReport

// Forward declaration only — AnalogComBusID/DigitalComBusID used
// below solely as type parameters for SrvDevice structure.
enum class AnalogComBusID  : uint8_t;
enum class DigitalComBusID : uint8_t;


// =============================================================================
// 1. SERVO INSTANCE ARRAY  (defined in srv.cpp)
// =============================================================================

/// Dynamic ServoCore array allocated by servoInit().  Nullptr until called.
/// Indexed by vehicle servo ID (SrvDevice::ID).
extern ServoCore* srvDevObj;


// =============================================================================
// 2. CONFIGURATION CHECK
// =============================================================================

/**
 * @brief What is wrong between a servo and its port, or nullptr when they agree.
 *
 * @details What every device asks of its port (board_port_problem, board_port.h): a servo signal
 *   (`SERVO_SIG`), a `LOGIC` input; then direct pins behind the port,
 *   at least one.  A servo without a port is not checked here: its init reports it.
 *
 * @param dev  The servo.
 * @return The problem, as a short text for the log; nullptr when they agree.
 */
const char* srv_dev_problem(const SrvDevice& dev);


/**
 * @brief Check the servos of a machine, before any init: every problem, at once.
 *
 * @details Run by the early stage of the boot (WIP Hardware ports §8), never by the init.  Each
 *   index of the table matches its declared ID, the hwAngle range is valid, the PWM tick window
 *   is rational, and its port serves it (srv_dev_problem).
 *
 * @param config  The machine.
 * @param report  Where each problem goes (cfg_check.h).
 * @return The number of problems; 0: the servos are right.
 */
uint8_t checkSrvHwConfig(const EnvCfg& config, const CfgReport& report);


// =============================================================================
// 3. INITIALIZATION
// =============================================================================

/**
 * @brief Allocate and configure all servo outputs from a vehicle descriptor.
 *
 * @details The table is already checked, by the early stage (checkSrvHwConfig()).
 *   Allocates srvDevObj[], claims each board pin via reg, applies the
 *   descriptor (PWM frequency, tick endpoints, hardware angle range), and
 *   parks each servo at centre (0.0f).
 *   No-op when config.srvDev is nullptr or config.srvDevCount is 0.
 *
 * @param config  Vehicle EnvCfg containing the srvDev array and srvDevCount.
 * @param reg     Board pin registry for conflict detection.
 */
void servoInit(const EnvCfg& config, PinReg& reg);

// EOF srv.h
