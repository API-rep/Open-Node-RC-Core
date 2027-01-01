/******************************************************************************
 * @file srv_dev.cpp
 * @brief Servo device configuration check and initialization — core.
 *
 * @details Implements checkSrvHwConfig(), run by the early stage, and servoInit().
 *   servoInit() calls the check as its first step, allocates srvDevObj[],
 *   claims each board pin, applies the SrvDevice descriptor
 *   (PWM frequency, tick endpoints, hardware angle range), and de-energizes
 *   each servo (writeMicroseconds(0)) so it coasts at its current mechanical
 *   position until the control loop issues its first command.
 *   The control layer must use goToAtSpeed() for the first move to avoid
 *   a sudden jump when the physical position is unknown.
 ******************************************************************************/

#include "srv_dev.h"
#include <struct/struct.h>
#include <core/system/debug/logging/debug.h>
#include <core/system/hw/board_port.h>   // board_port_problem(), DirectPins

#include <Arduino.h>


// =============================================================================
// 1. SERVO INSTANCE ARRAY
// =============================================================================

ServoCore* srvDevObj = nullptr;


// =============================================================================
// 2. PRIVATE HELPERS
// =============================================================================

/**
 * @brief Allocate the ServoCore object array.
 */
static void allocateServos(uint8_t count)
{
	srvDevObj = new ServoCore[count];
	hw_log_info("    [SRV] Allocated memory for %d servo devices\n", count);
}


// =============================================================================
// 3. CONFIGURATION CHECK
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


// =============================================================================
// 4. INITIALIZATION
// =============================================================================

void servoInit(const EnvCfg& config, PinReg& reg)
{
	hw_log_info("    [SRV] Initializing servo devices...\n");

	  // --- 1. Early-out: no servo devices configured ---
	if (!config.srvDev || config.srvDevCount == 0) {
		hw_log_info("    [SRV] No servo devices to initialize.\n");
		return;
	}

	  // --- 2. Allocate servo objects (the table is checked by the early stage) ---
	allocateServos(config.srvDevCount);

	  // --- 3. Claim pin and configure each servo ---
	for (int i = 0; i < config.srvDevCount; i++) {
		const SrvDevice* dev = &config.srvDev[i];

		  // 3.1 Skip if device has no port mapping.
		const DirectPins* const* direct = (dev->port != nullptr) ? std::get_if<const DirectPins*>(&dev->port->hw) : nullptr;

		if (direct == nullptr || (*direct)->pinCount == 0u) {
			hw_log_warn("      [SRV] WARNING: SRV_%d has no servo port mapping\n", dev->ID);
			continue;
		}

		  // 3.2 Claim pin ownership before touching ServoCore.
		const uint8_t pwmPin = (*direct)->pins[0];
		const char* label    = (dev->infoName != nullptr) ? dev->infoName : "SRV";

		if (!pin_claim(reg, pwmPin, PinOwner::ServoOut, label, false)) {
			hw_log_warn("      [SRV] WARNING: SRV_%d skipped (GPIO%d already claimed)\n",
			            dev->ID, pwmPin);
			continue;
		}

		  // 3.3 Apply descriptor — PWM frequency, tick endpoints, angle range.
		if (dev->cfg.pwmFreq) {
			srvDevObj[i].setPwmFreq(*dev->cfg.pwmFreq);
		}

		if (!srvDevObj[i].setTickDuration(dev->cfg.minUsTick, dev->cfg.maxUsTick)) {
			hw_log_err("      [SRV] ERROR: SRV_%d invariant broken on tick duration (min=%u max=%u)\n",
			           dev->ID, dev->cfg.minUsTick, dev->cfg.maxUsTick);
			continue;
		}

		if (!srvDevObj[i].setHwAngles(dev->cfg.hwAngle.minHwAngle, dev->cfg.hwAngle.maxHwAngle)) {
			hw_log_err("      [SRV] ERROR: SRV_%d invariant broken on hwAngle range (min=%.1f max=%.1f)\n",
			           dev->ID, dev->cfg.hwAngle.minHwAngle, dev->cfg.hwAngle.maxHwAngle);
			continue;
		}

		  // 3.4 Attach to GPIO, then de-energize (no PWM pulse, 0 V output).
		  //     The servo coasts at its current mechanical position — safer than
		  //     any predetermined angle (centre or minimum) because the physical
		  //     position at boot is unknown.
		  //     Contract for the control layer: use goToAtSpeed() for the first
		  //     move so the servo accelerates gently from wherever it rests.
		if (!srvDevObj[i].begin(pwmPin)) {
			hw_log_err("      [SRV] ERROR: SRV_%d begin() failed on GPIO%d\n",
			           dev->ID, pwmPin);
			continue;
		}
    
      // servo disable (coast) at current position until control loop issues first command
		srvDevObj[i].writeMicroseconds(0);

		const std::optional<AnalogComBusID> analog = dev_analog_channel(dev->channel);
		int8_t chId = analog ? static_cast<int8_t>(*analog) : -1;
		hw_log_info("      > SRV_%d attached to pin %d on com channel %d\n",
		            dev->ID, pwmPin, chId);
	}

	hw_log_info("    [SRV] Servo devices initialized\n");
}

// EOF srv_dev.cpp
