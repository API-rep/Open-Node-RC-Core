/******************************************************************************
 * @file main.cpp
 * @brief Main execution loop with RunLevel State EnvCfg
 ****************************************************************************/

#include "config/config.h"
#include "init/init.h"
#include "init/early/early_boot.h"            // early_boot(): the fixed tables checked first
#include "system/utils.h"
#include <core/system/debug/logging/debug.h>
#include <core/system/debug/dashboard/dashboard.h>
#include <core/system/output/output_manager.h>
#include <core/system/combus/combus_access.h>
#include <machines/system/chain_runner.h>          // the stack of the chains
#include <core/system/vbat/vbat_sense.h>
#include <core/system/hw/hw_update.h>              // hw_update(): the devices, by their mode for each state
#include <core/system/modules/light/light_render.h>   // light_update(): the lamps (HAS_LIGHT_MODULE)

#include <machines/system/sys_manager.h>
#include <combus_base_ids.h>   // AnalogComBusBaseID / DigitalComBusBaseID


/**
 * @brief Main Setup
 */
void setup() {
  early_boot();     // the early stage: on an error of the config, the board stops here
  machine_init();   // the init: on a conflict, a missing PWM channel or expander, the board stops here
}


/**
 * @brief Main Loop
 */
void loop() {

// =============================================================================
// 1. SYSTEM TICK
// =============================================================================

  sys_manager_update(comBus);

// =============================================================================
// 2. THE CHAINS (always — before the state machine of the run level)
// =============================================================================

  chains_begin(comBus);       // stage 0: snapshot of the previous loop
  chains_body_update(comBus); // stage 2: the body of the chains, at every level (the key, the run level, the sticks)
  chains_sim_update(comBus);  // stage 3: processing then simulation, at the sim level, also in IDLE

// =============================================================================
// 3. RUNLEVEL STATE MACHINE
// =============================================================================

	// --- 1. RunLevel tracking ---
  // lastRunLevel reads the analog channel RUNLEVEL.
  static RunLevel lastRunLevel = RunLevel::NOT_YET_SET;

	// --- 2. RunLevel change detection ---
  RunLevel curRunLevel = (RunLevel)combus_get_analog(comBus, AnalogComBusID::RUNLEVEL);

  bool isNewRunLevel = (curRunLevel != lastRunLevel);
  lastRunLevel = curRunLevel;  // Capture BEFORE switch — prevents mid-loop transitions from masking isNewRunLevel

	// --- 3. The lamps of the board: their level on their outputs, read by their devices just below.
#if defined(HAS_LIGHT_MODULE)
  light_update(comBus);
#endif

	// --- 4. The devices: each takes the mode of its mode for each state, the driven ones get their bus.
	//        Before the switch: both read the same run level (the switch may write the next one).
  hw_update(machine, comBus);

	// --- 5. RunLevel Execution ---
  switch (curRunLevel) {

    // ---------------------------------------------------------
    case RunLevel::IDLE : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=IDLE msg=system_locked_press_TRIANGLE_to_start\n");
      }
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::STARTING : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=STARTING\n");
      }

        // --- 1. Auto-transition to RUNNING ---
        // Write the run level to the analog channel RUNLEVEL.
        combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, static_cast<int32_t>(RunLevel::RUNNING));
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::RUNNING : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=RUNNING\n");
#ifdef PATCH_MOTORS_FORCE_SLEEP
        sys_log_warn("[PATCH] PATCH_MOTORS_FORCE_SLEEP active — all DC drivers forced to sleep\n");
#endif
      }
        // The DC drivers get their bus in hw_update() (the mode for state of a motor: RUNNING DRIVEN).
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::TURNING_OFF : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=TURNING_OFF\n");
      }
        // Auto-transition to IDLE — no shutdown sequence implemented yet (winter 2026).
        // Write the run level to the analog channel RUNLEVEL.
        combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, (uint16_t)RunLevel::IDLE);
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::SLEEPING : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=SLEEPING\n");
      }
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::SHUTDOWN : {
    // ---------------------------------------------------------
      // Hardware safety reaction: the drivers stop, sleep and disable in hw_update()
      // (the mode for state of a motor: SHUTDOWN SLEEP).  Written by the runlevel chain when
      // FAILSAFE_HARD=true; held by it (shutdown_hold): only a reboot leaves it.
      if (isNewRunLevel) {
        sys_log_warn("[SYSTEM][SAFE] reason=failsafe_aggregator action=force_idle_and_lock\n");
      }
      break;
    }

    // ---------------------------------------------------------
    default : {
    // ---------------------------------------------------------
      // A value outside RunLevel (bug, corrupted value) is
      // a hard fault.  Write SHUTDOWN: next cycle runs its reaction, and the
      // runlevel chain (shutdown_hold) keeps it until a reboot.
      sys_log_warn("[SYSTEM][SAFE] reason=unknown_runlevel value=%d action=halt\n", static_cast<int>(curRunLevel));
      combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, (uint16_t)RunLevel::SHUTDOWN);
      break;
    }
  }

// =============================================================================
// 3. SYSTEM TASKS (Output dispatch)
// =============================================================================

	// --- Output dispatch (ComBus TX, …) ---
  output_update(comBus);

	// dashboard_update() removed — handled by dedicated FreeRTOS task on Core 0.
	// See dashboard_start_task() called from dashboard_machine_setup().

} // END OF LOOP

// EOF main.cpp
