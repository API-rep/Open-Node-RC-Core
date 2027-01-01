/******************************************************************************
 * @file drv_dev.h
 * @brief DC driver configuration check and initialization.
 *
 * @details Provides the generic entry points for DC motor outputs driven by a
 *   DcDevice descriptor array contained in an EnvCfg.
 *   dcDevObj is the dynamically allocated DcMotorCore array; allocated by
 *   dcDriverInit() and exposed extern for modules that need direct motor
 *   control.
 *
 *   The configuration is checked by the early stage of the boot
 *   (checkDrvHwConfig()); dcDriverInit() allocates the array and sets up the
 *   hardware.
 ******************************************************************************/
#pragma once

#include <DcMotorCore.h>
#include <core/system/hw/pin_reg.h>
#include <struct/machines_struct.h>  // for EnvCfg
#include <core/system/hw/dev/dc_backend.h>  // HwBackend, DcDrvOps, dc_backend()
#include <core/system/hw/cfg_check.h>       // CfgReport

// Forward declaration only — AnalogComBusID/DigitalComBusID used below as type
// parameters for DcDevice structure.
enum class AnalogComBusID  : uint8_t;
enum class DigitalComBusID : uint8_t;


// =============================================================================
// 0. THE DC DRIVERS: THEIR MODEL, THE PINS OF AN OUTPUT
// =============================================================================

/**
 * @brief The model of a DC driver chip (DRV8801, DRV8874): how its lines behave.
 *
 * @details One instance per chip, in machines/config/boards/drivers/.
 */

typedef struct {
	const char*       infoName;
	const ActiveLevel sleepActiveLevel;   ///< driver sleep mode (Unset by default)
	const ActiveLevel enableActiveLevel;  ///< driver enable mode (Unset by default)
	const DecayMode   DecayPinHighState;  ///< decay mode when decay pin is high (Unset by default)
	const DecayMode   defaultdDecayMode;  ///< driver decay mode (Unset by default)
	const PinMode     faultMode;          ///< driver fault mode (unset by default)
} DcDrvModel;


/**
 * @brief The pins of one DC driver output, or the pins common to a group of outputs.
 *
 * @details One type, used twice:
 *   - an output fills its own pins and leaves the others unset;
 *   - a common instance holds what a group of outputs shares (one driver alone, or several).
 *   An output points to its common instance; where its own field is unset, the common one
 *   applies (dc_drv_pins_resolved).  Its own field always wins.  One level only: the common
 *   instance of a common instance is ignored.  The role of dirPin and enPin depends on the
 *   mode of the driver (speed and direction, or phase and enable).
 *   The pins are those of the controller, by their name (controller::GPIO32).
 */

struct DcDrvPins {
		// Its control pin: always there
	uint8_t ctrlPin = 0u;                      ///< the PWM, or the output of an ON_OFF device; ignored in a common instance

		// Its other pins: its own, or left unset and taken from its common instance
	std::optional<uint8_t> dirPin;             ///< direction, or phase
	std::optional<uint8_t> enPin;              ///< enable
	std::optional<uint8_t> brkPin;             ///< brake (decay)
	std::optional<uint8_t> slpPin;             ///< sleep
	std::optional<uint8_t> fltPin;             ///< fault, an input

		// Its driver
	const DcDrvModel* driverModel = nullptr;  ///< the model of its driver chip; unset: taken from its common instance

		// Its common instance
	const DcDrvPins* common = nullptr;         ///< applied where its own fields are unset; nullptr: none
};


/**
 * @brief The pins of an output, its unset fields taken from its common instance.
 *
 * @param pins  The output.
 * @return Its pins, resolved: its own where set, else those of its common instance.
 */

static inline DcDrvPins dc_drv_pins_resolved(const DcDrvPins& pins)
{
	DcDrvPins out = pins;

		// Check
	if (pins.common == nullptr) { return out; }

	const DcDrvPins& c = *pins.common;

	if (!out.dirPin)               { out.dirPin      = c.dirPin; }
	if (!out.enPin)                { out.enPin       = c.enPin; }
	if (!out.brkPin)               { out.brkPin      = c.brkPin; }
	if (!out.slpPin)               { out.slpPin      = c.slpPin; }
	if (!out.fltPin)               { out.fltPin      = c.fltPin; }
	if (out.driverModel == nullptr) { out.driverModel = c.driverModel; }
	out.common = nullptr;

	return out;
}


// =============================================================================
// 1. DC DRIVER INSTANCE ARRAY  (defined in drv.cpp)
// =============================================================================

/// Dynamic DcMotorCore array allocated by dcDriverInit().  Nullptr until called.
/// Indexed by vehicle DC driver ID (DcDevice::ID).
extern DcMotorCore* dcDevObj;


// =============================================================================
// 2. CONFIGURATION CHECK
// =============================================================================

/**
 * @brief Check the DC devices of a machine, before any init: every problem, at once.
 *
 * @details Run by the early stage of the boot (WIP Hardware ports §8), never by the init.  Each
 *   index of the table matches its declared ID; each device is right (dc_dev_problem(),
 *   dc_backend.h).  What is only known at init (an expander registered) is not checked here.
 *
 * @param config  The machine.
 * @param report  Where each problem goes (cfg_check.h).
 * @return The number of problems; 0: the DC devices are right.
 */
uint8_t checkDrvHwConfig(const EnvCfg& config, const CfgReport& report);


// =============================================================================
// 3. INITIALIZATION
// =============================================================================

/**
 * @brief Allocate and configure all DC motor outputs from a vehicle descriptor.
 *
 * @details The table is already checked, by the early stage (checkDrvHwConfig()).
 *   Allocates dcDevObj[], then configures each driver: PWM frequency, pin claim
 *   (DIR/FLT/SLP/EN/BRK), and attaches its PWM channel; the devices at the same
 *   frequency share one timer.  A fault of the hardware (an expander not
 *   registered, no PWM channel free) skips the device, with a log.
 *   No-op when config.dcDev is nullptr or config.dcDevCount is 0.
 *
 * @param config  Vehicle EnvCfg containing the dcDev array and dcDevCount.
 * @param reg     Board pin registry for conflict detection.
 */
void dcDriverInit(const EnvCfg& config, PinReg& reg);


// =============================================================================
// 4. THE DRIVERS FOR HW_UPDATE
// =============================================================================

/**
 * @brief The backend of the DC devices of a machine, on the real drivers, for hw_update.
 *
 * @details The verbs (DcDrvOps): sleep and wakeup only with a sleep pin, enable and disable
 *   only with an enable pin; nothing reaches dcDevObj when the configuration was refused at
 *   init, nor a device left unattached.  The modes and the bus: dc_backend.
 *
 * @param config  The machine: its DC devices and their ports; kept for the whole run.
 * @return The backend, for `HwBackends::dc`.
 */

const HwBackend& drv_dev_backend(const EnvCfg& config);

// EOF drv_dev.h
