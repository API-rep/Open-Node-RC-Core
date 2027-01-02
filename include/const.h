/*!****************************************************************************
 * @file  const.h
 * @brief Projects constants definition file
 * This file contain the constants definition used to manage the projet
 * These constants enhance main code structure, maintenance and readability
 * Share it with other deveice of the same project (trailer, light module, sound module ...)
 *******************************************************************************/// 
#pragma once

#include <cstdint>
#define PERCENT_MAX           100   // maximum value in %    


// =============================================================================
// COMBUS CHANNEL TYPE
// =============================================================================

/**
 * @brief Combus analog value resolution
 *
 * @details Changing this alias propagates to all modules relying on ComBus
 *   analog channels.
 *
 *   Standard mapping:
 *   - 0      → minimum
 *   - 32767  → neutral
 *   - 65535  → maximum
 */
using combus_t = uint16_t;

// EOF const.h
