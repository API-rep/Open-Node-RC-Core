/******************************************************************************
 * @file  dc_check.cpp
 * @brief The check of the DC devices of a machine, before any init.
 *****************************************************************************/

#include "dc_check.h"

#include <core/system/hw/board_port.h>         // board_port_problem(), PortDemand
#include <core/system/hw/dev/dc/dc_device.h>      // dc_cfg_port_cap(), dc_dev_inverted()
#include <core/system/hw/dev/dev_channel.h>    // dev_channel_unset(), dev_digital_channel()



// =============================================================================
// 1. ONE DEVICE
// =============================================================================

/**
 * @brief What is wrong with a DC device, or nullptr.
 *
 * @details In order: its channel, its kind of signal, its type against its signal, its
 *   inversion, then its port: what every device asks (board_port_problem), then what a DC device
 *   accepts behind a port, by its kind.  A device without a port is not checked here: its init reports it.
 */

const char* dc_dev_problem(const DcDevice& dev)
{
	const bool digital = dev_digital_channel(dev.channel).has_value();

		// 1. A channel: one by construction, unset is refused
	if (dev_channel_unset(dev.channel)) { return "no channel"; }

	const bool onOff  = std::holds_alternative<DcOnOffCfg>(dev.cfg);
	const bool oneWay = std::holds_alternative<DcOneWayCfg>(dev.cfg);

		// 2. A kind of signal: unset is refused; an ESC is not handled yet (the cleanup, step (e))
	if (std::holds_alternative<DcUnsetSignal>(dev.cfg)) { return "no signal"; }
	if (std::holds_alternative<DcServoSigCfg>(dev.cfg)) { return "an ESC on a servo signal is not handled yet"; }

		// 3. A digital channel only for an on/off device
	if (digital && !onOff) { return "a digital channel needs an on/off signal"; }

		// 4. A light is one way or on/off
	if (dev.spec.type == DcDevType::LIGHT && !oneWay && !onOff) { return "a light needs a level or an on/off signal"; }

		// 5. A level is never inverted: stopped, its PWM at 0, it would be fully on
	if (oneWay && dc_dev_inverted(dev)) { return "an inverted level is not handled yet"; }

		// Check
	if (dev.port == nullptr) { return nullptr; }

		// 6. What every device asks of its port: the capability, the nature of its input
	const PortDemand demand = { .portCap = dc_cfg_port_cap(dev.cfg), .inputPower = dev.spec.inputPower };
	const char*      shared = board_port_problem(demand, *dev.port);

	if (shared != nullptr) { return shared; }

		// 7. What a DC device accepts behind its port, by its kind
	const bool oneWayOrOnOff = oneWay || onOff;

	if (const DirectPins* const* direct = std::get_if<const DirectPins*>(&dev.port->hw)) {
		if (!oneWayOrOnOff)        { return "direct pins deliver one way or on/off only"; }
		if ((*direct)->pinCount == 0u) { return "its port has no pin"; }
	}

	if (std::holds_alternative<const PortExpander*>(dev.port->hw)) {
		if (!oneWayOrOnOff) { return "an expander port delivers one way or on/off only"; }
	}

	return nullptr;
}



// =============================================================================
// 2. THE TABLE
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

// EOF dc_check.cpp
