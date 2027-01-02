/******************************************************************************
 * @file  dc_check.h
 * @brief The check of the DC devices of a machine, before any init (hw/README.md, the checks at boot).
 *
 * @details Run once, by the early stage of the boot (machines/init/early/); never by the init
 *   of the drivers (dev/dc/dc_drv.h), which finds the table already checked.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <struct/machines_struct.h>            // EnvCfg, DcDevice
#include <core/system/hw/check/cfg_check.h>    // CfgReport



// =============================================================================
// 1. ONE DEVICE
// =============================================================================

/**
 * @brief What is wrong with a DC device, or nullptr when it is right.
 *
 * @details Checked by the early stage of the boot (checkDrvHwConfig()), on the device and its config (`cfg`):
 *   - a channel (`channel`, dev_channel.h): one by construction, analog or digital; unset is refused;
 *   - a kind of signal (`cfg`, dc_device.h): unset is refused; an ESC (`DcServoSigCfg`) is
 *     refused, not handled yet;
 *   - a digital channel only for an on/off device (`DcOnOffCfg`);
 *   - a `LIGHT` is a level (`DcOneWayCfg`) or on/off;
 *   - a level is not inverted (dc_dev_inverted(), dc_device.h: its mounting or its port): not
 *     handled yet, stopped at 0 its output would be fully on;
 *   - what every device asks of its port (board_port_problem, board_port.h): the capability of its
 *     signal, the nature of its input (`inputPower`);
 *   - what a DC device accepts behind its port: any signal its port offers on a bridge output;
 *     one way or on/off on direct pins (at least one pin) or on an expander.
 *   A device without a port is not checked here: its init reports it.  An on/off device has no
 *   PWM settings: impossible by construction, its kind has none.  An expander registered is a
 *   fact of the init, not of the config: dc_dev_expander_ready().
 *
 * @param dev  The device.
 * @return The problem, as a short text for the log; nullptr when the device is right.
 */

const char* dc_dev_problem(const DcDevice& dev);



// =============================================================================
// 2. THE TABLE
// =============================================================================

/**
 * @brief Check the DC devices of a machine, before any init: every problem, at once.
 *
 * @details Run by the early stage of the boot (hw/README.md, the checks at boot), never by the init.  Each
 *   index of the table matches its declared ID; each device is right (dc_dev_problem(),
 *   above).  What is only known at init (an expander registered) is not checked here.
 *
 * @param config  The machine.
 * @param report  Where each problem goes (cfg_check.h).
 * @return The number of problems; 0: the DC devices are right.
 */
uint8_t checkDrvHwConfig(const EnvCfg& config, const CfgReport& report);

// EOF dc_check.h
