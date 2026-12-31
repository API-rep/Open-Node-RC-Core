/******************************************************************************
 * @file  dc_device.h
 * @brief A DC device: what is plugged into a port and driven by a DC signal (a motor, a lamp, a relay).
 *
 * @details Instances live in the machine config array (`dcDevArray[]`) and are initialised once by
 *   `dcDriverInit()` (drv_dev.h), checked by `dc_dev_problem()` (dc_backend.h).
 *
 *   The fields common to every DC device stay in `DcDevice`; the settings of a signal with levels
 *   are in its PWM settings (`DcPwmCfg`), absent on an `ON_OFF` device.
 *
 *   Clone mode (`parentID` set): several devices share one config (six traction motors with the
 *   same signal and channel).  `applyParentConfig()` (drv_dev.cpp) copies every unset field from
 *   the parent at init, the PWM settings as a whole.  A field added here is added there too.
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <optional>

#include <defs/defs.h>                     // DcDevType, DevUsage, DcDrvSignal
#include <core/system/hw/board_port.h>     // BoardPort, SignalPower

	// Forward declarations only: used below as field types.
enum class AnalogComBusID  : uint8_t;
enum class DigitalComBusID : uint8_t;
struct HwRunLevelPolicy;   // core/system/hw/hw_update.h



// =============================================================================
// 1. STRUCTURES
// =============================================================================

/**
 * @brief The PWM settings of a DC device: for a signal with levels; an ON_OFF device has none.
 */

struct DcPwmCfg {
		// Its signal
	std::optional<uint32_t> pwmFreq;         ///< its frequency (Hz); unset: the default of the driver

		// Its hardware limits (safety): to be evaluated by the hardware processing, read by the dashboard only
	std::optional<float> maxFwSpeed;         ///< maximum forward speed, 0 to 100 %
	std::optional<float> maxBackSpeed;       ///< maximum backward speed, 0 to 100 %
};


/**
 * @brief One DC device.
 */

typedef struct {
		// The device, and its port
	const int8_t ID;                              ///< DC device ID
	const char* infoName;                         ///< attached device short description
	const BoardPort* port;                        ///< its port on the board (board_port.h); nullptr: not wired

		// What it is
	DcDevType DevType = DcDevType::UNDEFINED;     ///< attached device type
	DevUsage usage = DevUsage::UNDEFINED;         ///< attached device usage in the vehicle
	DcDrvSignal signal = DcDrvSignal::UNDEFINED;  ///< DC driver output signal type

		// Its command
	std::optional<AnalogComBusID> comChannel;     ///< internal com-bus channel used to set the driver speed

		// Its output
	bool polInv = false;                          ///< polarity inversion (true = inverted); an ON_OFF device: active low

		// Clone mode
	const std::optional<uint8_t> parentID;        ///< parent identifier (used in clone mode)

		// Its command, digital (after parentID: the order of the designated initializers of the configs)
	std::optional<DigitalComBusID> digitalChannel; ///< a digital channel, for an ON_OFF device commanded by a digital bus (POWER_SW); exactly one of comChannel and digitalChannel, checked at boot

		// Its run-level policy
	const HwRunLevelPolicy* policy = nullptr;      ///< its own run-level policy (hw_update.h), over the one of its type; nullptr = the policy of its type

		// What it asks of its port (board_port.h), beside the capability of its signal
	SignalPower inputPower = SignalPower::POWER;   ///< the nature of its input: POWER, it takes the load current on the signal (a motor, a lamp, a bare relay coil); LOGIC, a logic input (a relay module, an ESC)

		// Its PWM, for a signal with levels
	std::optional<DcPwmCfg> pwmCfg;                ///< unset: the defaults, or the parent's; set on an ON_OFF device: refused at boot
} DcDevice;

// EOF dc_device.h
