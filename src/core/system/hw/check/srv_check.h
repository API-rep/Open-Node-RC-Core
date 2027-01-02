/******************************************************************************
 * @file  srv_check.h
 * @brief The check of the servos of a machine, before any init (hw/README.md, the checks at boot).
 *
 * @details Run once, by the early stage of the boot (machines/init/early/); never by the init
 *   of the servos (dev/srv/srv_drv.h), which finds the table already checked.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <struct/machines_struct.h>            // EnvCfg, SrvDevice
#include <core/system/hw/check/cfg_check.h>    // CfgReport



// =============================================================================
// 1. ONE SERVO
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



// =============================================================================
// 2. THE TABLE
// =============================================================================

/**
 * @brief Check the servos of a machine, before any init: every problem, at once.
 *
 * @details Run by the early stage of the boot (hw/README.md, the checks at boot), never by the init.  Each
 *   index of the table matches its declared ID, the hwAngle range is valid, the PWM tick window
 *   is rational, and its port serves it (srv_dev_problem).
 *
 * @param config  The machine.
 * @param report  Where each problem goes (cfg_check.h).
 * @return The number of problems; 0: the servos are right.
 */
uint8_t checkSrvHwConfig(const EnvCfg& config, const CfgReport& report);

// EOF srv_check.h
