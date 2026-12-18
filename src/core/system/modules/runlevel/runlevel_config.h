/*!****************************************************************************
 * @file  runlevel_config.h
 * @brief INPUT runlevel chain: cfg, state, proc array (default config of the run-level module).
 *
 * @details Private include — included only from proc_config.cpp.
 *   Context provided by umbrella (do not include standalone):
 *     CbRunlevelCfg, CbRunlevelHoldCfg, CbTimeoutCfg, CbRunlevelOnceState,
 *     CbTimeoutState, CbProc, cb_runlevel_fn, cb_runlevel_once_fn,
 *     cb_runlevel_hold_fn, cb_runlevel_flag_fn, CbRunlevelFlagCfg, cb_timeout_fn,
 *     AnalogComBusID, DigitalComBusID, RunLevel, comBus.
 *
 *   Chain function: RUNLEVEL → [power_sw, shutdown_hold, failsafe, start, stop, safe_init,
 *   sleep_timeout, failsafe_soft] → RUNLEVEL.
 *   In:  RUNLEVEL (current RunLevel value, seeded into pipeline value).
 *   Out: RUNLEVEL (committed after pipeline).
 *
 *   The key is not in this chain.  The key module (core/system/modules/key) turns the pulses of
 *   the button into a lever, KEY_ACTIVE, that it consumes when the machine stops; this chain only
 *   reads the lever.  See doc/WIP - RunLevel manager.md, section 10.
 *
 *   -  power_sw:  outCh = POWER_SW.  FLAG (cb_runlevel_flag_fn).  Gated by `-D HAS_POWER_SWITCH`.
 *                 POWER_SW = 1 while RUNLEVEL is SHUTDOWN: the power of the node is cut.  First,
 *                 before shutdown_hold claims the chain, so it runs in SHUTDOWN too; it raises the
 *                 switch the loop after SHUTDOWN is written.
 *
 *   0  shutdown_hold: no lever.  HOLD (cb_runlevel_hold_fn).
 *                 When RUNLEVEL is already SHUTDOWN → claim the chain: nothing
 *                 behind runs (soft fault, key), so SHUTDOWN is left only by a
 *                 reboot (init.cpp writes IDLE).
 *
 *   1  failsafe:  inCh = FAILSAFE_HARD.  CONTINUOUS (cb_runlevel_fn).
 *                 When FAILSAFE_HARD=true → write RUNLEVEL=SHUTDOWN (dedicated value, see machines_defs.h)
 *                 and claim the chain (blocks the procs behind).
 *                 When FAILSAFE_HARD=false → no write, no claim.
 *                 The dedicated RunLevel::SHUTDOWN value triggers the
 *                 hardware safety reaction (stop/sleep/disable drivers)
 *                 in main.cpp's switch(curRunLevel).
 *
 *   2  start:     inCh = KEY_ACTIVE.  EDGE-TRIGGERED (cb_runlevel_once_fn).
 *                 On KEY_ACTIVE 0→1 → write RUNLEVEL=STARTING (once), from any level: it
 *                 also wakes SLEEPING.  The edge-triggered variant is required so the FSM in
 *                 main.cpp can progress STARTING→RUNNING without being overwritten back to
 *                 STARTING on every cycle.  Gated by `-D HAS_IGNIT_KEY`.
 *
 *   3  stop:      inCh = KEY_ACTIVE.  EDGE-TRIGGERED (cb_runlevel_once_fn).
 *                 On KEY_ACTIVE 1→0 → write RUNLEVEL=TURNING_OFF (once), ONLY from RUNNING:
 *                 the key consumes itself when the machine stops, and that fall must not
 *                 start a shutdown again.  Gated by `-D HAS_IGNIT_KEY`.
 *
 *   4  safe_init: inCh = INPUTS_SAFE_INIT.  CONTINUOUS (cb_runlevel_fn).
 *                 A STARTING written by start while an input is held
 *                 (INPUTS_SAFE_INIT false) goes back to IDLE in the same
 *                 cycle: main.cpp never sees it, the motors stay disabled.
 *                 No start pending: the key consumes itself, the operator
 *                 releases, then presses again.  Only STARTING is touched.
 *                 Gated by `-D HAS_REMOTE` (the board that acquires the
 *                 commands, the main board).
 *
 *   5  sleep_timeout: no lever.  TIMER (cb_timeout_fn).
 *                 While IDLE, the time of its config (15 min) counts; over, RUNLEVEL=SLEEPING.
 *                 The key has consumed itself in IDLE, so it needs no condition on the key.
 *                 Gated by `-D HAS_IGNIT_KEY`: without a key, nothing could wake the machine.
 *                 The idle timeout (RUNNING → TURNING_OFF) is not here: it is in the key module.
 *
 *   6  failsafe_soft: inCh = FAILSAFE_SOFT.  CONTINUOUS (cb_runlevel_fn), LAST.
 *                 FAILSAFE_SOFT is the OR-aggregated health of the command
 *                 sources and of the links to other nodes, computed by the
 *                 failsafe_soft_chain.  While it is true, RUNLEVEL=IDLE on
 *                 every cycle: the key does not restart during the fault.
 *                 Once false, no write: recovery is manual (the key again).
 *                 Last, not right after failsafe: the procs before it run
 *                 on every cycle, so their edges stay current; a key turned
 *                 during the fault never restarts the machine by itself when
 *                 the fault clears (it consumes itself).  Its write of IDLE
 *                 wins over theirs.
 *                 A hard failsafe still wins: it claims the chain first.
 *                 Gated by `-D HAS_FAILSAFE`.
 *
 *   The chain uses read-modify-write: the runner seeds `value` from RUNLEVEL,
 *   each proc may overwrite it, and the final value is committed back to RUNLEVEL.
 *******************************************************************************
 */
