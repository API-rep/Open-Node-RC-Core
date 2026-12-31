/******************************************************************************
 * @file dashboard_drv.cpp
 * @brief ANSI terminal dashboard � Layer 3 DC-driver module view.
 *****************************************************************************/

#ifdef DEBUG_DASHBOARD

#include "dashboard_drv.h"
#include <core/system/debug/dashboard/dashboard.h>
#include "combus_ids.h"   // AnalogComBusID::RUNLEVEL — uses the generated combus_generated/ CPPPATH
#include <core/system/hw/dev/drv_dev.h>      // DcDrvPins, dc_drv_pins_resolved()

#include <Arduino.h>
#include <stdio.h>
#include <string.h>


// =============================================================================
// 1. PRIVATE STATE
// =============================================================================

static const ComBus*  s_bus  = nullptr;
static const EnvCfg* s_mach = nullptr;


// =============================================================================
// 2. PRIVATE HELPERS
// =============================================================================

static const char* drvSignalStr(DcDrvSignal s) {
	switch (s) {
		case DcDrvSignal::PWM_TWO_WAY_NEUTRAL_CENTER: return "PWM_BIPOLAR";
		case DcDrvSignal::PWM_ONE_WAY:                return "PWM_ONE_WAY";
		case DcDrvSignal::SERVO_SIG_NEUTRAL_CENTER:   return "SERVO_SIG";
		case DcDrvSignal::ON_OFF:                     return "ON_OFF";
		case DcDrvSignal::UNDEFINED:              return "---";
		default:                                  return "---";
	}
}

static const char* devTypeStr(DcDevType t) {
	switch (t) {
		case DcDevType::DC_MOTOR:   return "DC motor";
		case DcDevType::DC_ACTUATOR: return "DC actuator";
		case DcDevType::SOLENOID:   return "Solenoid";
		case DcDevType::LIGHT:      return "Light";
		case DcDevType::UNDEFINED:  return "---";
		default:                    return "---";
	}
}

static const char* devUsageStr(DevUsage u) {
	switch (u) {
			case DevUsage::TRACT_WHEEL:   return "Tract.Wheel";
			case DevUsage::TRACT_TRACK:   return "Tract.Track";
			case DevUsage::HYD_LINEAR:    return "Hyd.Linear";
			case DevUsage::HYD_ROTARY:    return "Hyd.Rotary";
			case DevUsage::HYD_ASSIST:    return "Hyd.Assist";
			case DevUsage::HYD_PUMP:      return "Hyd.Pump";
			case DevUsage::STEER_SERVO:   return "Steer.Servo";
			case DevUsage::STEER_MOTOR:   return "Steer.Motor";
			case DevUsage::SIG_HORN:      return "Sig.Horn";
			case DevUsage::SIG_LIGHT:     return "Sig.Light";
			case DevUsage::SIG_SOLENOID:  return "Sig.Solenoid";
		case DevUsage::UNDEFINED:     default: return "---";
	}
}


	/// The pins of the DC driver output behind the port of a device, resolved; unset for other kinds, or no port.
static std::optional<DcDrvPins> drvPinsOf(const DcDevice& d) {
	if (d.port == nullptr) return std::nullopt;
	const DcDrvPins* const* drv = std::get_if<const DcDrvPins*>(&d.port->hw);
	return drv ? std::optional<DcDrvPins>(dc_drv_pins_resolved(**drv)) : std::nullopt;
}

	/// The driver model of a device, through its DC driver output; nullptr when it has none.
static const DcDrvModel* modelOf(const DcDevice& d) {
	const std::optional<DcDrvPins> drv = drvPinsOf(d);
	return drv ? drv->driverModel : nullptr;
}

	/// The PWM frequency of a device, from its PWM settings; unset when it has none.
static std::optional<uint32_t> pwmFreqOf(const DcDevice& d) {
	return d.cfg.pwmCfg ? d.cfg.pwmCfg->pwmFreq : std::nullopt;
}

	/// The control pin of a device: its DC driver output, or the first of its direct pins.
static std::optional<uint8_t> ctrlPinOf(const DcDevice& d) {
	if (const std::optional<DcDrvPins> drv = drvPinsOf(d)) return drv->ctrlPin;
	if (d.port == nullptr) return std::nullopt;
	const DirectPins* const* direct = std::get_if<const DirectPins*>(&d.port->hw);
	return (direct && (*direct)->pinCount > 0u) ? std::optional<uint8_t>((*direct)->pins[0]) : std::nullopt;
}


