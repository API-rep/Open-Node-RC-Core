/*!****************************************************************************
 * @file  key_runlevel_config.h
 * @brief INPUT key chain: cfg, state, proc array (default config of the run-level module).
 *
 * @details Private include — included only from proc_config.cpp.
 *   Context provided by umbrella (do not include standalone):
 *     CbBtnCfg, CbBtnState, CbBtnTrigger, CbTimeoutCfg, CbTimeoutState, CbRunlevelReleaseCfg,
 *     CbProc, cb_btn_push_fn, cb_timeout_fn, cb_runlevel_release_fn, DigitalComBusID, comBus.
 *
 *   Chain function: KEY_BTN → [key_on, key_off | idle_timeout, key_release] → KEY_ACTIVE.
 *   In:  KEY_BTN, an impulse: the button as the source sends it (pressed / released), no state.
 *        The machine keeps the state: the remote stores none.
 *   Out: KEY_ACTIVE (the lever: a request to run, 1 = run).  The runlevel chain
 *        (runlevel_config.h) only reads the lever.
 *
 *   The chain has two parts, in this order:
 *
 *   A. BUTTON PRE-PROCESSING — what the pilot does with the button (the gesture).
 *     1  key_on:       short press (holdMs=0, ON_PRESS) → KEY_ACTIVE = 1 on the press-down.
 *     2  key_off:      long press (holdMs=3000, ON_PRESS) → KEY_ACTIVE = 0 once held 3 s.
 *     Both claim the chain when they fire, so the press that starts the machine is not
 *     consumed by key_release in its own cycle.
 *
 *   B. REACTIONS — what the machine does with the request (no button here).
 *     3  idle_timeout: inCh = INPUTS_SAFE_INIT.  TIMER (cb_timeout_fn).  Gated by `-D HAS_REMOTE`.
 *                      The key on and every input of the operator at rest for the time of its
 *                      config (2 min) → KEY_ACTIVE = 0: the pilot has "cut the contact", and the
 *                      runlevel chain turns it into TURNING_OFF, then IDLE.  An input that moves
 *                      restarts the time.  INPUTS_SAFE_INIT is the list of the inputs that matter
 *                      for safety (safeAtInit): the notion is the one of the core.
 *     4  key_release:  inCh = RUNLEVEL.  RELEASE (cb_runlevel_release_fn).
 *                      The machine IDLE, SLEEPING or SHUTDOWN → KEY_ACTIVE = 0: the request is
 *                      consumed, and a new press makes a new edge (after a delay, a soft fault
 *                      or a refused start).
 *
 *   See doc/WIP - RunLevel manager.md, sections 6 and 7.
 *******************************************************************************
 */
#pragma once

#if defined(HAS_IGNIT_KEY)  // this machine has a physical ignition key (KEY_BTN → KEY_ACTIVE chain).

// =============================================================================
// A. BUTTON PRE-PROCESSING  (the gesture: short press, long press)
// =============================================================================

  ///  key_on — short press: fires on the press-down → KEY_ACTIVE = 1.
static constexpr CbBtnCfg kKeyOnCfg {
    .bound   = 1u,
    .holdMs  = 0u,                    ///< Fires on press-down.
    .trigger = CbBtnTrigger::ON_PRESS,
};

  ///  key_off — long press: fires once held 3 s → KEY_ACTIVE = 0.
static constexpr CbBtnCfg kKeyOffCfg {
    .bound   = 0u,
    .holdMs  = 3000u,                 ///< 3 s continuous hold → shutdown.
    .trigger = CbBtnTrigger::ON_PRESS,
};

  //  The memories of the two gestures.
static CbBtnState gKeyOnState  {};
static CbBtnState gKeyOffState {};


// =============================================================================
// B. REACTIONS  (what the machine does with the request)
// =============================================================================

#if defined(HAS_REMOTE)
  ///  idle_timeout — the key on and every input of the operator at rest for 2 min → KEY_ACTIVE = 0.
  ///  No `from`: the key is on only while the machine starts or runs; at 0 nothing counts.
static constexpr CbTimeoutCfg kKeyIdleTimeoutCfg {
    .timeoutMs = 2u * 60u * 1000u,
    .to        = 0,
};

  //  idle_timeout window — the time the inputs have been at rest while the key is on.
static CbTimeoutState gIdleTimeoutState {};
#endif  // HAS_REMOTE

  ///  key_release — the request is consumed while the machine is IDLE, SLEEPING or SHUTDOWN.
static constexpr CbRunlevelReleaseCfg kKeyReleaseCfg {
    .levels = static_cast<uint16_t>((1u << static_cast<uint8_t>(RunLevel::IDLE))
                                  | (1u << static_cast<uint8_t>(RunLevel::SLEEPING))
                                  | (1u << static_cast<uint8_t>(RunLevel::SHUTDOWN))),
};


// =============================================================================
// PROC ARRAY  (pre-processing first, then the reactions)
// =============================================================================

/**
 * @brief  Key chain proc array.
 * @details Steps:
 *   A. button pre-processing
 *     1  key_on       : short press → KEY_ACTIVE = 1.  Once per press (repeat-guarded).
 *     2  key_off      : long press (3 s) → KEY_ACTIVE = 0.  Fires before the release.
 *   B. reactions
 *     3  idle_timeout : TIMER — the inputs at rest for the time of its config → KEY_ACTIVE = 0.
 *     4  key_release  : the machine is IDLE, SLEEPING or SHUTDOWN → KEY_ACTIVE = 0 (the request is consumed).
 */
static CbProc kKeyRunlevelProcs[] = {

    // --- A. BUTTON PRE-PROCESSING ---------------------------------------------

      // 1. key_on — short press → KEY_ACTIVE = 1.  Once per press (repeat-guarded).
    { .name  = "key_on",
      .inCh  = DigitalComBusID::KEY_BTN,
      .fn    = cb_btn_push_fn,
      .cfg   = &kKeyOnCfg,
      .state = &gKeyOnState,
    },
      // 2. key_off — long press (3 s) → KEY_ACTIVE = 0.
    { .name  = "key_off",
      .inCh  = DigitalComBusID::KEY_BTN,
      .fn    = cb_btn_push_fn,
      .cfg   = &kKeyOffCfg,
      .state = &gKeyOffState,
    },

    // --- B. REACTIONS -----------------------------------------------------------

#if defined(HAS_REMOTE)
      // 3. idle_timeout — the inputs at rest for the time of its config → KEY_ACTIVE = 0 (the pilot cuts the contact).
    { .name  = "idle_timeout",
      .inCh  = DigitalComBusID::INPUTS_SAFE_INIT,
      .fn    = cb_timeout_fn,
      .cfg   = &kKeyIdleTimeoutCfg,
      .state = &gIdleTimeoutState,
    },
#endif
      // 4. key_release — the machine is IDLE, SLEEPING or SHUTDOWN → KEY_ACTIVE = 0.  Skipped in the cycle of a press.
    { .name  = "key_release",
      .inCh  = AnalogComBusID::RUNLEVEL,
      .fn    = cb_runlevel_release_fn,
      .cfg   = &kKeyReleaseCfg,
      .state = nullptr,
    },
};

#endif  // HAS_IGNIT_KEY

// EOF key_runlevel_config.h
