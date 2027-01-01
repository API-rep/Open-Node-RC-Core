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