#pragma once


// =============================================================================
// 1. CONFIG
// =============================================================================

#if defined(HAS_POWER_SWITCH)
  ///  power_sw — POWER_SW = 1 while RUNLEVEL is SHUTDOWN: the power of the node is cut.
static constexpr CbRunlevelFlagCfg kPowerSwCfg {
    .level = RunLevel::SHUTDOWN,
};
#endif  // HAS_POWER_SWITCH

  ///  shutdown_hold — once RUNLEVEL is SHUTDOWN, claim the chain every cycle: only a reboot leaves SHUTDOWN.
static constexpr CbRunlevelHoldCfg kShutdownHoldCfg {
    .hold = RunLevel::SHUTDOWN,
};

  ///  failsafe — FAILSAFE_HARD=true → force RUNLEVEL=SHUTDOWN (dedicated value, see machines_defs.h), claim chain.
static constexpr CbRunlevelCfg kFailsafeRunlevelCfg {
    .high  = RunLevel::SHUTDOWN,    ///< FAILSAFE_HARD=true → write SHUTDOWN (dedicated value — triggers hardware safety in main.cpp).
    .low   = std::nullopt,          ///< FAILSAFE_HARD=false → no write.
    .claim = true,                  ///< Block the procs behind when failsafe is active.
};

#if defined(HAS_IGNIT_KEY)
  ///  start — KEY_ACTIVE 0→1 → STARTING, from any level (a SLEEPING machine wakes).
static constexpr CbRunlevelCfg kStartCfg {
    .high  = RunLevel::STARTING,    ///< KEY_ACTIVE 0→1 → write STARTING.
    .low   = std::nullopt,          ///< The fall of the lever is the business of `stop`.
    .claim = false,
};

  ///  stop — KEY_ACTIVE 1→0 → TURNING_OFF, only while RUNNING.
static constexpr CbRunlevelCfg kStopCfg {
    .high  = std::nullopt,          ///< The rise of the lever is the business of `start`.
    .low   = RunLevel::TURNING_OFF, ///< KEY_ACTIVE 1→0 → write TURNING_OFF.
    .claim = false,
    .from  = RunLevel::RUNNING,     ///< The key that consumes itself in IDLE or SLEEPING stops nothing.
};
#endif  // HAS_IGNIT_KEY

#if defined(HAS_REMOTE)
  ///  safe_init — a start while an input is held goes back to IDLE (see the header).
static constexpr CbRunlevelCfg kSafeInitRunlevelCfg {
    .high  = std::nullopt,          ///< Inputs at rest → no write.
    .low   = RunLevel::IDLE,        ///< An input held → IDLE instead of STARTING.
    .claim = false,                 ///< failsafe_soft still runs behind.
    .from  = RunLevel::STARTING,    ///< Only a start is refused.
};
#endif  // HAS_REMOTE

#if defined(HAS_IGNIT_KEY)
  ///  sleep_timeout — IDLE for 15 min → SLEEPING.  No lever: the key has consumed itself in IDLE.
static constexpr CbTimeoutCfg kSleepTimeoutCfg {
    .timeoutMs = 15u * 60u * 1000u,
    .to        = static_cast<int32_t>(RunLevel::SLEEPING),
    .from      = static_cast<int32_t>(RunLevel::IDLE),
};
#endif  // HAS_IGNIT_KEY

#if defined(HAS_FAILSAFE)
  ///  failsafe_soft — while FAILSAFE_SOFT is true, RUNLEVEL=IDLE on every cycle (last proc, see the header).
