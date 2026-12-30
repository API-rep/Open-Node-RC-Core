/******************************************************************************
 * @file  bridge_out.h
 * @brief A bridge output: one H-bridge of a DC driver, behind a port, and the control lines it shares.
 *
 * @details A DC driver chip drives one or more H-bridges.  Some of its lines belong to one
 *   bridge (its PWM, its direction), others are shared by several bridges (the brake of a group,
 *   enable, sleep, fault): those are described once, in a `BridgeControl`, and each `BridgeOut`
 *   points to its own.  A line is optional only when a driver may lack it.
 *
 *   The pins are those of the controller, by their name (controller::GPIO32).
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <optional>

#include <struct/machines_struct.h>   // DriverModel



// =============================================================================
// 1. STRUCTURES
// =============================================================================

/**
 * @brief The control lines shared by a group of H-bridges, and the model of their driver.
 */

struct BridgeControl {
		// The driver
	const DriverModel* driverModel = nullptr;   ///< the model of its driver chip; nullptr: set by the machine config

		// The shared lines
	std::optional<uint8_t> brkPin;   ///< the brake (decay) of the group
	std::optional<uint8_t> enPin;    ///< enable
	std::optional<uint8_t> slpPin;   ///< sleep
	std::optional<uint8_t> fltPin;   ///< fault, an input
};


/**
 * @brief One H-bridge behind a port: its own lines, and its control lines.
 */

struct BridgeOut {
		// Its control lines
	const BridgeControl* control;    ///< shared with the other bridges of its group

		// Its own lines
	uint8_t                pwmPin;   ///< its PWM
	std::optional<uint8_t> dirPin;   ///< its direction, for a driver driven by PWM and direction
};

// EOF bridge_out.h
