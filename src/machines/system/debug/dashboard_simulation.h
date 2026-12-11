/******************************************************************************
 * @file dashboard_simulation.h
 * @brief ANSI terminal dashboard â the chains that run (view 6).
 *
 * @details Main view: the level (minimal or simulation) and the chains that run, input
 *   stage then machine stage â channels of their ends with live values, and steps.
 *   Detail sub-view: one chain, live ends and its steps (bypass condition, ramp
 *   parameters...).
 *   Compiled only when -D DEBUG_DASHBOARD is set.
 *****************************************************************************/
#pragma once

#ifdef DEBUG_DASHBOARD

#include <stdint.h>
#include <core/system/combus/combus_defs.h>
#include <struct/machines_struct.h>

/**
 * @brief Register the simulation view slot with the core dashboard.
 *
 * @details Stores data pointers and calls dashboard_register_slot('6', ...).
 *   Must be called from dashboard_machine_setup() after dashboard_setup().
 *
 * @param bus   Pointer to the active ComBus instance.
 * @param mach  Pointer to the EnvCfg config.
 */
void dashboard_simulation_register(const ComBus* bus, const EnvCfg* mach);

#else // !DEBUG_DASHBOARD
inline void dashboard_simulation_register(const void*, const void*) {}
#endif // DEBUG_DASHBOARD

// EOF dashboard_simulation.h
