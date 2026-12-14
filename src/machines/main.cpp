/******************************************************************************
 * @file main.cpp
 * @brief Main execution loop with RunLevel State EnvCfg
 ****************************************************************************/

#include "config/config.h"
#include "init/init.h"
#include "system/utils.h"
#include <core/system/debug/logging/debug.h>
#include <core/system/debug/dashboard/dashboard.h>
#include <core/system/output/output_manager.h>
#include <core/system/combus/combus_access.h>
#include <core/system/combus/processors/proc_chain.h>
#include <machines/system/chain_runner.h>          // the stack of the chains
#include <core/system/vbat/vbat_sense.h>

#include <machines/system/sys_manager.h>
#include <machines/system/runlevel_manager.h>   // runlevel_after_halt()
#include <combus_base_ids.h>   // AnalogComBusBaseID / DigitalComBusBaseID


/**
 * @brief Main Setup
 */
void setup() {
  machine_init();
}


// =============================================================================
// PERSISTENT SIMULATION STATE
// =============================================================================

/// @brief Timestamp of the last operator activity (analog stick moved or button pressed).
static uint32_t s_lastActivityMs = 0u;

/// RUNNING → IDLE after 2 min of no stick/button input.
static constexpr uint32_t kEngineOffTimeoutMs = 2u  * 60u * 1000u;
/// IDLE → SLEEPING after 15 min in IDLE state (key off).
static constexpr uint32_t kSleepTimeoutMs     = 15u * 60u * 1000u;


/**
 * @brief Main Loop
 */
void loop() {

// =============================================================================
// 1. SYSTEM TICK
// =============================================================================

  sys_manager_update(comBus);

// =============================================================================
// 2. INPUT CHAIN (always — before RunLevel FSM)
// =============================================================================

  chains_begin(comBus);                                                    // stage 0: snapshot of the previous loop
  chains_body_update(comBus);                                              // stage 2: the body of the chains, at every level
  proc_chain_update(machine.inputChain, machine.inputChainCount, comBus);  // the key and the run level
  chains_sim_update(comBus);                                               // stage 3: processing then simulation, at the sim level, also in IDLE

// =============================================================================
// 3. RUNLEVEL STATE MACHINE
// =============================================================================

	// --- 1. RunLevel tracking and timing tokens ---
  // lastRunLevel reads the analog channel RUNLEVEL.
  static RunLevel lastRunLevel = RunLevel::NOT_YET_SET;
  static uint32_t stateTM      = 0;

	// --- 2. RunLevel change detection ---
  RunLevel curRunLevel = (RunLevel)comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::RUNLEVEL)].value;

  // HALT is one-way: whatever the chains wrote over it this loop, only a reboot leaves it.
  if (runlevel_after_halt(lastRunLevel, curRunLevel) != curRunLevel) {
    sys_log_warn("[SYSTEM][SAFE] reason=halt_is_final action=restore_halt wrote=%d\n", static_cast<int>(curRunLevel));
    combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, static_cast<int32_t>(RunLevel::HALT));
    curRunLevel = RunLevel::HALT;
  }

  bool isNewRunLevel = (curRunLevel != lastRunLevel);
  lastRunLevel = curRunLevel;  // Capture BEFORE switch — prevents mid-loop transitions from masking isNewRunLevel

	// --- 3. RunLevel Execution ---
  switch (curRunLevel) {

    // ---------------------------------------------------------
    case RunLevel::IDLE : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
          // --- 1. Run once at startup ---
        sys_log_info("[SYSTEM][STATE] runlevel=IDLE msg=system_locked_press_TRIANGLE_to_start\n");
        stateTM = millis();
        stopAllDcDrivers(machine);
        wakeupAllDcDrivers(machine);
        disableAllDcDrivers(machine);
      }

        // --- 2. Sleep timeout: prolonged idle (key inactive) → SLEEPING ---
      const bool keyActive = comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::KEY_ACTIVE)].value;
      if (!keyActive && (millis() - stateTM >= kSleepTimeoutMs)) {
          sys_log_info("[SYSTEM][EVENT] reason=sleep_timeout action=enter_SLEEPING\n");
          // Write the run level to the analog channel RUNLEVEL.
          combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, (uint16_t)RunLevel::SLEEPING);
      }
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::STARTING : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=STARTING\n");
        stateTM = millis();
        stopAllDcDrivers(machine);
        wakeupAllDcDrivers(machine);
        enableAllDcDrivers(machine);
      }

        // --- 1. Auto-transition to RUNNING ---
        // Write the run level to the analog channel RUNLEVEL.
        combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, (uint16_t)RunLevel::RUNNING);
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::RUNNING : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=RUNNING\n");
        stateTM          = millis();
        s_lastActivityMs = millis();   // reset idle countdown on each RUNNING entry
        stopAllDcDrivers(machine);
