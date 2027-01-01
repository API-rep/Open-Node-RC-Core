/******************************************************************************
 * @file  dc_backend.h
 * @brief The backend of the DC devices for hw_update: the modes and the bus, as DC verbs.
 *
 * @details hw_update asks a DC device to enter a mode, or to apply its bus; this backend turns
 *   that into the verbs of a DC driver (`DcDrvOps`), in the order main() made them before
 *   hw_update:
 *   - `SLEEP`:            stop, sleep, disable;
 *   - `STANDBY`:          stop, wakeup, disable;
 *   - `ARMED`, `DRIVEN`:  stop, wakeup, enable;
 *   - applied from its bus, by the signal of the device:
 *     - a motor (`PWM_TWO_WAY_NEUTRAL_CENTER`): the raw bus mapped on −100..+100 percent, inverted
 *       by dc_dev_inverted() (its mounting, exclusive or its port);
 *     - a level (`PWM_ONE_WAY`): the logical value of its analog channel on 0..100 percent;
 *     - on or off (`ON_OFF`): 100 when its digital channel is true or its analog channel above 0,
 *       else 0.
 *   A device without a bus is never run.  How a run reaches the hardware (a PWM duty, a bare
 *   output) is the business of the verbs.
 *
 *   The verbs are a table of functions: the real one drives the DcMotorCore objects
 *   (`drv_dev_backend()`), a test gives a fake one.
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include <struct/machines_struct.h>       // EnvCfg
#include <core/system/hw/hw_update.h>     // HwBackend



// =============================================================================
// 1. THE VERBS OF A DC DRIVER
// =============================================================================

/**
 * @brief What a DC driver can do, by the index of the device.
 *
 * @details Each function skips what the hardware of the device lacks (no sleep pin, no enable
 *   pin, a device that could not be initialised): that is the business of the real table.
 */

struct DcDrvOps {
	void (*stop)   (uint8_t idx);
	void (*sleep)  (uint8_t idx);
	void (*wakeup) (uint8_t idx);
	void (*enable) (uint8_t idx);
	void (*disable)(uint8_t idx);
	void (*run)    (uint8_t idx, float speed);   ///< speed in percent, −100 to +100
};



// =============================================================================
// 2. API
// =============================================================================

/**
 * @brief The backend of the DC devices of a machine, on a table of verbs.
 *
 * @param config  The machine: its DC devices (bus, polarity); kept for the whole run.
 * @param ops     The verbs of the DC drivers; kept for the whole run.
 * @return The backend, for `HwBackends::dc`.
 */

const HwBackend& dc_backend(const EnvCfg& config, const DcDrvOps& ops);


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


/**
 * @brief Whether the expander of a device is registered, at init.
 *
 * @details Not a check of the config: an expander registers when its chip has started
 *   (port_provider.h).  A device whose expander is missing is skipped by its init, with a log: a
 *   fault of the hardware.
 *
 * @param dev  The device.
 * @return true when it is not on an expander, or when its expander is registered.
 */

bool dc_dev_expander_ready(const DcDevice& dev);

// EOF dc_backend.h
