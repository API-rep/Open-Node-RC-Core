/*!****************************************************************************
 * @file  runlevel_config.h
 * @brief Dumper truck — INPUT runlevel chain: cfg, state, proc array.
 *
 * @details Private include — included only from proc_config.cpp.
 *   Context provided by umbrella (do not include standalone):
 *     CbRunlevelCfg, CbRunlevelHoldCfg, CbRunlevelOnceState, CbProc,
 *     cb_runlevel_fn, cb_runlevel_once_fn, cb_runlevel_hold_fn,
 *     AnalogComBusID, DigitalComBusID, RunLevel, comBus.
 *
 *   Chain function: RUNLEVEL → [halt_hold, failsafe, failsafe_soft, runlevel] → RUNLEVEL.
 *   In:  RUNLEVEL (current RunLevel value, seeded into pipeline value).
 *   Out: RUNLEVEL (committed after pipeline).
 *
 *   0  halt_hold: no lever.  HOLD (cb_runlevel_hold_fn).
 *                 When RUNLEVEL is already HALT → claim the chain: nothing
 *                 behind runs (soft fault, key), so HALT is left only by a
 *                 reboot (init.cpp writes IDLE).
 *
 *   1  failsafe:  inCh = FAILSAFE_HARD.  CONTINUOUS (cb_runlevel_fn).
 *                 When FAILSAFE_HARD=true → write RUNLEVEL=HALT (dedicated value, see machines_defs.h)
 *                 and claim the chain (blocks runlevel proc).
 *                 When FAILSAFE_HARD=false → no write, no claim.
 *                 The dedicated RunLevel::HALT value triggers the
 *                 hardware safety reaction (stop/sleep/disable drivers)
 *                 in main.cpp's switch(curRunLevel).
 *
 *   1b failsafe_soft: inCh = FAILSAFE_SOFT.  EDGE-TRIGGERED (cb_runlevel_once_fn).
 *                 FAILSAFE_SOFT is the OR-aggregated health of all
 *                 remote input sources (PS4_BT, UART, …) computed by the
 *                 failsafe_soft_chain.  On its rising edge (0→1, link
 *                 just dropped), force RUNLEVEL=IDLE and claim the chain (so
 *                 the KEY_ACTIVE proc cannot immediately override).  On the
 *                 falling edge (1→0, link recovered), no write — recovery is
 *                 manual via the operator (KEY → STARTING).
 *                 This proc sits RIGHT AFTER failsafe in the priority order,
 *                 so a hard failsafe condition always wins.
 *                 Gated by `-D HAS_FAILSAFE` (mirrors the
 *                 umbrella pattern of the aggregator chain itself — no
 *                 chain → no edge-triggered proc needed).
 *
 *   2  runlevel:  inCh = KEY_ACTIVE.  EDGE-TRIGGERED (cb_runlevel_once_fn).
 *                 On KEY_ACTIVE 0→1 → write RUNLEVEL=STARTING (once).
 *                 On KEY_ACTIVE 1→0 → write RUNLEVEL=TURNING_OFF (once).
 *                 No claim (last proc in chain).
 *                 The edge-triggered variant is required so the FSM in
 *                 main.cpp can progress STARTING→RUNNING without being
 *                 overwritten back to STARTING on every cycle.
 *
 *   The chain uses read-modify-write: the runner seeds `value` from RUNLEVEL,
 *   each proc may overwrite it, and the final value is committed back to RUNLEVEL.
 *******************************************************************************
 */
#pragma once


// =============================================================================
// 1. CONFIG
// =============================================================================

  ///  halt_hold — once RUNLEVEL is HALT, claim the chain every cycle: only a reboot leaves HALT.
static constexpr CbRunlevelHoldCfg kHaltHoldCfg {
    .hold = RunLevel::HALT,
};

  ///  failsafe — FAILSAFE_HARD=true → force RUNLEVEL=HALT (dedicated value, see machines_defs.h), claim chain.
static constexpr CbRunlevelCfg kFailsafeRunlevelCfg {
    .high  = RunLevel::HALT,    ///< FAILSAFE_HARD=true → write HALT (dedicated value — triggers hardware safety in main.cpp).
    .low   = std::nullopt,          ///< FAILSAFE_HARD=false → no write.
    .claim = true,                  ///< Block runlevel proc when failsafe is active.
};

  ///  runlevel — KEY_ACTIVE drives STARTING/TURNING_OFF on edge transitions.
static constexpr CbRunlevelCfg kRunlevelCfg {
    .high  = RunLevel::STARTING,    ///< KEY_ACTIVE 0→1 → write STARTING.
    .low   = RunLevel::TURNING_OFF, ///< KEY_ACTIVE 1→0 → write TURNING_OFF.
    .claim = false,                 ///< Last proc — nothing to protect behind.
};

  ///  resume — in IDLE, a short press of the key restarts: IDLE leaves no key to turn off and on again.
  ///  TODO(processors rework): a dedicated chain, the target following the state of the sound in IDLE.
