/******************************************************************************
 * @file  dc_backend.cpp
 * @brief The backend of the DC devices for hw_update: the modes and the bus, as DC verbs.
 *****************************************************************************/

#include "dc_backend.h"

#include <Arduino.h>                              // map()

#include <core/system/combus/combus_access.h>     // combus_get_raw_analog()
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
 * @brief A DC device applied from its bus: the conversion main() made.
 *
 * @details The bus read raw, mapped on −100..+100 percent, the polarity inversion applied.  A
 *   device without a bus is never run.
 */

static void dcApply(uint8_t idx, const ComBus& bus)
{
		// Check
	if (s_ops == nullptr || s_cfg == nullptr || idx >= s_cfg->dcDevCount) { return; }

	const DcDevice& dev = s_cfg->dcDev[idx];

	if (!dev.comChannel.has_value()) { return; }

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

// EOF dc_backend.cpp