static constexpr CbRunlevelCfg kFailsafeSoftRunlevelCfg {
    .high  = RunLevel::IDLE,        ///< FAILSAFE_SOFT true → write IDLE, every cycle.
    .low   = std::nullopt,          ///< FAILSAFE_SOFT false → no write: the machine stays IDLE until the operator presses the key.
    .claim = false,                 ///< Last proc — nothing to protect behind.
};
#endif  // HAS_FAILSAFE


// =============================================================================
// 2. STATE
// =============================================================================

#if defined(HAS_IGNIT_KEY)
  //  start and stop edge-triggered states — prevValue initialised to 0 (no prior lever state).
static CbRunlevelOnceState gStartOnceState {};
static CbRunlevelOnceState gStopOnceState  {};

  //  sleep_timeout window — the time spent in IDLE.
static CbTimeoutState gSleepTimeoutState {};
#endif


// =============================================================================
// 3. PROC ARRAY
// =============================================================================

/**
 * @brief  Runlevel chain proc array.
 * @details Steps:
 *   -  power_sw          : FLAG — RUNLEVEL is SHUTDOWN → POWER_SW = 1 (HAS_POWER_SWITCH only).
 *   0  shutdown_hold     : HOLD — RUNLEVEL already SHUTDOWN → claim (nothing behind runs, until a reboot).
 *   1  failsafe      : CONTINUOUS — FAILSAFE_HARD=true → RUNLEVEL=SHUTDOWN + claim (highest priority).
 *   2  start         : EDGE-TRIGGERED — KEY_ACTIVE rises → STARTING.
 *   3  stop          : EDGE-TRIGGERED — KEY_ACTIVE falls while RUNNING → TURNING_OFF.
 *   4  safe_init     : CONTINUOUS — STARTING with an input held (INPUTS_SAFE_INIT false) → IDLE.
 *   5  sleep_timeout : TIMER — IDLE for the time of its config → SLEEPING.
 *   6  failsafe_soft : CONTINUOUS, last — FAILSAFE_SOFT true → RUNLEVEL=IDLE, over the key.
 *
 *   Priority: shutdown_hold > failsafe > failsafe_soft > start, stop.  Failsafe
 *   always wins (it claims the chain), and the SHUTDOWN it writes is held by
 *   shutdown_hold.  failsafe_soft holds IDLE for as long as it is active: the
 *   operator restarts (the key) once the link is back.
 */
static CbProc kRunlevelProcs[] = {
#if defined(HAS_POWER_SWITCH)
      // -. power_sw — FLAG: RUNLEVEL is SHUTDOWN → POWER_SW = 1.  First: shutdown_hold claims the chain behind it.
    { .name  = "power_sw",
      .outCh = DigitalComBusID::POWER_SW,
      .fn    = cb_runlevel_flag_fn,
      .cfg   = &kPowerSwCfg,
      .state = nullptr,
    },
#endif
      // 0. shutdown_hold — HOLD: RUNLEVEL already SHUTDOWN → claim the chain (only a reboot leaves SHUTDOWN).
    { .name  = "shutdown_hold",
      .fn    = cb_runlevel_hold_fn,
      .cfg   = &kShutdownHoldCfg,
      .state = nullptr,
    },
      // 1. failsafe — CONTINUOUS: FAILSAFE_HARD=true → force RunLevel::SHUTDOWN (dedicated) + claim chain.
    { .name  = "failsafe",
      .inCh  = DigitalComBusID::FAILSAFE_HARD,
      .fn    = cb_runlevel_fn,
      .cfg   = &kFailsafeRunlevelCfg,
      .state = nullptr,
    },
#if defined(HAS_IGNIT_KEY)   // KEY_ACTIVE only exists with an ignition key
      // 2. start — EDGE-TRIGGERED: KEY_ACTIVE rises → STARTING.
    { .name  = "start",
      .inCh  = DigitalComBusID::KEY_ACTIVE,
      .fn    = cb_runlevel_once_fn,
      .cfg   = &kStartCfg,
      .state = &gStartOnceState,
    },
      // 3. stop — EDGE-TRIGGERED: KEY_ACTIVE falls while RUNNING → TURNING_OFF.
    { .name  = "stop",
      .inCh  = DigitalComBusID::KEY_ACTIVE,
      .fn    = cb_runlevel_once_fn,
      .cfg   = &kStopCfg,
      .state = &gStopOnceState,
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
#endif
#if defined(HAS_IGNIT_KEY)
      // 5. sleep_timeout — TIMER: IDLE for the time of its config → SLEEPING.  No lever: always true.
    { .name  = "sleep_timeout",
      .fn    = cb_timeout_fn,
      .cfg   = &kSleepTimeoutCfg,
      .state = &gSleepTimeoutState,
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
