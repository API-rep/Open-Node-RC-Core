/******************************************************************************
 * @file  dc_device.h
 * @brief A DC device: what is plugged into a port and driven by a DC signal (a motor, a lamp, a relay).
 *
 * @details Instances live in the machine config array (`dcDevArray[]`) and are initialised once by
 *   `dcDriverInit()` (drv_dev.h), checked by `dc_dev_problem()` (check/dc_check.h).
 *
 *   The device says what is wired: its channel, what it is (`DcDevSpec`), its port.  Its config
 *   (`DcCfg`) says what it does: the kind of its signal, and the settings of that kind.  Several
 *   devices point to the same config (the six wheel motors of a truck); each keeps its own
 *   channel, properties and port.  A device without a config does not compile.
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <optional>
#include <variant>

#include <defs/defs.h>                     // DcDevType, DevUsage
#include <core/system/hw/board_port.h>     // BoardPort, SignalPower, PortCap
#include <core/system/hw/dev/dev_channel.h> // DevChannel

	// Forward declaration only: used below as a field type.
struct HwModeForState;   // core/system/hw/hw_update.h



// =============================================================================
// 1. STRUCTURES
// =============================================================================

/**
 * @brief What a DC device is: its type, its use, the nature of its input, its mounting, when it
 *   acts.
 *
 * @details
 *   - `type` and `usage`: kept for the sound, which will read them (the sound of a device by what
 *     it is and what it does); until then, `type` gives the default mode for each state and the
 *     check of a light, `usage` is read by the dashboard only.
 *   - `inputPower`: what it asks of its port (board_port.h), beside the capability of its signal.
 *     POWER, its input takes the load current on the signal (a motor, a lamp, a bare relay coil);
 *     LOGIC, a logic input (a relay module, an ESC).
 *   - `inverted`: its mounting inverts it.  A motor turns the other way (a wheel on the right
 *     side); an ON_OFF device is active low (a relay module).  Its port may invert the level too
 *     (`BoardPort::invertedLevel`): dc_dev_inverted() gives the inversion applied.  A level
 *     (`DcOneWayCfg`) is never inverted: refused at boot (dc_dev_problem, check/dc_check.h).
 *   - `modeForState`: its mode at each state of the machine, its run level (hw_update.h).  By default (nullptr), the one of its
 *     type: a light (kHwLightModeForState), anything else (kHwMotorModeForState).  A device that must act
 *     elsewhere names its own: a power switch acts in SHUTDOWN (kHwAlwaysModeForState).
 */

struct DcDevSpec {
		// What it is
	DcDevType type = DcDevType::UNDEFINED;        ///< its type; kept for the sound
	DevUsage usage = DevUsage::UNDEFINED;         ///< its usage in the vehicle; kept for the sound

		// What it asks of its port
	SignalPower inputPower = SignalPower::POWER;  ///< the nature of its input

		// Its mounting
	bool inverted = false;                        ///< its mounting inverts it

		// When it acts
	const HwModeForState* modeForState = nullptr; ///< its mode for each state; nullptr: the one of its type
};


/**
 * @brief The kinds of signal of a DC device, each with its own settings.
 *
 * @details The kind is the signal: the capability asked of the port follows from it
 *   (dc_cfg_port_cap()).  The PWM timer follows the frequency: the devices at the same frequency
 *   share one timer of the controller (its PWM broker).
 *   - `DcUnsetSignal`: no kind written; refused at boot (and by the builder, when it comes).
 *   - `DcTwoWayCfg`: a motor, both ways, stopped at the centre of its bus.  `maxFwSpeed` and
 *     `maxBackSpeed` are hardware limits (safety): to be evaluated by the hardware processing,
 *     read by the dashboard only.
 *   - `DcOneWayCfg`: a level, 0 to 100 % (a lamp with levels).
 *   - `DcOnOffCfg`: on or off only, a bare output; no PWM, so no PWM setting.
 *   - `DcServoSigCfg`: an ESC on a servo signal.  Not handled yet (esc_dev, the cleanup):
 *     refused at boot (and by the builder, when it comes).
 *   A frequency unset is the default of the driver.
 */

struct DcUnsetSignal {};

struct DcTwoWayCfg {
	std::optional<uint32_t> pwmFreq;              ///< its frequency (Hz)
	std::optional<float> maxFwSpeed;              ///< maximum forward speed, 0 to 100 %
	std::optional<float> maxBackSpeed;            ///< maximum backward speed, 0 to 100 %
};

struct DcOneWayCfg {
	std::optional<uint32_t> pwmFreq;              ///< its frequency (Hz)
};

struct DcOnOffCfg {};

struct DcServoSigCfg {};


	/// What a DC device does: the kind of its signal and its settings; shared by the devices that do the same.
using DcCfg = std::variant<DcUnsetSignal, DcTwoWayCfg, DcOneWayCfg, DcOnOffCfg, DcServoSigCfg>;


/**
 * @brief One DC device.
 *
 * @details `channel` is its own, even on a shared config (the dump reads `DUMP_BUS` on the
 *   config of the steering); unset, it is refused at boot.
 */

typedef struct {
		// The device
	const int8_t ID;                              ///< DC device ID
	const char* infoName;                         ///< attached device short description

		// Its command
	DevChannel channel;                           ///< the ComBus channel that commands it (dev_channel.h)

		// What it is
	DcDevSpec spec;                               ///< its type, its use, the nature of its input, its mounting, when it acts

		// Its port
	const BoardPort* port;                        ///< its port on the board (board_port.h); nullptr: not wired

		// What it does
	const DcCfg& cfg;                             ///< its config: the kind of its signal and its settings, shared
} DcDevice;



// =============================================================================
// 2. ITS INVERSION
// =============================================================================

/**
 * @brief Whether a DC device is inverted: its mounting, exclusive or its port.
 *
 * @details Two inversions, each at its layer: the device (`spec.inverted`, a wheel motor wired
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

	return dev.spec.inverted != portInverted;
}




// =============================================================================
// 3. ITS SIGNAL
// =============================================================================

/**
 * @brief The capability a config asks of its port (PortCap, board_port.h).
 *
 * @param cfg  The config.
 * @return One capability; NONE for an unset kind (refused at boot by dc_dev_problem).
 */

inline uint32_t dc_cfg_port_cap(const DcCfg& cfg)
{
	if (std::holds_alternative<DcTwoWayCfg>(cfg))   { return PortCap::TWO_WAY_PWM; }
	if (std::holds_alternative<DcOneWayCfg>(cfg))   { return PortCap::ONE_WAY_PWM; }
	if (std::holds_alternative<DcOnOffCfg>(cfg))    { return PortCap::ON_OFF; }
	if (std::holds_alternative<DcServoSigCfg>(cfg)) { return PortCap::SERVO_SIG; }

	return PortCap::NONE;
}


/**
 * @brief The PWM frequency of a config: a motor or a level.
 *
 * @param cfg  The config.
 * @return Its frequency (Hz); unset when it names none, or when its kind has no PWM.
 */

inline std::optional<uint32_t> dc_cfg_pwm_freq(const DcCfg& cfg)
{
	if (const DcTwoWayCfg* twoWay = std::get_if<DcTwoWayCfg>(&cfg)) { return twoWay->pwmFreq; }
	if (const DcOneWayCfg* oneWay = std::get_if<DcOneWayCfg>(&cfg)) { return oneWay->pwmFreq; }

	return std::nullopt;
}

// EOF dc_device.h
