/******************************************************************************
 * @file drv_dev.cpp
 * @brief DC driver configuration check and initialization — core.
 *
 * @details Implements checkDrvHwConfig() and dcDriverInit().
 *   The early stage runs the check; dcDriverInit() allocates dcDevObj[], then
 *   configures each driver: PWM frequency, pin claims (DIR/FLT/SLP/EN/BRK),
 *   and attaches its PWM channel.  The devices at the same frequency share
 *   one LEDC timer: the PWM broker gives it.
 ******************************************************************************/

#include "drv_dev.h"
#include <struct/struct.h>
#include <core/system/debug/logging/debug.h>

#include <Arduino.h>


// =============================================================================
// 1. DC DRIVER INSTANCE ARRAY
// =============================================================================

DcMotorCore* dcDevObj = nullptr;

	/// An on/off device whose output pin was claimed and set at init, by index: only it is written.
static bool* s_onOffReady = nullptr;


// =============================================================================
// 2. PRIVATE HELPERS
// =============================================================================

/**
 * @brief The pins of a device on the controller, resolved: a DC driver output with its common
 *   pins, or direct pins (the first one as its control pin, nothing else).
 *
 * @param dev  The device.
 * @param out  Its pins, when it has some.
 * @return false when it has no port, or a port without controller pins (an expander).
 */

static bool pinsOf(const DcDevice& dev, DcDrvPins& out)
{
		// Check
	if (dev.port == nullptr) { return false; }

	if (const DcDrvPins* const* drv = std::get_if<const DcDrvPins*>(&dev.port->hw)) {
		out = dc_drv_pins_resolved(**drv);
		return true;
	}

	if (const DirectPins* const* direct = std::get_if<const DirectPins*>(&dev.port->hw)) {
		if ((*direct)->pinCount == 0u) { return false; }

		out         = DcDrvPins{};
		out.ctrlPin = (*direct)->pins[0];
		return true;
	}

	return false;
}


/**
 * @brief Allocate the DcMotorCore object array, and the flags of the on/off outputs.
 */
static void allocateDrivers(int8_t count)
{
	if (count <= 0) return;
	dcDevObj     = new DcMotorCore[count];
	s_onOffReady = new bool[count]();
	hw_log_info("    [DRV] Allocated memory for %d DC drivers\n", count);
}


// =============================================================================
// 3. CONFIGURATION CHECK
// =============================================================================

/**
 * @brief Check the DC devices of a machine, before any init.
 *
 * @details Steps:
 *   1. no table: nothing to check;
 *   2. each index against its declared ID;
 *   3. each device (dc_dev_problem): its channel, its signal, its port.
 */

uint8_t checkDrvHwConfig(const EnvCfg& config, const CfgReport& report)
{
	uint8_t problems = 0u;

		// 1. Check
	if (config.dcDev == nullptr || config.dcDevCount == 0) { return 0u; }

	for (int i = 0; i < config.dcDevCount; i++) {
		const DcDevice& dev  = config.dcDev[i];
		const char*     name = (dev.infoName != nullptr) ? dev.infoName : "?";

			// 2. Its index
		if (dev.ID != i) {
			if (report.fn) { report.fn(report.ctx, { "a DC device whose ID is not its index", name, nullptr, nullptr, -1 }); }
			++problems;
		}

			// 3. The device
		if (const char* problem = dc_dev_problem(dev)) {
			if (report.fn) { report.fn(report.ctx, { problem, name, nullptr, nullptr, -1 }); }
			++problems;
		}
	}

	return problems;
}


// =============================================================================
// 4. INITIALIZATION
// =============================================================================

