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
#include <core/system/hw/dev/dev_channel.h> // DevChannel

	// Forward declaration only: used below as a field type.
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
 * @brief What a DC device is: its type, its use, the nature of its input, its mounting.
 *
 * @details
 *   - `type` and `usage`: unset on a clone, they are taken from its parent.  Kept for the sound,
 *     which will read them (the sound of a device by what it is and what it does); until then,
 *     `type` gives the run-level policy and the check of a light, `usage` is read by the
 *     dashboard only.
 *   - `inputPower`: what it asks of its port (board_port.h), beside the capability of its signal.
 *     POWER, its input takes the load current on the signal (a motor, a lamp, a bare relay coil);
 *     LOGIC, a logic input (a relay module, an ESC).
 *   - `inverted`: its mounting inverts it.  A motor turns the other way (a wheel on the right
 *     side); an ON_OFF device is active low (a relay module).  Its port may invert the level too
 *     (`BoardPort::invertedLevel`): dc_dev_inverted() gives the inversion applied.  A
 *     `PWM_ONE_WAY` device is never inverted: refused at boot (dc_dev_problem, dc_backend.h).
 */

struct DcDevProps {
		// What it is
	DcDevType type = DcDevType::UNDEFINED;        ///< its type; kept for the sound
	DevUsage usage = DevUsage::UNDEFINED;         ///< its usage in the vehicle; kept for the sound

		// What it asks of its port
	SignalPower inputPower = SignalPower::POWER;  ///< the nature of its input

		// Its mounting
	bool inverted = false;                        ///< its mounting inverts it
};


/**
 * @brief One DC device.
 */

typedef struct {
		// The device
	const int8_t ID;                              ///< DC device ID
	const char* infoName;                         ///< attached device short description

		// Its command
	DevChannel channel;                           ///< the ComBus channel that commands it, analog or digital (dev_channel.h); unset: a clone takes its parent's

		// What it is
	DcDevProps props;                             ///< its type, its use, the nature of its input, its mounting

		// Its port
	const BoardPort* port;                        ///< its port on the board (board_port.h); nullptr: not wired

		// Its signal
	DcDrvSignal signal = DcDrvSignal::UNDEFINED;  ///< DC driver output signal type

		// Clone mode
	const std::optional<uint8_t> parentID;        ///< parent identifier (used in clone mode)

		// Its run-level policy
	const HwRunLevelPolicy* policy = nullptr;      ///< its own run-level policy (hw_update.h), over the one of its type; nullptr = the policy of its type

		// Its PWM, for a signal with levels
	std::optional<DcPwmCfg> pwmCfg;                ///< unset: the defaults, or the parent's; set on an ON_OFF device: refused at boot
} DcDevice;



// =============================================================================
// 2. ITS INVERSION
// =============================================================================

/**
 * @brief Whether a DC device is inverted: its mounting, exclusive or its port.
 *
 * @details Two inversions, each at its layer: the device (`props.inverted`, a wheel motor wired
 *   the other way) and its port (`BoardPort::invertedLevel`, the electronics of the board).  Both
 *   at once cancel out.  A device without a port has only its own.
 *
 * @param dev  The device.
 * @return True when its signal is inverted: a motor turns the other way, an ON_OFF output is
 *   active low.
 */

inline bool dc_dev_inverted(const DcDevice& dev)
{
	const bool portInverted = (dev.port != nullptr) && dev.port->invertedLevel;

	return dev.props.inverted != portInverted;
}

// EOF dc_device.h
