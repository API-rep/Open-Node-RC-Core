/******************************************************************************
 * @file  port_provider.cpp
 * @brief The port providers: the outputs a board gets from outside its controller (a PWM expander).
 *
 * @details The behaviour is in port_provider.h.
 *****************************************************************************/

#include "port_provider.h"



// =============================================================================
// 1. STATE
// =============================================================================

	/// The providers registered, by index.
static const PortProvider* s_providers[kPortProviderMax] = {};



// =============================================================================
// 2. API
// =============================================================================

bool port_provider_register(uint8_t index, const PortProvider& provider)
{
		// Check
	if (index >= kPortProviderMax || s_providers[index] != nullptr || provider.write == nullptr) { return false; }

	s_providers[index] = &provider;
	return true;
}


const PortProvider* port_provider_get(uint8_t index)
{
	return (index < kPortProviderMax) ? s_providers[index] : nullptr;
}


void port_provider_clear()
{
	for (uint8_t i = 0u; i < kPortProviderMax; ++i) { s_providers[i] = nullptr; }
}

// EOF port_provider.cpp
