/******************************************************************************
 * @file  dc_backend.cpp
 * @brief The backend of the DC devices for hw_update: the modes and the bus, as DC verbs.
 *****************************************************************************/

#include "dc_backend.h"

#include <Arduino.h>                              // map()

#include <core/system/combus/combus_access.h>     // combus_get_raw_analog(), combus_get_analog()
#include <core/system/combus/combus_res.h>        // CbusMaxVal
#include <const.h>                                // PERCENT_MAX



// =============================================================================
// 1. STATE
// =============================================================================

	/// The machine and the verbs given at bind time.
static const EnvCfg*   s_cfg = nullptr;
static const DcDrvOps* s_ops = nullptr;



// =============================================================================
// 2. THE BACKEND
// =============================================================================

/**
 * @brief A DC device enters a mode: the verbs, in the order main() made them.
 */

static void dcEnter(uint8_t idx, HwDevMode mode)
{
		// Check
	if (s_ops == nullptr) { return; }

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
 * @brief A DC device applied from its bus, by the signal it needs.
 *
 * @details
 *   - `ON_OFF`: on (100) when its digital channel is true, or its analog channel above 0; off (0)
 *     otherwise.
 *   - `PWM_ONE_WAY`: the logical value of its analog channel (a channel at zero at its start:
 *     0..CbusMaxVal) on 0..100 percent; a value below 0 is 0.
 *   - any other (a motor): the conversion main() made, the raw bus mapped on −100..+100 percent,
 *     the polarity inversion applied.
 *   A device without a bus is never run.
 */

static void dcApply(uint8_t idx, const ComBus& bus)
{
		// Check
	if (s_ops == nullptr || s_cfg == nullptr || idx >= s_cfg->dcDevCount) { return; }

	const DcDevice& dev = s_cfg->dcDev[idx];

		// On or off
	if (dev.signal == DcDrvSignal::ON_OFF) {
		bool on = false;

		if (dev.digitalChannel.has_value())  { on = bus.digitalBus[static_cast<uint8_t>(dev.digitalChannel.value())].value; }
		else if (dev.comChannel.has_value()) { on = combus_get_analog(bus, dev.comChannel.value()) > 0; }
		else                                 { return; }

		s_ops->run(idx, on ? static_cast<float>(PERCENT_MAX) : 0.0f);
		return;
	}

	if (!dev.comChannel.has_value()) { return; }

		// One way: a level
	if (dev.signal == DcDrvSignal::PWM_ONE_WAY) {
		const int32_t level = combus_get_analog(bus, dev.comChannel.value());
		const int32_t bound = (level < 0) ? 0 : (level > static_cast<int32_t>(CbusMaxVal)) ? static_cast<int32_t>(CbusMaxVal) : level;

		s_ops->run(idx, static_cast<float>(static_cast<int64_t>(bound) * PERCENT_MAX / CbusMaxVal));
		return;
	}

		// Two ways: a motor
	const uint16_t value = combus_get_raw_analog(bus, dev.comChannel.value());
	float          speed = (float)map(value, 0, bus.analogBusMaxVal, -PERCENT_MAX, PERCENT_MAX);

	if (dev.polInv) { speed = -speed; }

	s_ops->run(idx, speed);
}


static const HwBackend kDcBackend = { dcEnter, dcApply };



// =============================================================================
// 3. API
// =============================================================================

const HwBackend& dc_backend(const EnvCfg& config, const DcDrvOps& ops)
{
	s_cfg = &config;
	s_ops = &ops;

	return kDcBackend;
}


/**
 * @brief What is wrong with a DC device, or nullptr.
 *
 * @details In order: its channels, its type against its signal, its signal against its port.
 *   No assumption on the family of the port: only its capability counts.
 */

const char* dc_dev_problem(const DcDevice& dev)
{
	const bool analog  = dev.comChannel.has_value();
	const bool digital = dev.digitalChannel.has_value();

		// 1. The channels: exactly one
	if (analog && digital)   { return "both an analog and a digital channel: exactly one"; }
	if (!analog && !digital) { return "no channel"; }

		// 2. A digital channel only for an on/off device
	if (digital && dev.signal != DcDrvSignal::ON_OFF) { return "a digital channel needs the signal ON_OFF"; }

		// 3. A light is one way or on/off
	if (dev.DevType == DcDevType::LIGHT
	 && dev.signal != DcDrvSignal::PWM_ONE_WAY && dev.signal != DcDrvSignal::ON_OFF) {
		return "a light needs the signal PWM_ONE_WAY or ON_OFF";
	}

		// 4. The signal against the port
	const uint8_t need = portCapOf(dev.signal);

	if (dev.drvPort != nullptr && need != PortCap::NONE && (dev.drvPort->caps & need) == 0u) {
		return "its port cannot deliver its signal";
	}

	return nullptr;
}

// EOF dc_backend.cpp