// =============================================================================
// 3. VIEW RENDERER
// =============================================================================

/**
 * @brief Render the DC-driver view: live table (top) + config at init (bottom).
 */
static void render_drv_view() {
	if (!s_bus || !s_mach) return;

	char upt[12];
	fmtUptime(upt, sizeof(upt));

		// --- Live section ---
	dPre();
	dTop();
	{
		char modelStr[48]; modelStr[0] = '\0';
		for (uint8_t i = 0; i < s_mach->dcDevCount; i++) {
			const DcDevice& d = s_mach->dcDev[i];
			const DcDrvModel* model = modelOf(d);
			if (!model || !model->infoName) continue;
			const char* mdl = model->infoName;
			if (strstr(modelStr, mdl)) continue;
			if (modelStr[0]) snprintf(modelStr + strlen(modelStr), sizeof(modelStr) - strlen(modelStr), ", %s", mdl);
			else             snprintf(modelStr, sizeof(modelStr), "%s", mdl);
		}
		char left[64], right[28];
		int lLen = snprintf(left,  sizeof(left),  "  [ DRIVERS ]  %s", modelStr[0] ? modelStr : "---");
		int rLen = snprintf(right, sizeof(right), "uptime: %s  ", upt);
		dLine("%s%*s%s", left, (int)DashInnerW - lLen - rLen, "", right);
	}
	dMid();
	{
		char fwStr[10], bkStr[10];
		if (s_mach->maxFwSpeed.has_value())   snprintf(fwStr, sizeof(fwStr), "%.0f%%", (double)*s_mach->maxFwSpeed);
		else snprintf(fwStr, sizeof(fwStr), "100%%");
		if (s_mach->maxBackSpeed.has_value()) snprintf(bkStr, sizeof(bkStr), "%.0f%%", (double)*s_mach->maxBackSpeed);
		else snprintf(bkStr, sizeof(bkStr), "100%%");
		// The run level is the analog channel RUNLEVEL.
		dLine("  RunLevel: %-12s  DC devices: %u  Max FW: %-6s  Max BK: %s",
		      dashRunLevelStr((RunLevel)combus_get_analog(*s_bus, AnalogComBusID::RUNLEVEL)), s_mach->dcDevCount, fwStr, bkStr);
	}
	dMid();
	dLine("  %-2s  %-32s  %-3s  %-6s  %-5s  %-7s  %s",
	      "ID", "Name", "Ch", "Raw", "Cmd%", "PolInv", "PWM");
	dMid();

	for (uint8_t i = 0; i < s_mach->dcDevCount; i++) {
		const DcDevice& d    = s_mach->dcDev[i];
		const char*     name = d.infoName ? d.infoName : "?";

		char pwmStr[12];
		if (pwmFreqOf(d)) snprintf(pwmStr, sizeof(pwmStr), "%uHz", (unsigned)*pwmFreqOf(d));
		else           snprintf(pwmStr, sizeof(pwmStr), "---");

		if (dev_analog_channel(d.channel).has_value()) {
			uint8_t  chIdx = static_cast<uint8_t>(dev_analog_channel(d.channel).value());
			uint16_t raw   = combus_get_raw_analog(*s_bus, dev_analog_channel(d.channel).value());   // the driver reads it raw
			int16_t  pct   = (d.cfg.signal == DcDrvSignal::PWM_ONE_WAY)
			                 ? dashPctOneway (raw, s_bus->analogBusMaxVal)
			                 : dashPctBipolar(raw, s_bus->analogBusMaxVal);
			dLine("  %2d  %-32.32s  %2u   %6u  %+4d%%  %-7s  %s",
			      d.ID, name, chIdx, raw, pct, dc_dev_inverted(d) ? "INV" : "---", pwmStr);
		} else if (dev_digital_channel(d.channel).has_value()) {
			uint8_t chIdx = static_cast<uint8_t>(dev_digital_channel(d.channel).value());
			bool    on    = s_bus->digitalBus[chIdx].value;
			dLine("  %2d  %-32.32s  d%-2u  %6s  %4s   %-7s  %s",
			      d.ID, name, chIdx, on ? "ON" : "OFF", on ? "100%" : "0%", dc_dev_inverted(d) ? "INV" : "---", "on/off");
		} else {
			dLine("  %2d  %-32.32s  --     --    --%   %-7s  %s  (no channel)",
			      d.ID, name, dc_dev_inverted(d) ? "INV" : "---", pwmStr);
		}
	}

	dBot();
}