#ifdef PATCH_MOTORS_FORCE_SLEEP
        sys_log_warn("[PATCH] PATCH_MOTORS_FORCE_SLEEP active — all DC drivers forced to sleep\n");
        sleepAllDcDrivers(machine);
        disableAllDcDrivers(machine);
#else
        wakeupAllDcDrivers(machine);
        enableAllDcDrivers(machine);
#endif
      }

        // --- 0.5. Idle timeout: no stick/button input for kEngineOffTimeoutMs → IDLE ---
      {
        const int32_t kIdleBand = static_cast<int32_t>(CbusNeutral) / 20;  // ±5 % threshold
        // Each type of channel has its own 0-based
        // counter, so CH_COUNT is the exact count per type — no
        // subtraction needed.
        constexpr uint8_t kBaseAnalogCount =
            static_cast<uint8_t>(AnalogComBusBaseID::CH_COUNT);
        constexpr uint8_t kBaseDigitalCount =
            static_cast<uint8_t>(DigitalComBusBaseID::CH_COUNT);
        bool active = false;
        for (uint8_t i = 0; i < kBaseAnalogCount && !active; i++) {
            const int32_t off = static_cast<int32_t>(comBus.analogBus[i].value) - static_cast<int32_t>(CbusNeutral);
            if (off > kIdleBand || off < -kIdleBand) active = true;
        }
        for (uint8_t i = 0; i < kBaseDigitalCount && !active; i++) {
            if (comBus.digitalBus[i].value) active = true;
        }
        if (active) s_lastActivityMs = millis();
        if (millis() - s_lastActivityMs >= kEngineOffTimeoutMs) {
            sys_log_info("[SYSTEM][EVENT] reason=idle_timeout action=enter_IDLE\n");
            // Write the run level to the analog channel RUNLEVEL.
            combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, (uint16_t)RunLevel::IDLE);
            break;
        }
      }

        // --- 1. Process DC Drivers ---
      for (int i = 0; i < machine.dcDevCount; i++) {
        uint8_t  chIdx    = static_cast<uint8_t>(machine.dcDev[i].comChannel.value());
        uint16_t busVal   = comBus.analogBus[chIdx].value;  ///< read-only — ComBus is never modified here

        uint16_t motorCmd = busVal;   // link health is monitored by FAILSAFE_SOFT, not here

#ifndef PATCH_MOTORS_FORCE_SLEEP
        float finalSpeed = (float)map(motorCmd, 0, comBus.analogBusMaxVal, -PERCENT_MAX, PERCENT_MAX);
        if (machine.dcDev[i].polInv) finalSpeed = -finalSpeed;
        dcDevObj[i].runAtSpeed(finalSpeed);
#endif
      }

      break;
    }

    // ---------------------------------------------------------
    case RunLevel::TURNING_OFF : {
    // ---------------------------------------------------------
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=TURNING_OFF\n");
        stateTM = millis();
        stopAllDcDrivers(machine);
        wakeupAllDcDrivers(machine);
        disableAllDcDrivers(machine);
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
        stateTM = millis();
        stopAllDcDrivers(machine);
        sleepAllDcDrivers(machine);
        disableAllDcDrivers(machine);
      }
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::HALT : {
    // ---------------------------------------------------------
      // Hardware safety reaction: stop, sleep and disable the drivers.
      // Written by the `cb_runlevel_fn` instance of runlevelProcs[] when
      // FAILSAFE_HARD=true.  isNewRunLevel keeps the sequence from running
      // again every cycle while FAILSAFE_HARD stays asserted.  HALT is held
      // by the runlevel chain (halt_hold): only a reboot leaves it.
      if (isNewRunLevel) {
        sys_log_warn("[SYSTEM][SAFE] reason=failsafe_aggregator action=force_idle_and_lock\n");
        stopAllDcDrivers(machine);
        sleepAllDcDrivers(machine);
        disableAllDcDrivers(machine);
      }
      break;
    }

    // ---------------------------------------------------------
    case RunLevel::RESET : {
    // ---------------------------------------------------------
      // Nobody writes RESET yet: its behaviour is still to be defined.
      // The case only keeps it out of `default` (which would HALT).
      if (isNewRunLevel) {
        sys_log_info("[SYSTEM][STATE] runlevel=RESET\n");
        stateTM = millis();
      }
      break;
    }

    // ---------------------------------------------------------
    default : {
    // ---------------------------------------------------------
      // A value outside RunLevel (bug, corrupted value) is
      // a hard fault.  Write HALT: next cycle runs its reaction, and the
      // runlevel chain (halt_hold) keeps it until a reboot.
      sys_log_warn("[SYSTEM][SAFE] reason=unknown_runlevel value=%d action=halt\n", static_cast<int>(curRunLevel));
      combus_set_analog(comBus, AnalogComBusID::RUNLEVEL, (uint16_t)RunLevel::HALT);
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
