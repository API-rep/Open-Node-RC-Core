/******************************************************************************
 * @file  hw_update.cpp
 * @brief The devices of the machine, applied once per loop, each by its mode for each state.
 *****************************************************************************/

#include "hw_update.h"

#include <core/system/combus/combus_access.h>     // combus_get_analog()



// =============================================================================
// 1. STATE
// =============================================================================

	/// The backends given at boot.
static HwBackends s_backends;

	/// The run level of the previous loop: a change of it enters the modes.
static RunLevel s_lastLevel = RunLevel::NOT_YET_SET;



// =============================================================================
// 2. API
// =============================================================================

const HwModeForState& hw_dc_mode_for_state(DcDevType type)
{
	return (type == DcDevType::LIGHT) ? kHwLightModeForState : kHwMotorModeForState;
}


const HwModeForState& hw_dc_mode_for_state_of(const DcDevice& dev)
{
	return (dev.spec.modeForState != nullptr) ? *dev.spec.modeForState : hw_dc_mode_for_state(dev.spec.type);
}


/**
 * @brief Boot: every device enters `SLEEP`.
 *
 * @details In order: keep the backends, forget the run level (the first loop enters its modes),
 *   then every DC device enters `SLEEP`, as init.cpp did before this module.
 */

void hw_update_init(const EnvCfg& config, const HwBackends& backends)
{
	s_backends  = backends;
	s_lastLevel = RunLevel::NOT_YET_SET;

		// Check
	if (s_backends.dc == nullptr || config.dcDev == nullptr) { return; }

	for (uint8_t i = 0u; i < config.dcDevCount; ++i) {
		s_backends.dc->enter(i, HwDevMode::SLEEP);
	}
}


/**
 * @brief Once per loop.
 *
 * @details In order:
 *   1. The run level, and whether it is new.  A value outside the enumeration changes
 *      nothing: main() turns it into SHUTDOWN, entered on the next loop.
 *   2. A new run level: every device enters the mode its mode for state gives.
 *   3. Every device in `DRIVEN` is applied from its bus, by its backend.
 */

void hw_update(const EnvCfg& config, const ComBus& bus)
{
		// 1. The run level
	const int32_t  raw   = combus_get_analog(bus, AnalogComBusID::RUNLEVEL);
	const RunLevel level = static_cast<RunLevel>(raw);
	const bool     known = (raw >= 0 && raw < static_cast<int32_t>(kHwRunLevelCount));
	const bool     isNew = (level != s_lastLevel);

	s_lastLevel = level;

		// Check
	if (!known || s_backends.dc == nullptr || config.dcDev == nullptr) { return; }

	const uint8_t at = static_cast<uint8_t>(raw);

		// 2. A new run level: enter the modes
	if (isNew) {
		for (uint8_t i = 0u; i < config.dcDevCount; ++i) {
			s_backends.dc->enter(i, hw_dc_mode_for_state_of(config.dcDev[i]).mode[at]);
		}
	}

		// 3. The devices driven from their bus
	for (uint8_t i = 0u; i < config.dcDevCount; ++i) {
		if (hw_dc_mode_for_state_of(config.dcDev[i]).mode[at] == HwDevMode::DRIVEN) {
			s_backends.dc->apply(i, bus);
		}
	}
}

// EOF hw_update.cpp
