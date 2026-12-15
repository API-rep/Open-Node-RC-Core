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
 *   Chain function: RUNLEVEL → [halt_hold, failsafe, runlevel, resume, safe_init, idle_timeout, failsafe_soft] → RUNLEVEL.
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
 *   4  safe_init: inCh = INPUTS_SAFE_INIT.  CONTINUOUS (cb_runlevel_fn).
 *                 A STARTING written by runlevel or resume while an input is
 *                 held (INPUTS_SAFE_INIT false) goes back to IDLE in the same
 *                 cycle: main.cpp never sees it, the motors stay disabled.
 *                 No start pending: the operator releases, then presses again
 *                 (resume, KEY_ACTIVE already 1).  Only STARTING is touched.
 *                 Gated by `-D HAS_REMOTE` (the board that acquires the
 *                 commands, the main board).
 *
 *   5  idle_timeout: inCh = INPUTS_SAFE_INIT.  TIMER (cb_runlevel_timeout_fn).
 *                 While RUNNING and every input of the operator is at rest, the time
 *                 of its config (2 min) counts; over, RUNLEVEL=IDLE.  An input that moves,
 *                 or another run level, restarts it from zero, so a start never falls back
 *                 at once.  INPUTS_SAFE_INIT is the list of the inputs that matter for safety
 *                 (safeAtInit): the notion is the one of the core, not of a traction.
 *                 Gated by `-D HAS_REMOTE`.
 *
 *   6  failsafe_soft: inCh = FAILSAFE_SOFT.  CONTINUOUS (cb_runlevel_fn), LAST.
 *                 FAILSAFE_SOFT is the OR-aggregated health of the command
 *                 sources and of the links to other nodes, computed by the
 *                 failsafe_soft_chain.  While it is true, RUNLEVEL=IDLE on
 *                 every cycle: neither the key nor the resume restarts during
 *                 the fault.  Once false, no write: recovery is manual (KEY).
 *                 Last, not right after failsafe: the key procs before it run
 *                 on every cycle, so their edges stay current; a key turned
 *                 during the fault never restarts the machine by itself when
 *                 the fault clears.  Its write of IDLE wins over theirs.
 *                 A hard failsafe still wins: it claims the chain first.
 *                 Gated by `-D HAS_FAILSAFE`.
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

#if defined(HAS_REMOTE)
  ///  safe_init — a start while an input is held goes back to IDLE (see the header).
static constexpr CbRunlevelCfg kSafeInitRunlevelCfg {
    .high  = std::nullopt,          ///< Inputs at rest → no write.
    .low   = RunLevel::IDLE,        ///< An input held → IDLE instead of STARTING.
    .claim = false,                 ///< failsafe_soft still runs behind.
    .from  = RunLevel::STARTING,    ///< Only a start is refused.
};
  ///  idle_timeout — RUNNING with every input of the operator at rest for 2 min → IDLE.
  ///  The time is the one of the processor: a live or rom config can change it later.
static constexpr CbRunlevelTimeoutCfg kIdleTimeoutCfg {
    .timeoutMs = 2u * 60u * 1000u,
    .to        = RunLevel::IDLE,
    .from      = RunLevel::RUNNING,      ///< Only the time spent RUNNING counts.
};
#endif  // HAS_REMOTE

#if defined(HAS_FAILSAFE)
  ///  failsafe_soft — while FAILSAFE_SOFT is true, RUNLEVEL=IDLE on every cycle (last proc, see the header).
static constexpr CbRunlevelCfg kFailsafeSoftRunlevelCfg {
    .high  = RunLevel::IDLE,        ///< FAILSAFE_SOFT true → write IDLE, every cycle.
    .low   = std::nullopt,          ///< FAILSAFE_SOFT false → no write: the machine stays IDLE until the operator presses KEY.
    .claim = false,                 ///< Last proc — nothing to protect behind.
};
#endif  // HAS_FAILSAFE


// =============================================================================
// 2. STATE
// =============================================================================

  //  runlevel edge-triggered state — prevValue initialised to 0 (no prior lever state).
static CbRunlevelOnceState gRunlevelOnceState {};

  //  resume edge-triggered state — the press of KEY_BTN.
static CbRunlevelOnceState gResumeOnceState {};

#if defined(HAS_REMOTE)
  //  idle_timeout window — the time the inputs have been at rest while RUNNING.
static CbRunlevelTimeoutState gIdleTimeoutState {};
#endif


// =============================================================================
// 3. PROC ARRAY
// =============================================================================

/**
 * @brief  Runlevel chain proc array.
 * @details Steps:
 *   0  halt_hold   : HOLD — RUNLEVEL already HALT → claim (nothing behind runs, until a reboot).
 *   1  failsafe    : CONTINUOUS — FAILSAFE_HARD=true → RUNLEVEL=HALT + claim (highest priority).
 *   2  runlevel    : EDGE-TRIGGERED — KEY_ACTIVE transition → RUNLEVEL=STARTING or TURNING_OFF.
 *   3  resume      : EDGE-TRIGGERED — KEY_BTN pressed while IDLE → STARTING.
 *   4  safe_init   : CONTINUOUS — STARTING with an input held (INPUTS_SAFE_INIT false) → IDLE.
 *   5  idle_timeout  : TIMER — RUNNING with the inputs at rest for the time of its config → IDLE.
 *   6  failsafe_soft : CONTINUOUS, last — FAILSAFE_SOFT true → RUNLEVEL=IDLE, over the key.
 *
 *   Priority: halt_hold > failsafe > failsafe_soft > runlevel, resume.  Failsafe
 *   always wins (it claims the chain), and the HALT it writes is held by
 *   halt_hold.  failsafe_soft holds IDLE for as long as it is active: the
 *   operator restarts (KEY) once the link is back.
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
#if defined(HAS_REMOTE)
      // 4. safe_init — CONTINUOUS: STARTING with an input held → IDLE.
    { .name  = "safe_init",
      .inCh  = DigitalComBusID::INPUTS_SAFE_INIT,
      .fn    = cb_runlevel_fn,
      .cfg   = &kSafeInitRunlevelCfg,
      .state = nullptr,
    },
      // 5. idle_timeout — TIMER: RUNNING with every input at rest for the time of its config → IDLE.
    { .name  = "idle_timeout",
      .inCh  = DigitalComBusID::INPUTS_SAFE_INIT,
      .fn    = cb_runlevel_timeout_fn,
      .cfg   = &kIdleTimeoutCfg,
      .state = &gIdleTimeoutState,
    },
#endif
#if defined(HAS_FAILSAFE)
      // 6. failsafe_soft — CONTINUOUS, last: FAILSAFE_SOFT true → RUNLEVEL=IDLE, over what the key wrote.
    { .name  = "failsafe_soft",
      .inCh  = DigitalComBusID::FAILSAFE_SOFT,
      .fn    = cb_runlevel_fn,
      .cfg   = &kFailsafeSoftRunlevelCfg,
      .state = nullptr,
    },
#endif
};

// EOF runlevel_config.h