void dcDriverInit(const EnvCfg& config, PinReg& reg)
{
	hw_log_info("    [DRV] Initializing DC drivers...\n");

	  // --- 1. Early-out: no DC drivers configured ---
	if (config.dcDev == nullptr || config.dcDevCount <= 0) {
		hw_log_info("    [DRV] No DC devices to initialize.\n");
		return;
	}

	  // --- 2. Allocate driver objects (the table is checked by the early stage) ---
	allocateDrivers(config.dcDevCount);

	  // --- 3. Claim pins and configure each driver ---
	for (int i = 0; i < config.dcDevCount; i++) {
		const DcDevice* currentDev = &config.dcDev[i];

		  // 3.1 A port of an expander: a channel of its provider, never a pin of the controller.
		  //     No claim, no DcMotorCore: dc_backend writes it through the provider.
		if (currentDev->port != nullptr && std::holds_alternative<const PortExpander*>(currentDev->port->hw)) {
			const PortExpander& exp = *std::get<const PortExpander*>(currentDev->port->hw);

			  // A fault of the hardware, not of the config: the device is skipped
			if (!dc_dev_expander_ready(*currentDev)) {
				hw_log_warn("      [DRV] WARNING: DRV_%d skipped (its expander %d is not registered)\n", currentDev->ID, exp.provider);
				continue;
			}

			hw_log_info("      > DRV_%d on expander %d, channel %d\n", currentDev->ID, exp.provider, exp.channel);
			continue;
		}

		  // 3.1 bis Skip if device has no DC driver port mapping.
		DcDrvPins pins;

		if (!pinsOf(*currentDev, pins)) {
			hw_log_err("        [DRV] ERROR: DRV_%d has no DC driver port mapping\n",
			           currentDev->ID);
			continue;
		}

		  // 3.2 Resolve the control pin, DIR pin, and driver model.
		const uint8_t ctrlPin = pins.ctrlPin;
		std::optional<int8_t> dirPin = std::nullopt;
		const DcDrvModel* model = pins.driverModel;
		const char* pinLabel = (currentDev->infoName != nullptr) ? currentDev->infoName : "DRV";
		const std::optional<uint32_t> pwmFreq = dc_cfg_pwm_freq(currentDev->cfg);

		  // 3.2.0 An on/off device: a bare output on the control pin of its port, no LEDC channel, off
		if (std::holds_alternative<DcOnOffCfg>(currentDev->cfg)) {
			if (!pin_claim(reg, ctrlPin, PinOwner::DcDrvPwm, pinLabel, false, false)) {
				hw_log_warn("      [DRV] WARNING: DRV_%d skipped (output GPIO already claimed)\n",
				            currentDev->ID);
				continue;
			}
			pinMode(ctrlPin, OUTPUT);
			digitalWrite(ctrlPin, dc_dev_inverted(*currentDev) ? HIGH : LOW);
			s_onOffReady[i] = true;
			hw_log_info("      > DRV_%d on/off output on pin %d%s\n",
			            currentDev->ID, ctrlPin, dc_dev_inverted(*currentDev) ? " (active low)" : "");
			continue;
		}

		  // 3.2.1 Resolve and claim DIR pin when present.
		if (pins.dirPin) {
			if (!pin_claim(reg, *pins.dirPin, PinOwner::DcDrvDir, pinLabel, false, true)) {
				hw_log_warn("      [DRV] WARNING: DRV_%d skipped (DIR GPIO already claimed)\n",
				            currentDev->ID);
				continue;
			}
			dirPin = (int8_t)(*pins.dirPin);
		}
		else if (std::holds_alternative<DcOneWayCfg>(currentDev->cfg)) {
			dirPin = -1;
		}

		  // 3.2.2 Resolve and claim fault pin when present.
		if (pins.fltPin) {
			if (!pin_claim(reg, *pins.fltPin, PinOwner::DcDrvFlt, pinLabel, false, true)) {
				hw_log_warn("      [DRV] WARNING: DRV_%d skipped (FLT GPIO already claimed)\n",
				            currentDev->ID);
				continue;
			}
		}

		  // 3.2.3 Resolve and claim sleep pin when present.
		if (pins.slpPin) {
			if (!pin_claim(reg, *pins.slpPin, PinOwner::DcDrvSlp, pinLabel, false, true)) {
				hw_log_warn("      [DRV] WARNING: DRV_%d skipped (SLP GPIO already claimed)\n",
				            currentDev->ID);
				continue;
			}
			ActiveLevel sleepMode = (model) ? model->sleepActiveLevel : ActiveLevel::ActiveHigh;
			dcDevObj[i].setSleepPin(*pins.slpPin, sleepMode);
			dcDevObj[i].sleep();
		}

		  // 3.2.4 Resolve and claim enable pin when present.
		if (pins.enPin) {
			if (!pin_claim(reg, *pins.enPin, PinOwner::DcDrvEn, pinLabel, false, true)) {
				hw_log_warn("      [DRV] WARNING: DRV_%d skipped (EN GPIO already claimed)\n",
				            currentDev->ID);
				continue;
			}
			ActiveLevel enableMode = (model) ? model->enableActiveLevel : ActiveLevel::ActiveHigh;
			dcDevObj[i].setEnablePin(*pins.enPin, enableMode);
			dcDevObj[i].disable();
		}

		  // 3.2.5 Resolve and claim brake/decay pin when present.
		if (pins.brkPin && model &&
		    (model->DecayPinHighState == DecayMode::SlowDecay ||
		     model->DecayPinHighState == DecayMode::FastDecay)) {
			if (!pin_claim(reg, *pins.brkPin, PinOwner::DcDrvBrk, pinLabel, false, true)) {
				hw_log_warn("      [DRV] WARNING: DRV_%d skipped (BRK GPIO already claimed)\n",
				            currentDev->ID);
				continue;
			}
			DecayMode highState = model->DecayPinHighState;
			DecayMode lowState = (highState == DecayMode::SlowDecay)
			                     ? DecayMode::FastDecay : DecayMode::SlowDecay;
			dcDevObj[i].setDecayPin(*pins.brkPin, lowState, highState);
			if (model->defaultdDecayMode != DecayMode::Unset) {
				dcDevObj[i].decayMode(model->defaultdDecayMode);
			}
		}

		if (pwmFreq) {
			dcDevObj[i].setPwmFreq(*pwmFreq);
		}

		  // 3.3 Claim the control pin (its PWM).
		if (!pin_claim(reg, ctrlPin, PinOwner::DcDrvPwm, pinLabel, false, false)) {
			hw_log_warn("      [DRV] WARNING: DRV_%d skipped (PWM GPIO already claimed)\n",
			            currentDev->ID);
			continue;
		}

		  // 3.4 Attach to its PWM channel: the broker shares a timer between equal frequencies.
		  //     A fault of the hardware, not of the config: no PWM channel free, the device is skipped
		if (!dcDevObj[i].attach(ctrlPin, dirPin)) {
			hw_log_warn("      [DRV] WARNING: DRV_%d skipped (no PWM channel: a fault of the hardware)\n", currentDev->ID);
			continue;
		}
		if (pwmFreq) {
			hw_log_info("      > DRV_%d attached to pin %d at %uHz frequency\n",
			            currentDev->ID, ctrlPin, *pwmFreq);
		}
		else {
			hw_log_info("      > DRV_%d attached to pin %d\n",
			            currentDev->ID, ctrlPin);
			hw_log_warn("      [DRV] WARNING: DRV_%d uses default PWM frequency\n",
			            currentDev->ID);
		}
	}

	hw_log_info("    [DRV] DC drivers successfully initialized\n");
}