static constexpr CbRunlevelCfg kResumeRunlevelCfg {
    .high  = RunLevel::STARTING,    ///< KEY_BTN pressed in IDLE → write STARTING.
    .low   = std::nullopt,          ///< Release → no write.
    .claim = false,                 ///< Last proc — nothing to protect behind.
    .from  = RunLevel::IDLE,        ///< Only from IDLE: a press while RUNNING changes nothing.
};

#if defined(HAS_FAILSAFE)
  ///  failsafe_soft — FAILSAFE_SOFT 0→1 → force RUNLEVEL=IDLE + claim.
  ///  Rising edge only (edge-triggered).  Falling edge = manual recovery via KEY.
  ///  Sits AFTER failsafe so a hard failsafe condition always wins.
static constexpr CbRunlevelCfg kFailsafeSoftRunlevelCfg {
    .high  = RunLevel::IDLE,        ///< FAILSAFE_SOFT 0→1 → write IDLE.
    .low   = std::nullopt,          ///< FAILSAFE_SOFT 1→0 → no write: the machine stays IDLE until the operator presses KEY.
    .claim = true,                  ///< Block KEY_ACTIVE proc on link loss.
};
#endif  // HAS_FAILSAFE


// =============================================================================
// 2. STATE
// =============================================================================

  //  runlevel edge-triggered state — prevValue initialised to 0 (no prior lever state).
static CbRunlevelOnceState gRunlevelOnceState {};

  //  resume edge-triggered state — the press of KEY_BTN.
static CbRunlevelOnceState gResumeOnceState {};

#if defined(HAS_FAILSAFE)
  //  failsafe_soft edge-triggered state — separate instance (one per proc).
static CbRunlevelOnceState gFailsafeSoftOnceState {};
#endif


// =============================================================================
// 3. PROC ARRAY
// =============================================================================

/**
 * @brief  Runlevel chain proc array.
 * @details Steps:
 *   0  halt_hold   : HOLD — RUNLEVEL already HALT → claim (nothing behind runs, until a reboot).
 *   1  failsafe    : CONTINUOUS — FAILSAFE_HARD=true → RUNLEVEL=HALT + claim (highest priority).
 *   1b failsafe_soft : EDGE-TRIGGERED — FAILSAFE_SOFT 0→1 → RUNLEVEL=IDLE + claim.
 *   2  runlevel    : EDGE-TRIGGERED — KEY_ACTIVE transition → RUNLEVEL=STARTING or TURNING_OFF.
 *
 *   Priority: halt_hold > failsafe > failsafe_soft > runlevel.  Failsafe always
 *   wins (the safety condition overrides everything), and the HALT it writes
 *   is held by halt_hold.  failsafe_soft claims when active so KEY_ACTIVE
 *   cannot immediately recover — the operator must explicitly reset
 *   (KEY → STARTING) once the link is back.
 */
static CbProc kRunlevelProcs[] = {
      // 0. halt_hold — HOLD: RUNLEVEL already HALT → claim the chain (only a reboot leaves HALT).
    { .name  = "halt_hold",
      .fn    = cb_runlevel_hold_fn,
      .cfg   = &kHaltHoldCfg,
      .state = nullptr,
    },
      // 1. failsafe — CONTINUOUS: FAILSAFE_HARD=true → force RunLevel::HALT (dedicated) + claim chain.
    { .name  = "failsafe",
      .inCh  = DigitalComBusID::FAILSAFE_HARD,
      .fn    = cb_runlevel_fn,
      .cfg   = &kFailsafeRunlevelCfg,
      .state = nullptr,
    },
#if defined(HAS_FAILSAFE)
      // 1b. failsafe_soft — EDGE-TRIGGERED: FAILSAFE_SOFT 0→1 → RUNLEVEL=IDLE + claim.
      //     Sits right after failsafe so it benefits from failsafe's claim
      //     (no need to check FAILSAFE_HARD here — chain is already claimed).
      //     Gated by HAS_FAILSAFE — without the aggregator
      //     chain, the proc is meaningless (FAILSAFE_SOFT is never latched).
    { .name  = "failsafe_soft",
      .inCh  = DigitalComBusID::FAILSAFE_SOFT,
      .fn    = cb_runlevel_once_fn,
      .cfg   = &kFailsafeSoftRunlevelCfg,
      .state = &gFailsafeSoftOnceState,
    },
#endif
      // 2. runlevel — EDGE-TRIGGERED: KEY_ACTIVE transition → STARTING/TURNING_OFF.
#if defined(HAS_IGNIT_KEY)   // KEY_ACTIVE only exists with an ignition key
    { .name  = "runlevel",
      .inCh  = DigitalComBusID::KEY_ACTIVE,
      .fn    = cb_runlevel_once_fn,
      .cfg   = &kRunlevelCfg,
      .state = &gRunlevelOnceState,
    },
      // 3. resume — EDGE-TRIGGERED: KEY_BTN pressed while IDLE → STARTING (KEY_ACTIVE already 1 after a soft fault).
    { .name  = "resume",
      .inCh  = DigitalComBusID::KEY_BTN,
      .fn    = cb_runlevel_once_fn,
      .cfg   = &kResumeRunlevelCfg,
      .state = &gResumeOnceState,
    },
#endif
};

// EOF runlevel_config.h