// =============================================================================
// 4. DETAIL VIEW RENDERER
// =============================================================================

/**
 * @brief Return the number of DC devices (used as detail item count).
 */
static uint8_t drv_detail_count() {
	return s_mach ? s_mach->dcDevCount : 0;
}

/**
 * @brief Render one pin state line in the driver detail view.
 *
 * @param label           Pin label (e.g. "EN", "SLP") — 5 chars max.
 * @param pin             Optional GPIO number, read through the port of the device.
 * @param polarity        ActiveLevel polarity (Unset = no semantic meaning).
 * @param activeMeaning   Text when pin is at its active electrical level.
 * @param inactiveMeaning Text when pin is at its inactive electrical level.
 */
static void renderPinLine(const char*                   label,
                          const std::optional<uint8_t>& pin,
                          ActiveLevel                   polarity,
                          const char*                   activeMeaning,
                          const char*                   inactiveMeaning) {
	char gpioStr[8], stateStr[6], statusStr[12];
	if (!pin.has_value()) {
		snprintf(gpioStr,   sizeof(gpioStr),   "---");
		snprintf(stateStr,  sizeof(stateStr),  "N/C");
		snprintf(statusStr, sizeof(statusStr), "---");
	} else {
		uint8_t gpio = pin.value();
		uint8_t lvl  = (uint8_t)digitalRead(gpio);
		snprintf(gpioStr,  sizeof(gpioStr),  "%u", gpio);
		snprintf(stateStr, sizeof(stateStr), "%s", lvl ? "HIGH" : "LOW");
		if (polarity == ActiveLevel::Unset) {
			snprintf(statusStr, sizeof(statusStr), "---");
		} else {
			const char* m = (polarity == ActiveLevel::ActiveHigh)
			                ? (lvl ? activeMeaning : inactiveMeaning)
			                : (lvl ? inactiveMeaning : activeMeaning);
			snprintf(statusStr, sizeof(statusStr), "%s", m);
		}
	}
	dLine("  %-5s  %-8s  %-5s  %s", label, gpioStr, stateStr, statusStr);
}

/**
 * @brief Render the per-driver detail view: live state + config at init.
 */
