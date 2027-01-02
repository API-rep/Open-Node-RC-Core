/******************************************************************************
 * @file  dc_backend.cpp
 * @brief The backend of the DC devices for hw_update: the modes and the bus, as DC verbs.
 *****************************************************************************/

#include "dc_backend.h"

#include <Arduino.h>                              // map()

#include <core/system/combus/combus_access.h>     // combus_get_raw_analog(), combus_get_analog()
#include <core/system/combus/combus_res.h>        // CbusMaxVal
#include <core/system/hw/port_provider.h>         // port_provider_get()
#include <const.h>                                // PERCENT_MAX



// =============================================================================
// 1. STATE
// =============================================================================

	/// The machine and the verbs given at bind time.
static const EnvCfg*   s_cfg = nullptr;
static const DcDrvOps* s_ops = nullptr;



// =============================================================================
// 2. THE PORTS OF AN EXPANDER
// =============================================================================

	/// The device is on a port of an expander: its outputs come from a port provider.
static bool onExpander(const DcDevice& dev)
{
	return dev.port != nullptr && std::holds_alternative<const PortExpander*>(dev.port->hw);
}


/**
 * @brief A level on the channel of an expander, through its provider.
 *
 * @details An on/off device inverted (dc_dev_inverted(): its mounting, exclusive or its port) is
 *   active low: its level is inverted.  A provider that is not registered writes nothing (its init stops the board first: dc_dev_expander_ready).
 *
 * @param dev      The device, on a port of an expander.
 * @param percent  Its level, 0..100.
 */

static void writeExpander(const DcDevice& dev, float percent)
{
	const PortExpander& exp      = *std::get<const PortExpander*>(dev.port->hw);
	const PortProvider* provider = port_provider_get(exp.provider);

		// Check
	if (provider == nullptr) { return; }

	const bool  inverted = (std::holds_alternative<DcOnOffCfg>(dev.cfg) && dc_dev_inverted(dev));
	const float level    = inverted ? static_cast<float>(PERCENT_MAX) - percent : percent;

	provider->write(exp.channel, level);
}


/**
 * @brief A device runs at a speed: through its provider on an expander, else by the verbs.
 */

static void runDevice(uint8_t idx, const DcDevice& dev, float speed)
{
	if (onExpander(dev)) { writeExpander(dev, speed); return; }

	s_ops->run(idx, speed);
}



// =============================================================================
// 3. THE BACKEND
// =============================================================================

/**
 * @brief A DC device enters a mode: the verbs, in the order main() made them.
 *
 * @details A device on an expander has no direction, no sleep, no enable: in every mode it is
 *   stopped, its level at 0, until it is applied from its bus.
 */

static void dcEnter(uint8_t idx, HwDevMode mode)
{
		// Check
	if (s_ops == nullptr) { return; }

		// A device on an expander: stopped
	if (s_cfg != nullptr && idx < s_cfg->dcDevCount && onExpander(s_cfg->dcDev[idx])) {
		writeExpander(s_cfg->dcDev[idx], 0.0f);
		return;
	}

	s_ops->stop(idx);

	switch (mode) {
		case HwDevMode::SLEEP:
			s_ops->sleep(idx);
			s_ops->disable(idx);
			break;

		case HwDevMode::STANDBY:
			s_ops->wakeup(idx);
			s_ops->disable(idx);
			break;

		case HwDevMode::ARMED:
		case HwDevMode::DRIVEN:
		default:
			s_ops->wakeup(idx);
			s_ops->enable(idx);
			break;
	}
}


/**
 * @brief A DC device applied from its bus, by the kind of its config.
 *
 * @details
 *   - on/off (`DcOnOffCfg`): on (100) when its digital channel is true, or its analog channel
 *     above 0; off (0) otherwise.
 *   - a level (`DcOneWayCfg`): the logical value of its analog channel (a channel at zero at its
 *     start: 0..CbusMaxVal) on 0..100 percent; a value below 0 is 0.
 *   - a motor (`DcTwoWayCfg`): the conversion main() made, the raw bus mapped on −100..+100
 *     percent, its inversion applied (dc_dev_inverted()).
 *   Any other kind (unset, an ESC) is never run: refused at boot.  A device without a bus is
 *   never run.
 */

static void dcApply(uint8_t idx, const ComBus& bus)
{
		// Check
	if (s_ops == nullptr || s_cfg == nullptr || idx >= s_cfg->dcDevCount) { return; }

	const DcDevice& dev = s_cfg->dcDev[idx];

		// On or off
	if (std::holds_alternative<DcOnOffCfg>(dev.cfg)) {
		bool on = false;

		const std::optional<DigitalComBusID> digital = dev_digital_channel(dev.channel);
		const std::optional<AnalogComBusID>  analog  = dev_analog_channel(dev.channel);

		if (digital)     { on = bus.digitalBus[static_cast<uint8_t>(*digital)].value; }
		else if (analog) { on = combus_get_analog(bus, *analog) > 0; }
		else             { return; }

		runDevice(idx, dev, on ? static_cast<float>(PERCENT_MAX) : 0.0f);
		return;
	}

	const std::optional<AnalogComBusID> analog = dev_analog_channel(dev.channel);

	if (!analog) { return; }

		// One way: a level
	if (std::holds_alternative<DcOneWayCfg>(dev.cfg)) {
		const int32_t level = combus_get_analog(bus, *analog);
		const int32_t bound = (level < 0) ? 0 : (level > static_cast<int32_t>(CbusMaxVal)) ? static_cast<int32_t>(CbusMaxVal) : level;

		runDevice(idx, dev, static_cast<float>(static_cast<int64_t>(bound) * PERCENT_MAX / CbusMaxVal));
		return;
	}

		// Two ways: a motor; any other kind is never run
	if (!std::holds_alternative<DcTwoWayCfg>(dev.cfg)) { return; }

	const uint16_t value = combus_get_raw_analog(bus, *analog);
	float          speed = (float)map(value, 0, bus.analogBusMaxVal, -PERCENT_MAX, PERCENT_MAX);

	if (dc_dev_inverted(dev)) { speed = -speed; }

	runDevice(idx, dev, speed);
}


static const HwBackend kDcBackend = { dcEnter, dcApply };



// =============================================================================
// 4. API
// =============================================================================

const HwBackend& dc_backend(const EnvCfg& config, const DcDrvOps& ops)
{
	s_cfg = &config;
	s_ops = &ops;

	return kDcBackend;
}


/**
 * @brief Whether the expander of a device is registered: a fact of the init, not of the config.
 *
 * @details A device that is not on an expander is always ready.
 */

bool dc_dev_expander_ready(const DcDevice& dev)
{
		// Check
	if (dev.port == nullptr) { return true; }

	const PortExpander* const* exp = std::get_if<const PortExpander*>(&dev.port->hw);

	return exp == nullptr || *exp == nullptr || port_provider_get((*exp)->provider) != nullptr;
}

// EOF dc_backend.cpp
