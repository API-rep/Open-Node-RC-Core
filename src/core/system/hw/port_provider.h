/******************************************************************************
 * @file  port_provider.h
 * @brief The port providers: the outputs a board gets from outside its controller (a PWM expander).
 *
 * @details The controller has few PWM channels, shared by the motors and the servos.  A board that
 *   needs more outputs (the lamps of a board merging the main board and the aux board) takes them
 *   from a PWM expander, a PCA9685 for example: 16 channels of 12 bits, on I2C.
 *
 *   An expander is an optional module.  At boot, it starts its chip, then registers here as a
 *   provider: a name, and its verb, a level written on one of its channels.  An expander that
 *   cannot start does not register.  The settings of the chip (its I2C address, the PWM frequency
 *   common to its channels) are the business of its module, never of a port.
 *
 *   A port says that it is a channel of an expander by what is behind it (`BoardPort::hw`, a
 *   `PortExpander`): the provider, the channel, and later the settings of one channel that a
 *   chip may need.  The same structure serves any port (board_port.h).
 *
 *   A DC device on a port of an expander never reaches DcMotorCore, PwmBroker nor the register of
 *   the pins: dc_backend writes its level through the provider.  It is one way or on/off (a lamp,
 *   a relay): no direction, no sleep, no enable.
 *
 *   At init, a device whose provider is not registered stops the board (dc_dev_expander_ready()).  The providers
 *   register before the DC drivers are checked (hw_init).  No provider exists yet: the hook only.
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. STRUCTURES
// =============================================================================

/**
 * @brief A port on an expander: which provider, which channel.
 *
 * @details What is behind a port of an expander (`BoardPort::hw`).  Grows with the settings of
 *   one channel that a chip may need; the settings common to the chip stay in its module.
 */

struct PortExpander {
	uint8_t provider;   ///< the index of its provider (port_provider_register)
	uint8_t channel;    ///< its channel on that provider
};


/**
 * @brief A port provider: its name, and its verb.
 */

struct PortProvider {
	const char* infoName;                                  ///< for the logs
	void (*write)(uint8_t channel, float percent);         ///< a level on one of its channels, 0..100 percent
};


	/// The most providers a board registers.
inline constexpr uint8_t kPortProviderMax = 4u;



// =============================================================================
// 2. API
// =============================================================================

/**
 * @brief Register a provider, at boot, once its chip has started.
 *
 * @param index     Its index, the one its ports name (`PortExpander::provider`).
 * @param provider  The provider; kept for the whole run.
 * @return false when the index is out of range, already taken, or the provider has no verb.
 */

bool port_provider_register(uint8_t index, const PortProvider& provider);


/**
 * @brief The provider of an index.
 *
 * @param index  Its index.
 * @return The provider, or nullptr when none is registered there.
 */

const PortProvider* port_provider_get(uint8_t index);


/**
 * @brief Forget every provider (tests only).
 */

void port_provider_clear();

// EOF port_provider.h
