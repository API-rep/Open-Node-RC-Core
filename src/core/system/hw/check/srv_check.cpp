/******************************************************************************
 * @file  srv_check.cpp
 * @brief The check of the servos of a machine, before any init.
 *****************************************************************************/

#include "srv_check.h"

#include <core/system/hw/board_port.h>         // board_port_problem(), PortDemand, DirectPins
#include <core/system/hw/dev/dev_channel.h>    // dev_digital_channel()



// =============================================================================
// 1. ONE SERVO
// =============================================================================

/**
 * @brief What is wrong between a servo and its port, or nullptr.
 *
 * @details Steps:
 *   0. its channel: analog; a digital channel is refused for now;
 *   1. a servo without a port is not checked here: its init reports it;
 *   2. what every device asks (board_port_problem): a servo signal, a LOGIC input;
 *   3. what a servo accepts behind its port: direct pins, at least one.
 */

const char* srv_dev_problem(const SrvDevice& dev)
{
		// 0. Its channel
	if (dev_digital_channel(dev.channel)) { return "a servo needs an analog channel"; }

		// 1. Check
	if (dev.port == nullptr) { return nullptr; }

		// 2. What every device asks of its port
	const PortDemand demand = { .portCap = PortCap::SERVO_SIG, .inputPower = SignalPower::LOGIC };
	const char*      shared = board_port_problem(demand, *dev.port);

	if (shared != nullptr) { return shared; }

		// 3. What a servo accepts behind its port
	const DirectPins* const* direct = std::get_if<const DirectPins*>(&dev.port->hw);

	if (direct == nullptr)      { return "a servo needs direct pins"; }
	if ((*direct)->pinCount == 0u) { return "its port has no pin"; }

	return nullptr;
}



// =============================================================================
// 2. THE TABLE
// =============================================================================

/**
 * @brief Check the servos of a machine, before any init.
 *
 * @details Steps, for each servo:
 *   1. its index against its declared ID;
 *   2. its hardware angle range, not empty;
 *   3. its PWM tick window, rational (min > 0 and min < max);
 *   4. its port (srv_dev_problem): a servo signal, LOGIC, on direct pins.
 */

uint8_t checkSrvHwConfig(const EnvCfg& config, const CfgReport& report)
{
	uint8_t problems = 0u;

		// Check
	if (config.srvDev == nullptr || config.srvDevCount == 0) { return 0u; }

	for (int i = 0; i < config.srvDevCount; i++) {
		const SrvDevice& dev  = config.srvDev[i];
		const char*      name = (dev.infoName != nullptr) ? dev.infoName : "?";
		const char*      what[4] = { nullptr, nullptr, nullptr, nullptr };

			// 1. Its index
		if (dev.ID != i) { what[0] = "a servo whose ID is not its index"; }

			// 2. Its angle range
		if (dev.cfg.hwAngle.totalRange() <= 0.0f) { what[1] = "a servo with an empty angle range"; }

			// 3. Its tick window
		if (dev.cfg.minUsTick == 0 || dev.cfg.maxUsTick <= dev.cfg.minUsTick) { what[2] = "a servo with a wrong tick window"; }

			// 4. Its port
		what[3] = srv_dev_problem(dev);

		for (const char* w : what) {
			if (w == nullptr) { continue; }

			if (report.fn) { report.fn(report.ctx, { w, name, nullptr, nullptr, -1 }); }
			++problems;
		}
	}

	return problems;
}

// EOF srv_check.cpp