// =============================================================================
// 5. THE DRIVERS FOR HW_UPDATE
// =============================================================================

	/// The machine the drivers belong to: its ports say which pins exist.
static const EnvCfg* s_cfg = nullptr;


/**
 * @brief Whether a device can be reached: its object allocated, its port mapped, its PWM attached.
 *
 * @details dcDevObj stays null when the configuration was refused at init, and a device whose
 *   pins could not be claimed is left unattached: no call may reach either.  The other pins of the
 *   port need no guard here: DIR is set by runAtSpeed(), the decay mode (BRK) once at init, and
 *   FLT is only claimed.
 */

static bool reachable(uint8_t idx)
{
	return dcDevObj != nullptr && s_cfg != nullptr && idx < s_cfg->dcDevCount
	    && s_cfg->dcDev[idx].port != nullptr && dcDevObj[idx].isAttached();
}


/**
 * @brief Whether a device is an on/off output set at init: a bare GPIO, no DcMotorCore object.
 */

static bool onOff(uint8_t idx)
{
	return s_onOffReady != nullptr && s_cfg != nullptr && idx < s_cfg->dcDevCount && s_onOffReady[idx];
}


/**
 * @brief An on/off output on or off; inverted (dc_dev_inverted()), it is active low (a relay module).
 */