static void render_drv_detail() {
	if (!s_bus || !s_mach) return;
	uint8_t          idx  = dashboard_detail_index();
	if (idx >= s_mach->dcDevCount) return;
	const DcDevice&  d    = s_mach->dcDev[idx];
	const char*      name = d.infoName ? d.infoName : "?";
	char upt[12];
	fmtUptime(upt, sizeof(upt));

	dPre();
	dTop();
	{
		char left[64], right[28];
		int lLen = snprintf(left,  sizeof(left),  "  [ DRIVERS DETAIL ]  #%d - %s", d.ID, name);
		int rLen = snprintf(right, sizeof(right), "uptime: %s  ", upt);
		dLine("%s%*s%s", left, (int)DashInnerW - lLen - rLen, "", right);
	}
	dMid();

		// -- CONFIG AT INIT --
	{
			// Channel + PWM on one line
		char chStr[32];
		if (dev_analog_channel(d.channel).has_value()) {
			uint8_t ch = static_cast<uint8_t>(dev_analog_channel(d.channel).value());
			if (pwmFreqOf(d)) snprintf(chStr, sizeof(chStr), "ch%u @ %u Hz", ch, (unsigned)*pwmFreqOf(d));
			else           snprintf(chStr, sizeof(chStr), "ch%u", ch);
		} else if (dev_digital_channel(d.channel).has_value()) {
			snprintf(chStr, sizeof(chStr), "digital ch%u", static_cast<unsigned>(dev_digital_channel(d.channel).value()));
		} else {
			snprintf(chStr, sizeof(chStr), "---");
		}

			// Config: the other devices that share its instance
		char   cfgStr[48];
		size_t cfgLen = 0u;

		cfgStr[0] = '\0';
		for (uint8_t j = 0; j < s_mach->dcDevCount; j++) {
			if (j == idx || &s_mach->dcDev[j].cfg != &d.cfg) continue;
			cfgLen += snprintf(cfgStr + cfgLen, sizeof(cfgStr) - cfgLen, "%s#%d", cfgLen ? " " : "shared with ", (int)s_mach->dcDev[j].ID);
			if (cfgLen >= sizeof(cfgStr)) break;
		}
		if (cfgLen == 0u) snprintf(cfgStr, sizeof(cfgStr), "its own");

			// Speed limits � merged on one line, fwStr/bkStr not needed

			// Port and driver model
		const char* portName  = (d.port && d.port->infoName) ? d.port->infoName : "---";
		const char* modelName = (modelOf(d) && modelOf(d)->infoName) ? modelOf(d)->infoName : "---";

		dLine("  Device type :  %s",  devTypeStr(d.props.type));
		dLine("  Usage :  %s",        devUsageStr(d.props.usage));
		dLine("  Port :  %s",         portName);
		dLine("  Driver model :  %s", modelName);
		dLine("  Signal :  %s",        drvSignalStr(d.cfg.signal));
		dLine("  Channel :  %s",      chStr);
		dLine("  Config :  %s",       cfgStr);
		dLine("  Max forward/back speed :  %.1f / %.1f %%",
		      (d.cfg.pwmCfg ? d.cfg.pwmCfg->maxFwSpeed : std::nullopt).value_or(100.0f),
		      (d.cfg.pwmCfg ? d.cfg.pwmCfg->maxBackSpeed : std::nullopt).value_or(100.0f));
	}
	dMid();
	dLine("  %-5s  %-8s  %-5s  %s", "Pin", "GPIO", "State", "Status");
	dMid();
	{
		const std::optional<DcDrvPins> drv = drvPinsOf(d);
		const DcDrvModel*   model   = modelOf(d);
		ActiveLevel enPol  = model ? model->enableActiveLevel : ActiveLevel::Unset;
		ActiveLevel slpPol = model ? model->sleepActiveLevel  : ActiveLevel::Unset;
		renderPinLine("EN",  drv ? drv->enPin  : std::optional<uint8_t>{}, enPol,  "ENABLED",  "DISABLED");
		renderPinLine("SLP", drv ? drv->slpPin : std::optional<uint8_t>{}, slpPol, "SLEEPING", "AWAKE");
		renderPinLine("BRK", drv ? drv->brkPin : std::optional<uint8_t>{}, ActiveLevel::Unset, "", "");
		renderPinLine("DIR", drv ? drv->dirPin : std::optional<uint8_t>{}, ActiveLevel::Unset, "", "");
		renderPinLine("CTRL", ctrlPinOf(d),                                ActiveLevel::Unset, "", "");
		renderPinLine("FLT", drv ? drv->fltPin : std::optional<uint8_t>{}, ActiveLevel::Unset, "", "");
	}
	dMid();

		// -- LIVE STATE --
	{
		char cmdStr[8], rawStr[8];
		if (dev_analog_channel(d.channel).has_value()) {
			uint8_t  chIdx = static_cast<uint8_t>(dev_analog_channel(d.channel).value());
			uint16_t raw   = combus_get_raw_analog(*s_bus, dev_analog_channel(d.channel).value());   // the driver reads it raw
			int16_t  pct   = (d.cfg.signal == DcDrvSignal::PWM_ONE_WAY)
			                 ? dashPctOneway (raw, s_bus->analogBusMaxVal)
			                 : dashPctBipolar(raw, s_bus->analogBusMaxVal);
			snprintf(cmdStr, sizeof(cmdStr), "%+4d%%", pct);
			snprintf(rawStr, sizeof(rawStr), "%5u",   raw);
		} else {
			snprintf(cmdStr, sizeof(cmdStr), "  --%");
			snprintf(rawStr, sizeof(rawStr), "   --");
		}
		dLine("  Cmd :  %s  |  Raw :  %s  |  Inverted :  %s",
		      cmdStr, rawStr, dc_dev_inverted(d) ? "INV" : "---");
	}

	dBot();
}


// =============================================================================
// 5. REGISTRATION
// =============================================================================

void dashboard_drv_register(const ComBus* bus, const EnvCfg* mach) {
	s_bus  = bus;
	s_mach = mach;
	dashboard_register_slot('3', "drivers", render_drv_view);
	dashboard_register_detail('3', drv_detail_count, render_drv_detail);
}


#endif // DEBUG_DASHBOARD

// EOF dashboard_drv.cpp
