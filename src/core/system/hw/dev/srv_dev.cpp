/******************************************************************************
 * @file srv_dev.cpp
 * @brief Servo device configuration check and initialization — core.
 *
 * @details Implements checkSrvHwConfig() and servoInit().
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


bool checkSrvHwConfig(const EnvCfg& config)
{
	hw_log_info("  [SRV] Servos config check...");
	bool hasError = false;

	  // 1. Early-out: no servo devices declared.
	if (!config.srvDev || config.srvDevCount == 0) {
		hw_log_info(" (none)\n");
		return false;
	}

	  // 2. Iterate every declared servo device and apply validation rules.
	for (int i = 0; i < config.srvDevCount; i++) {
		const SrvDevice* dev = &config.srvDev[i];

		  // 2.1 Array index must match the declared device ID.
		if (dev->ID != i) {
			hw_log_err("\n      [SRV] CONFIG ERROR: Servo index [%d] mismatch with srvID (%d)\n",
			           i, dev->ID);
			hasError = true;
		}

		  // 2.2 Hardware angle range must be non-zero.
		const SrvHwAngle& ang = dev->srvCfg.hwAngle;
		if (ang.totalRange() <= 0.0f) {
			hw_log_err("\n      [SRV] CONFIG ERROR: SRV_%d hwAngle invalid range (min=%.1f max=%.1f)\n",
			           dev->ID, ang.minHwAngle, ang.maxHwAngle);
			hasError = true;
		}

		  // 2.3 PWM tick window must be rational (min > 0 and min < max).
		if (dev->srvCfg.minUsTick == 0 || dev->srvCfg.maxUsTick <= dev->srvCfg.minUsTick) {
			hw_log_err("\n      [SRV] CONFIG ERROR: SRV_%d usTick invalid (min=%u max=%u)\n",
			           dev->ID, dev->srvCfg.minUsTick, dev->srvCfg.maxUsTick);
			hasError = true;
		}

		  // 2.4 Its port: a servo signal, LOGIC, on direct pins.
		const char* problem = srv_dev_problem(*dev);

		if (problem != nullptr) {
			hw_log_err("\n      [SRV] CONFIG ERROR: SRV_%d (%s): %s\n",
			           dev->ID, dev->infoName ? dev->infoName : "?", problem);
			hasError = true;
		}
	}

	if (!hasError) {
		hw_log_info(" OK\n");
	}

	return hasError;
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

	  // --- 2. Config coherence check ---
	if (checkSrvHwConfig(config)) {
		hw_log_err("    [SRV] FATAL: Invalid servo configuration — init aborted\n");
		return;
	}

	  // --- 3. Allocate servo objects ---
	allocateServos(config.srvDevCount);

	  // --- 4. Claim pin and configure each servo ---
	for (int i = 0; i < config.srvDevCount; i++) {
		const SrvDevice* dev = &config.srvDev[i];

		  // 4.1 Skip if device has no port mapping.
		const DirectPins* const* direct = (dev->port != nullptr) ? std::get_if<const DirectPins*>(&dev->port->hw) : nullptr;

		if (direct == nullptr || (*direct)->pinCount == 0u) {
			hw_log_warn("      [SRV] WARNING: SRV_%d has no servo port mapping\n", dev->ID);
			continue;
		}

		  // 4.2 Claim pin ownership before touching ServoCore.
		const uint8_t pwmPin = (*direct)->pins[0];
		const char* label    = (dev->infoName != nullptr) ? dev->infoName : "SRV";

		if (!pin_claim(reg, pwmPin, PinOwner::ServoOut, label, false)) {
			hw_log_warn("      [SRV] WARNING: SRV_%d skipped (GPIO%d already claimed)\n",
			            dev->ID, pwmPin);
			continue;
		}

		  // 4.3 Apply descriptor — PWM frequency, tick endpoints, angle range.
		if (dev->srvCfg.pwmFreq) {
			srvDevObj[i].setPwmFreq(*dev->srvCfg.pwmFreq);
		}

		if (!srvDevObj[i].setTickDuration(dev->srvCfg.minUsTick, dev->srvCfg.maxUsTick)) {
			hw_log_err("      [SRV] ERROR: SRV_%d invariant broken on tick duration (min=%u max=%u)\n",
			           dev->ID, dev->srvCfg.minUsTick, dev->srvCfg.maxUsTick);
			continue;
		}

		if (!srvDevObj[i].setHwAngles(dev->srvCfg.hwAngle.minHwAngle, dev->srvCfg.hwAngle.maxHwAngle)) {
			hw_log_err("      [SRV] ERROR: SRV_%d invariant broken on hwAngle range (min=%.1f max=%.1f)\n",
			           dev->ID, dev->srvCfg.hwAngle.minHwAngle, dev->srvCfg.hwAngle.maxHwAngle);
			continue;
		}

		  // 4.4 Attach to GPIO, then de-energize (no PWM pulse, 0 V output).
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