static void writeOnOff(uint8_t idx, bool on)
{
	const DcDevice& dev = s_cfg->dcDev[idx];
	DcDrvPins       pins;

	if (pinsOf(dev, pins)) { digitalWrite(pins.ctrlPin, (on != dc_dev_inverted(dev)) ? HIGH : LOW); }
}


	/// Whether a reachable device has a sleep pin, or an enable pin.
static bool hasSlpPin(uint8_t idx) { DcDrvPins p; return pinsOf(s_cfg->dcDev[idx], p) && p.slpPin.has_value(); }
static bool hasEnPin(uint8_t idx)  { DcDrvPins p; return pinsOf(s_cfg->dcDev[idx], p) && p.enPin.has_value(); }


static void opStop(uint8_t idx)
{
	if (onOff(idx)) { writeOnOff(idx, false); return; }
	if (!reachable(idx)) { return; }
	dcDevObj[idx].stop();
	hw_log_dbg("[DRV] ID:%d STOPPED\n", idx);
}


static void opSleep(uint8_t idx)
{
	if (!reachable(idx) || !hasSlpPin(idx)) { return; }
	dcDevObj[idx].sleep();
	hw_log_dbg("[DRV] ID:%d put to SLEEP\n", s_cfg->dcDev[idx].ID);
}


static void opWakeup(uint8_t idx)
{
	if (!reachable(idx) || !hasSlpPin(idx)) { return; }
	dcDevObj[idx].wakeup();
	hw_log_dbg("[DRV] ID:%d WOKEN UP\n", s_cfg->dcDev[idx].ID);
}


static void opEnable(uint8_t idx)
{
	if (!reachable(idx) || !hasEnPin(idx)) { return; }
	dcDevObj[idx].enable();
	hw_log_dbg("[DRV] ID:%d ENABLED\n", s_cfg->dcDev[idx].ID);
}


static void opDisable(uint8_t idx)
{
	if (!reachable(idx) || !hasEnPin(idx)) { return; }
	dcDevObj[idx].disable();
	hw_log_dbg("[DRV] ID:%d DISABLED\n", s_cfg->dcDev[idx].ID);
}


static void opRun(uint8_t idx, float speed)
{
	if (onOff(idx)) { writeOnOff(idx, speed > 0.0f); return; }
	if (!reachable(idx)) { return; }
	dcDevObj[idx].runAtSpeed(speed);
}


static const DcDrvOps kDrvOps = { opStop, opSleep, opWakeup, opEnable, opDisable, opRun };


/**
 * @brief The backend of the DC devices of a machine, on the real drivers.
 *
 * @details The verbs keep the guards of the former drv_control (sleep and wakeup only with a
 *   sleep pin, enable and disable only with an enable pin), plus two it lacked: nothing reaches
 *   dcDevObj when the configuration was refused at init, nor a device left unattached.  An
 *   on/off device (`ON_OFF`) is a bare output: run sets it on above 0, stop sets it off, and it
 *   has neither sleep nor enable.
 */

const HwBackend& drv_dev_backend(const EnvCfg& config)
{
	s_cfg = &config;
	return dc_backend(config, kDrvOps);
}

// EOF drv_dev.cpp
