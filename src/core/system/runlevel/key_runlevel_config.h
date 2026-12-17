/*!****************************************************************************
 * @file  key_runlevel_config.h
 * @brief INPUT key chain: cfg, state, proc array (default config of the run-level module).
 *
 * @details Private include — included only from proc_config.cpp.
 *   Context provided by umbrella (do not include standalone):
 *     CbBtnCfg, CbBtnState, CbBtnTrigger, CbTimeoutCfg, CbTimeoutState, CbProc, cb_btn_push_fn,
 *     cb_timeout_fn, DigitalComBusID, comBus.
 *
 *   Chain function: KEY_BTN → [key_on, key_off, idle_timeout, key_release] → KEY_ACTIVE.
 *   In:  KEY_BTN (physical key switch).
 *   Out: KEY_ACTIVE (the lever: a request to run, 1 = run).  The key is the one subsystem that
 *        asks; the runlevel chain (runlevel_config.h) only reads the lever.
 *
 *   1  key_on:    immediate ON_PRESS (holdMs=0) → KEY_ACTIVE = 1 on rising edge.
 *   2  key_off:   long ON_PRESS (holdMs=3000) → KEY_ACTIVE = 0 while held >= 3 s.
 *   3  idle_timeout: inCh = INPUTS_SAFE_INIT.  TIMER (cb_timeout_fn).  Gated by `-D HAS_REMOTE`.
 *                 While the key is on and every input of the operator is at rest, the time of its
 *                 config (2 min) counts; over, KEY_ACTIVE = 0: the pilot has "cut the contact", and
 *                 the runlevel chain turns it into TURNING_OFF, then IDLE.  An input that moves
 *                 restarts the time.  INPUTS_SAFE_INIT is the list of the inputs that matter for
 *                 safety (safeAtInit): the notion is the one of the core, not of a traction.
 *   4  key_release: inCh = RUNLEVEL.  RELEASE (cb_runlevel_release_fn).
 *                 While the machine is IDLE, SLEEPING or HALT, the request is consumed:
 *                 KEY_ACTIVE = 0.  A new press then makes a new edge, after a delay, a soft fault
 *                 or a refused start.  key_on and key_off claim the chain when they fire, so the
 *                 press that starts the machine is not consumed in its own cycle.
 *
 *   See doc/WIP - RunLevel manager.md, section 6.
 *******************************************************************************
 */
#pragma once

#if defined(HAS_IGNIT_KEY)  // this machine has a physical ignition key (KEY_BTN → KEY_ACTIVE chain).

// =============================================================================
// 1. CONFIG
// =============================================================================

  ///  key_on — immediate ON_PRESS (holdMs=0): fires on rising edge → KEY_ACTIVE = 1.
static constexpr CbBtnCfg kKeyOnCfg {
    .bound   = 1u,
    .holdMs  = 0u,                    ///< Fires on press-down.
    .trigger = CbBtnTrigger::ON_PRESS,
};

#if defined(HAS_REMOTE)
  ///  idle_timeout — the key on and every input of the operator at rest for 2 min → KEY_ACTIVE = 0.
  ///  No `from`: the key is on only while the machine starts or runs; at 0 nothing counts.
static constexpr CbTimeoutCfg kKeyIdleTimeoutCfg {
    .timeoutMs = 2u * 60u * 1000u,
    .to        = 0,
};
#endif  // HAS_REMOTE

  ///  key_release — the request is consumed while the machine is IDLE, SLEEPING or HALT.
static constexpr CbRunlevelReleaseCfg kKeyReleaseCfg {
    .levels = static_cast<uint16_t>((1u << static_cast<uint8_t>(RunLevel::IDLE))
                                  | (1u << static_cast<uint8_t>(RunLevel::SLEEPING))
                                  | (1u << static_cast<uint8_t>(RunLevel::HALT))),
};

  ///  key_off — long ON_PRESS (holdMs=3000): fires WHILE held >= 3 s → KEY_ACTIVE = 0.
static constexpr CbBtnCfg kKeyOffCfg {
    .bound   = 0u,
    .holdMs  = 3000u,                 ///< 3 s continuous hold → shutdown.
    .trigger = CbBtnTrigger::ON_PRESS,
};


// =============================================================================
// 2. STATE
// =============================================================================

  //  KEY button states — key_on: immediate ON; key_off: 3 s hold → OFF.
static CbBtnState gKeyOnState  {};
static CbBtnState gKeyOffState {};

#if defined(HAS_REMOTE)
  //  idle_timeout window — the time the inputs have been at rest while the key is on.
static CbTimeoutState gIdleTimeoutState {};
#endif


// =============================================================================
// 3. PROC ARRAY
// =============================================================================

/**
 * @brief  Key chain proc array.
 * @details Steps:
 *   1  key_on   : press-down → KEY_ACTIVE = 1.  Once per press (repeat-guarded).
 *   2  key_off  : hold >= 3 s WHILE pressed → KEY_ACTIVE = 0.  Fires before release.
 *   3  idle_timeout : TIMER — the inputs at rest for the time of its config → KEY_ACTIVE = 0.
 *   4  key_release : the machine is IDLE, SLEEPING or HALT → KEY_ACTIVE = 0 (the request is consumed).
 */
static CbProc kKeyRunlevelProcs[] = {
      // 1. key_on — press-down → KEY_ACTIVE = 1.  Once per press (repeat-guarded).
    { .name  = "key_on",
      .inCh  = DigitalComBusID::KEY_BTN,
      .fn    = cb_btn_push_fn,
      .cfg   = &kKeyOnCfg,
      .state = &gKeyOnState,
    },
      // 2. key_off — hold >= 3 s WHILE pressed → KEY_ACTIVE = 0.
    { .name  = "key_off",
      .inCh  = DigitalComBusID::KEY_BTN,
      .fn    = cb_btn_push_fn,
      .cfg   = &kKeyOffCfg,
      .state = &gKeyOffState,
    },
#if defined(HAS_REMOTE)
      // 3. idle_timeout — the inputs at rest for the time of its config → KEY_ACTIVE = 0 (the pilot cuts the contact).
    { .name  = "idle_timeout",
      .inCh  = DigitalComBusID::INPUTS_SAFE_INIT,
      .fn    = cb_timeout_fn,
      .cfg   = &kKeyIdleTimeoutCfg,
      .state = &gIdleTimeoutState,
    },
#endif
      // 4. key_release — the machine is IDLE, SLEEPING or HALT → KEY_ACTIVE = 0.  Skipped in the cycle of a press.
    { .name  = "key_release",
      .inCh  = AnalogComBusID::RUNLEVEL,
      .fn    = cb_runlevel_release_fn,
      .cfg   = &kKeyReleaseCfg,
      .state = nullptr,
    },
};

#endif  // HAS_IGNIT_KEY

// EOF key_runlevel_config.h