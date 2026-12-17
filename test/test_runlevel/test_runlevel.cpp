/******************************************************************************
 * @file test_runlevel.cpp
 * @brief Runlevel chain of the Volvo: HALT held until a reboot.
 *
 * @details The real chains run through the real runner (proc_chain_step), one call = one
 *   cycle: the key chain (kKeyRunlevelProcs, key_runlevel_config.h) turns the button into the
 *   lever KEY_ACTIVE and consumes it when the machine stops, then the runlevel chain
 *   (kRunlevelProcs, runlevel_config.h) reads the lever.  The levers (FAILSAFE_HARD,
 *   FAILSAFE_SOFT, KEY_BTN, INPUTS_SAFE_INIT) are written directly on the bus, as their sources
 *   would; the state machine of main.cpp is played by hand (STARTING → RUNNING).
 *
 *   Rows of the table validated by the owner, seen from the pilot (the button):
 *     1  RUNNING, hard fault → HALT;
 *     2  HALT, hard fault cleared → stays HALT;
 *     3  HALT, fault cleared, key pressed → stays HALT (was STARTING);
 *     4  soft fault raised during HALT, hard fault cleared → stays HALT (was IDLE);
 *     5  reboot (RUNLEVEL back to its init value IDLE) → IDLE, the key starts again;
 *     7  IDLE, key pressed → STARTING;
 *     8  RUNNING, soft fault rising edge → IDLE;
 *     9  IDLE after a soft fault, the key consumed, short press of KEY_BTN → STARTING;
 *    10  RUNNING, short press of KEY_BTN → stays RUNNING;
 *    11  HALT, short press of KEY_BTN → stays HALT;
 *    12  soft fault still raised: neither a short press nor the key restarts.
 *   Rows of the start refused while an input is held (INPUTS_SAFE_INIT false, review 08):
 *    13  key turned with an input held → stays IDLE, and never starts by itself afterwards;
 *    14  short press after a soft fault with an input held → stays IDLE; released, pressed → STARTING;
 *    15  INPUTS_SAFE_INIT at its safe value (false, never written) → the key does not start;
 *    16  the key and the inputs at rest in the same cycle → STARTING;
 *    17  only STARTING is refused: RUNNING stays, the key off still turns off, HALT and the
 *        soft fault are unchanged.
 *   Rows of the key as a subsystem (doc/WIP - RunLevel manager.md, section 6):
 *    18  the request is consumed when the machine is IDLE, SLEEPING or HALT, and consuming it
 *        stops nothing;
 *    19  IDLE for the time of its config → SLEEPING; a press wakes it; a press never sleeps it.
 *    20  the idle timeout (step of the key chain): the inputs at rest for 2 min lower the key, the runlevel
 *        chain goes through TURNING_OFF; an input that moves restarts it; HALT is never left.
 *   Row 6 (unknown value → HALT) is in main.cpp: build and review only.
 *
 *   Then the runner: a centred channel comes back unchanged, a value beyond the bus is held.
 *
 *   No jumper needed.  Run: pio test -e test_runlevel
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>
#include <iterator>   // std::size
#include <stddef.h>   // offsetof

#include "combus.h"
#include <core/system/combus/combus_defs.h>
#include <core/system/combus/processors/proc_chain.h>
#include <core/system/combus/processors/base/cb_io.h>
#include <core/system/combus/processors/base/cb_runlevel.h>
#include <core/system/combus/processors/base/cb_timeout.h>
#include <core/system/combus/processors/input/cb_btn.h>
#include <core/system/combus/processors/math/cb_max_of_two.h>
#include <core/system/combus/combus_res.h>   // CbusNeutral
#include <machines/system/runlevel_manager.h>   // runlevel_after_halt()
#include <core/system/combus/processors/cb_time.h>   // cb_time_set_source()

  // The chain under test, with the context its umbrella (proc_config.cpp) gives it.
#include <machines/config/machines/volvo_A60H_bruder/combus/processors/input/key_runlevel_config.h>
#include <machines/config/machines/volvo_A60H_bruder/combus/processors/input/runlevel_config.h>



// =============================================================================
// FIXTURE
// =============================================================================

static CbChain s_chain = {
    .name      = "runlevel",
    .inCh      = AnalogComBusID::RUNLEVEL,
    .outCh     = AnalogComBusID::RUNLEVEL,
    .procs     = kRunlevelProcs,
    .procCount = static_cast<uint8_t>(std::size(kRunlevelProcs)),
};


static CbChain s_keyChain = {
    .name      = "key_runlevel",
    .inCh      = DigitalComBusID::KEY_ACTIVE,
    .outCh     = DigitalComBusID::KEY_ACTIVE,
    .procs     = kKeyRunlevelProcs,
    .procCount = static_cast<uint8_t>(std::size(kKeyRunlevelProcs)),
};


static void setRunLevel(RunLevel rl) { comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::RUNLEVEL)].value = static_cast<uint16_t>(rl); }
static RunLevel runLevel(void)       { return static_cast<RunLevel>(comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::RUNLEVEL)].value); }
static void setHard(bool v)          { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::FAILSAFE_HARD)].value = v; }
static void setSoft(bool v)          { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::FAILSAFE_SOFT)].value = v; }
static void setKey(bool v)           { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::KEY_ACTIVE)].value = v; }
static void setKeyBtn(bool v)        { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::KEY_BTN)].value = v; }
static void setInputsSafe(bool v)    { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::INPUTS_SAFE_INIT)].value = v; }

  /** One cycle of the runlevel chain alone: the lever KEY_ACTIVE is written by the test. */
static void cycle(void) { proc_chain_step(s_chain, comBus); }

  /** One cycle of the key chain, then of the runlevel chain: the order of kInputChains. */
static void cycleAll(void) { proc_chain_step(s_keyChain, comBus); proc_chain_step(s_chain, comBus); }

  // The clock of the tests: the timers of the chain read it.
static uint32_t s_nowMs = 1000u;
static uint32_t fakeNow(void) { return s_nowMs; }


  /** Fresh start: levers at rest, edge memories cleared, RUNLEVEL at its init value. */
void setUp(void) {
    setHard(false);
    setSoft(false);
    setKey(false);
    setKeyBtn(false);
    setInputsSafe(true);   // the source manager found the inputs at rest
    gStartOnceState      = {};
    gStopOnceState       = {};
    gSleepTimeoutState   = {};
    gKeyOnState          = {};
    gKeyOffState         = {};
#if defined(HAS_REMOTE)
    gIdleTimeoutState    = {};
#endif
    s_nowMs = 1000u;
    cb_time_set_source(fakeNow);
    setRunLevel(RunLevel::IDLE);
}

void tearDown(void) { cb_time_set_source(nullptr); }


  /** A short press of the key: pressed one cycle, released the next. */
static void pressKeyBtn(void) {
    setKeyBtn(true);
    cycleAll();
    setKeyBtn(false);
    cycleAll();
}

  /** The key held for 3 s: the key off.  key_on claims the chain in the cycle of the press, so the window of
   *  key_off starts with the next cycle. */
static void holdKeyOff(void) {
    setKeyBtn(true);
    cycleAll();
    cycleAll();
    s_nowMs += 3000u;
    cycleAll();
    setKeyBtn(false);
    cycleAll();
}

static int rl(void) { return static_cast<int>(runLevel()); }
static bool keyActive(void) { return comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::KEY_ACTIVE)].value; }


  /** From IDLE, a press brings the machine to RUNNING (as main.cpp would after STARTING). */
static void startRunning(void) {
    setKeyBtn(true);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
    setKeyBtn(false);
    setRunLevel(RunLevel::RUNNING);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), rl());
    TEST_ASSERT_TRUE_MESSAGE(keyActive(), "the request was consumed while the machine runs");
}


// =============================================================================
// ROWS
// =============================================================================

void test_row1_hard_fault_gives_halt(void) {
    startRunning();
    setHard(true);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), rl());
}


void test_row2_halt_stays_when_hard_fault_clears(void) {
    startRunning();
    setHard(true);
    cycleAll();
    setHard(false);
    for (int i = 0; i < 5; i++) cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), rl());
}


void test_row3_key_does_not_leave_halt(void) {
    startRunning();
    setHard(true);
    cycleAll();
    setHard(false);
    cycleAll();
    holdKeyOff();                                                 // key off ...
    pressKeyBtn();                                                // ... and on again
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), rl());
}


void test_row4_soft_fault_does_not_turn_halt_into_idle(void) {
    startRunning();
    setHard(true);
    cycleAll();
    setSoft(true);   // soft fault raised while the hard one holds
    cycleAll();
    setHard(false);  // hard fault clears, the soft one stays
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), rl());
}


void test_row5_reboot_leaves_halt(void) {
    startRunning();
    setHard(true);
    cycleAll();
    setHard(false);
    cycleAll();

    setUp();         // reboot: init.cpp writes RUNLEVEL = IDLE, the chain states restart at zero
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row7_key_starts_from_idle(void) {
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
    setKeyBtn(true);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());      // the press is seen in its own cycle
}


void test_row8_soft_fault_edge_gives_idle(void) {
    startRunning();
    setSoft(true);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
}


void test_row9_short_press_restarts_after_soft_fault(void) {
    startRunning();
    setSoft(true);
    cycleAll();
    setSoft(false);   // the source is back
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
    TEST_ASSERT_FALSE_MESSAGE(keyActive(), "the request survived the stop");
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row10_short_press_while_running_changes_nothing(void) {
    startRunning();
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), rl());
}


  /** Row 12: soft fault still raised, IDLE: neither a short press nor the key restarts (review 05, BUG03). */
void test_row12_no_restart_while_the_soft_fault_holds(void) {
    startRunning();
    setSoft(true);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());

    cycleAll();                                                   // the fault holds
    pressKeyBtn();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "a short press restarted during the soft fault");
    pressKeyBtn();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "the key restarted during the soft fault");

    setSoft(false);                                               // the fault clears: no restart by itself ...
    cycleAll();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "the key turned during the fault restarted at its end");
    pressKeyBtn();                                                // ... a press restarts
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row11_short_press_does_not_leave_halt(void) {
    startRunning();
    setHard(true);
    cycleAll();
    setHard(false);
    cycleAll();
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), rl());
}


// =============================================================================
// START REFUSED WHILE AN INPUT IS HELD (INPUTS_SAFE_INIT, review 08)
// =============================================================================

void test_row13_the_key_does_not_start_with_an_input_held(void) {
    cycleAll();
    setInputsSafe(false);                                         // a stick held
    pressKeyBtn();                                                // the key turned
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "the key started with an input held");

    setInputsSafe(true);                                          // the stick released
    for (int i = 0; i < 5; i++) cycleAll();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "a refused start came back by itself");
    TEST_ASSERT_FALSE_MESSAGE(keyActive(), "the refused request stayed pending");

    pressKeyBtn();                                                // pressed again: it starts
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row14_the_restart_does_not_start_with_an_input_held(void) {
    startRunning();
    setSoft(true);
    cycleAll();
    setSoft(false);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());

    setInputsSafe(false);
    pressKeyBtn();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "a short press started with an input held");
    cycleAll();

    setInputsSafe(true);
    cycleAll();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "a refused start came back by itself");
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row15_never_written_the_key_does_not_start(void) {
    const DigitalComBusID id = DigitalComBusID::INPUTS_SAFE_INIT;
    TEST_ASSERT_FALSE_MESSAGE(comBus.digitalBus[static_cast<uint8_t>(id)].safe, "the safe value of INPUTS_SAFE_INIT lets a start through");

    setInputsSafe(comBus.digitalBus[static_cast<uint8_t>(id)].safe);
    cycleAll();
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
}


void test_row16_key_and_rest_in_the_same_cycle_start(void) {
    cycleAll();
    setInputsSafe(false);
    cycleAll();
    setInputsSafe(true);                                          // released ...
    setKeyBtn(true);                                              // ... and the key, in the same cycle
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row17_only_the_start_is_refused(void) {
    startRunning();
    setInputsSafe(false);
    for (int i = 0; i < 5; i++) cycleAll();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::RUNNING), rl(), "an input held stopped a running machine");

    holdKeyOff();                                                 // key off while steering
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::TURNING_OFF), rl(), "the key off was refused");

    setUp();                                                      // HALT
    startRunning();
    setHard(true);
    setInputsSafe(false);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), rl());

    setUp();                                                      // soft fault
    startRunning();
    setInputsSafe(false);
    setSoft(true);
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
}


// =============================================================================
// THE KEY AS A SUBSYSTEM  (the request is consumed when the machine stops; the sleep timeout)
// =============================================================================

void test_row18_the_request_is_consumed_when_the_machine_stops_and_stops_nothing(void) {
    startRunning();
    setRunLevel(RunLevel::IDLE);                                  // the idle timeout, or anything else, stops the machine
    cycleAll();
    TEST_ASSERT_FALSE_MESSAGE(keyActive(), "the request survived IDLE");
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "consuming the request started a shutdown");

    setRunLevel(RunLevel::SLEEPING);                              // and SLEEPING, and HALT
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::SLEEPING), rl());
    TEST_ASSERT_FALSE(keyActive());
}


void test_row18_a_running_machine_keeps_its_request(void) {
    startRunning();
    for (int i = 0; i < 10; i++) cycleAll();
    TEST_ASSERT_TRUE(keyActive());
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), rl());
}


void test_row19_idle_for_fifteen_minutes_goes_to_sleep_and_a_press_wakes_it(void) {
    cycleAll();                                                   // IDLE: the window opens
    s_nowMs += 15u * 60u * 1000u - 1u;
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());

    s_nowMs += 1u;
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::SLEEPING), rl());

    pressKeyBtn();                                                // the key: STARTING, from SLEEPING too
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row19_a_machine_that_runs_never_sleeps(void) {
    startRunning();
    setInputsSafe(false);                                         // an input held: no idle timeout either
    for (int i = 0; i < 40; i++) {
        s_nowMs += 60u * 1000u;
        cycleAll();
    }
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), rl());
}


// =============================================================================
// THE RUNNER: CENTRED CHANNELS AND THE ENDS OF THE BUS
// =============================================================================

  /** A centred channel goes through the runner (logical in, logical out) and comes back unchanged. */
void test_runner_gives_a_centred_channel_back_as_it_was(void) {
    CbChain copy = { .name      = "copy",
                     .inCh      = AnalogComBusID::BRAKE_STICK,
                     .outCh     = AnalogComBusID::BRAKE_STICK,
                     .procs     = nullptr,
                     .procCount = 0u };
    const uint16_t raws[] = { 0u, 1u, CbusNeutral, 40000u, 65535u };

    for (uint16_t raw : raws) {
        comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::BRAKE_STICK)].value = raw;
        proc_chain_step(copy, comBus);
        TEST_ASSERT_EQUAL_UINT16(raw, comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::BRAKE_STICK)].value);
    }
}

  /** A negative value written to an uncentred channel is held at 0, it does not wrap. */
void test_runner_holds_a_value_beyond_the_bus_at_its_end(void) {
    CbChain copy = { .name      = "copy",
                     .inCh      = AnalogComBusID::BRAKE_STICK,    // centred: read signed
                     .outCh     = AnalogComBusID::BRAKE_BUS,      // uncentred
                     .procs     = nullptr,
                     .procCount = 0u };

    comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::BRAKE_STICK)].value = 0u;       // -32767
    proc_chain_step(copy, comBus);
    TEST_ASSERT_EQUAL_UINT16(0u, comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::BRAKE_BUS)].value);

    comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::BRAKE_STICK)].value = 65535u;   // +32768
    proc_chain_step(copy, comBus);
    TEST_ASSERT_EQUAL_UINT16(32768u, comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::BRAKE_BUS)].value);
}


// =============================================================================
// THE RUNNER: THE SNAPSHOT OF THE PREVIOUS LOOP
// =============================================================================

  /** A processor that passes its secondary input on as the pipeline value. */
static void takeSecondaryIn(CbProc* proc, int32_t& value, bool& /*claimed*/) {
    value = proc->inValue;
}

static uint16_t rawA(AnalogComBusID id) { return comBus.analogBus[static_cast<uint8_t>(id)].value; }
static void     setRawA(AnalogComBusID id, uint16_t v) { comBus.analogBus[static_cast<uint8_t>(id)].value = v; }

  /** A step that reads the snapshot sees the bus as it was when the snapshot was taken, not as a section has written it since. */
void test_a_step_reads_the_previous_loop_from_the_snapshot(void) {
    CbProc procs[] = { { .name = "prev", .inCh = AnalogComBusID::BRAKE_BUS, .inPrev = true, .fn = takeSecondaryIn } };
    CbChain chain  = { .name = "c", .inCh = AnalogComBusID::TRACTION_BUS, .outCh = AnalogComBusID::BRAKE_BUS,
                       .procs = procs, .procCount = 1u };
    CbSnapshot snap = {};

    setRawA(AnalogComBusID::BRAKE_BUS, 1000u);
    proc_chain_snapshot(comBus, snap);
    setRawA(AnalogComBusID::BRAKE_BUS, 2000u);           // a section of this loop wrote the bus again

    proc_chain_step(chain, comBus, &snap);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(1000u, rawA(AnalogComBusID::BRAKE_BUS), "the step did not read the snapshot");
}

  /** Without the mark, the step reads the bus as it is now. */
void test_a_step_without_the_mark_reads_the_bus_now(void) {
    CbProc procs[] = { { .name = "now", .inCh = AnalogComBusID::BRAKE_BUS, .fn = takeSecondaryIn } };
    CbChain chain  = { .name = "c", .inCh = AnalogComBusID::TRACTION_BUS, .outCh = AnalogComBusID::BRAKE_BUS,
                       .procs = procs, .procCount = 1u };
    CbSnapshot snap = {};

    setRawA(AnalogComBusID::BRAKE_BUS, 1000u);
    proc_chain_snapshot(comBus, snap);
    setRawA(AnalogComBusID::BRAKE_BUS, 2000u);

    proc_chain_step(chain, comBus, &snap);
    TEST_ASSERT_EQUAL_UINT16(2000u, rawA(AnalogComBusID::BRAKE_BUS));
}

  /** A centred channel is read from the snapshot as its logical value, like from the bus. */
void test_the_snapshot_gives_a_centred_channel_its_logical_value(void) {
    CbProc procs[] = { { .name = "prev", .inCh = AnalogComBusID::BRAKE_STICK, .inPrev = true, .fn = takeSecondaryIn } };
    CbChain chain  = { .name = "c", .inCh = AnalogComBusID::BRAKE_STICK, .outCh = AnalogComBusID::BRAKE_STICK,
                       .procs = procs, .procCount = 1u };
    CbSnapshot snap = {};

    setRawA(AnalogComBusID::BRAKE_STICK, 40000u);
    proc_chain_snapshot(comBus, snap);
    setRawA(AnalogComBusID::BRAKE_STICK, 50000u);

    proc_chain_step(chain, comBus, &snap);
    TEST_ASSERT_EQUAL_UINT16(40000u, rawA(AnalogComBusID::BRAKE_STICK));
}

  /** Without a snapshot, a step that asked for the previous loop reads the bus: nothing breaks. */
void test_without_a_snapshot_the_previous_loop_is_the_bus(void) {
    CbProc procs[] = { { .name = "prev", .inCh = AnalogComBusID::BRAKE_BUS, .inPrev = true, .fn = takeSecondaryIn } };
    CbChain chain  = { .name = "c", .inCh = AnalogComBusID::TRACTION_BUS, .outCh = AnalogComBusID::BRAKE_BUS,
                       .procs = procs, .procCount = 1u };

    setRawA(AnalogComBusID::BRAKE_BUS, 2000u);
    proc_chain_step(chain, comBus);
    TEST_ASSERT_EQUAL_UINT16(2000u, rawA(AnalogComBusID::BRAKE_BUS));
}


  /** A step that replaces the pipeline value does not touch the bus: a later step still reads what the bus held. */
void test_a_step_that_replaces_the_value_leaves_the_bus_to_the_next_step(void) {
    CbProc procs[] = { { .name = "load", .inCh = AnalogComBusID::BRAKE_STICK, .fn = cb_in_fn },
                       { .name = "max",  .inCh = AnalogComBusID::BRAKE_BUS,   .fn = cb_max_of_two_fn } };
    CbChain chain  = { .name = "c", .inCh = AnalogComBusID::BRAKE_BUS, .outCh = AnalogComBusID::BRAKE_BUS,
                       .procs = procs, .procCount = 2u };

    setRawA(AnalogComBusID::BRAKE_BUS, 100u);                     // the pedal, written earlier
    setRawA(AnalogComBusID::BRAKE_STICK, CbusNeutral + 50u);      // +50: less than the pedal
    proc_chain_step(chain, comBus);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(100u, rawA(AnalogComBusID::BRAKE_BUS), "the pedal was lost");

    setRawA(AnalogComBusID::BRAKE_BUS, 100u);
    setRawA(AnalogComBusID::BRAKE_STICK, CbusNeutral + 300u);     // +300: more than the pedal
    proc_chain_step(chain, comBus);
    TEST_ASSERT_EQUAL_UINT16(300u, rawA(AnalogComBusID::BRAKE_BUS));
}


// =============================================================================
// THE RUNNER: A BLOCK
// =============================================================================

struct SumIo {
    int32_t now;      ///< read: a centred bus, as it is now
    int32_t before;   ///< read: an uncentred bus, as it was at the end of the previous loop
    int32_t sum;      ///< written: an uncentred bus
    int32_t back;     ///< written: a centred bus
};

  /** The block under test: the sum of what it reads, and the opposite of `now`. */
static void sumBlock(const void* /*cfg*/, void* /*state*/, void* io) {
    SumIo* p = static_cast<SumIo*>(io);
    p->sum  = p->now + p->before;
    p->back = -p->now;
}

static const CbBlockBinding kSumReads[] = {
    { offsetof(SumIo, now),    AnalogComBusID::BRAKE_STICK, false },    // centred: read signed
    { offsetof(SumIo, before), AnalogComBusID::BRAKE_BUS,   true  },    // the previous loop
};
static const CbBlockBinding kSumWrites[] = {
    { offsetof(SumIo, sum),  AnalogComBusID::BRAKE_BUS,   false },
    { offsetof(SumIo, back), AnalogComBusID::BRAKE_STICK, false },
};

  /** The runner fills the block from the buses (the snapshot for the buses of the other chains), then writes its fields back. */
void test_a_block_is_filled_called_and_written_back(void) {
    SumIo io {};
    CbBlock m = { .name = "sum", .fn = sumBlock, .cfg = nullptr, .state = nullptr, .io = &io,
                   .reads = kSumReads, .readCount = 2u, .writes = kSumWrites, .writeCount = 2u };
    CbSnapshot snap = {};

    setRawA(AnalogComBusID::BRAKE_BUS, 100u);
    setRawA(AnalogComBusID::BRAKE_STICK, CbusNeutral + 5u);       // +5
    proc_chain_snapshot(comBus, snap);
    setRawA(AnalogComBusID::BRAKE_BUS, 9999u);                    // written again since

    proc_block_step(m, comBus, &snap);

    TEST_ASSERT_EQUAL_INT32(5, io.now);
    TEST_ASSERT_EQUAL_INT32_MESSAGE(100, io.before, "the block did not get the snapshot");
    TEST_ASSERT_EQUAL_UINT16(105u, rawA(AnalogComBusID::BRAKE_BUS));                       // 5 + 100
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(CbusNeutral - 5u, rawA(AnalogComBusID::BRAKE_STICK),
                                     "a centred bus must be written back as its raw value");
}

  // =============================================================================
// IDLE TIMEOUT  (the key on and every input of the operator at rest for 2 min → the key falls → TURNING_OFF)
// =============================================================================

static constexpr uint32_t kIdleMs = 2u * 60u * 1000u;

void test_idle_timeout_the_inputs_at_rest_cut_the_contact_after_two_minutes(void) {
    startRunning();
    setInputsSafe(true);
    cycleAll();                                                   // the window opens

    s_nowMs += kIdleMs - 1u;
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), rl());
    TEST_ASSERT_TRUE(keyActive());

    s_nowMs += 1u;
    cycleAll();                                                   // the key falls: the runlevel chain stops the machine
    TEST_ASSERT_FALSE_MESSAGE(keyActive(), "the idle timeout did not lower the key");
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::TURNING_OFF), rl(), "the idle timeout must go through TURNING_OFF");

    setRunLevel(RunLevel::IDLE);                                  // main.cpp: TURNING_OFF → IDLE
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
    TEST_ASSERT_FALSE(keyActive());
}

void test_idle_timeout_an_input_that_moves_restarts_the_two_minutes(void) {
    startRunning();
    setInputsSafe(true);
    cycleAll();

    s_nowMs += 100u * 1000u;                                      // 100 s at rest, then a stick moves
    setInputsSafe(false);
    cycleAll();

    setInputsSafe(true);
    cycleAll();                                                   // at rest again: a full time from here
    s_nowMs += kIdleMs - 1u;
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), rl());

    s_nowMs += 1u;
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::TURNING_OFF), rl());
}

void test_idle_timeout_an_input_held_keeps_the_machine_running(void) {
    startRunning();
    setInputsSafe(false);

    for (uint8_t i = 0u; i < 20u; ++i) {                          // 20 x 30 s = 10 min
        s_nowMs += 30u * 1000u;
        cycleAll();
    }
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), rl());
    TEST_ASSERT_TRUE(keyActive());
}

void test_idle_timeout_a_start_after_a_long_rest_does_not_fall_back_at_once(void) {
    setRunLevel(RunLevel::IDLE);
    setInputsSafe(true);

    for (uint8_t i = 0u; i < 20u; ++i) {                          // 10 min at rest in IDLE: the key is off, nothing counts
        s_nowMs += 30u * 1000u;
        cycleAll();
    }

    startRunning();                                               // the pilot starts the machine
    s_nowMs += 1000u;
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), rl());
    TEST_ASSERT_TRUE(keyActive());
}

void test_idle_timeout_does_not_leave_halt(void) {
    setRunLevel(RunLevel::HALT);
    setInputsSafe(true);
    cycleAll();
    s_nowMs += 2u * kIdleMs;
    cycleAll();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), rl());
}


// =============================================================================
// HALT IS ONE-WAY  (runlevel_after_halt(), called by the state machine of main.cpp each loop)
// =============================================================================

void test_halt_once_halt_stays_whatever_a_chain_wrote(void) {
    const RunLevel others[] = { RunLevel::IDLE, RunLevel::STARTING, RunLevel::RUNNING, RunLevel::TURNING_OFF,
                                RunLevel::SLEEPING, RunLevel::NOT_YET_SET };

    for (const RunLevel rl : others) {
        TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), static_cast<int>(runlevel_after_halt(RunLevel::HALT, rl)));
    }
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), static_cast<int>(runlevel_after_halt(RunLevel::HALT, RunLevel::HALT)));
}

void test_halt_before_it_every_run_level_moves_freely(void) {
    const RunLevel others[] = { RunLevel::NOT_YET_SET, RunLevel::IDLE, RunLevel::STARTING, RunLevel::RUNNING,
                                RunLevel::TURNING_OFF, RunLevel::SLEEPING };

    for (const RunLevel last : others) {
        TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE),  static_cast<int>(runlevel_after_halt(last, RunLevel::IDLE)));
        TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT),  static_cast<int>(runlevel_after_halt(last, RunLevel::HALT)));
        TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), static_cast<int>(runlevel_after_halt(last, RunLevel::RUNNING)));
    }
}


void test_blocks_run_in_order(void) {
    SumIo a {}, b {};
    CbBlock ms[] = {
        { .name = "a", .fn = sumBlock, .cfg = nullptr, .state = nullptr, .io = &a,
          .reads = kSumReads, .readCount = 2u, .writes = kSumWrites, .writeCount = 2u },
        { .name = "b", .fn = sumBlock, .cfg = nullptr, .state = nullptr, .io = &b,
          .reads = kSumReads, .readCount = 2u, .writes = kSumWrites, .writeCount = 2u },
    };

    setRawA(AnalogComBusID::BRAKE_BUS, 10u);
    setRawA(AnalogComBusID::BRAKE_STICK, CbusNeutral + 1u);       // +1
    proc_block_update(ms, 2u, comBus);                           // no snapshot: the previous loop is the bus

    TEST_ASSERT_EQUAL_INT32(1, a.now);
    TEST_ASSERT_EQUAL_INT32_MESSAGE(-1, b.now, "the second block did not see what the first one wrote");
}


// =============================================================================
// RUNNER
// =============================================================================

void setup() {
    delay(2000u);
    UNITY_BEGIN();

    RUN_TEST(test_row1_hard_fault_gives_halt);
    RUN_TEST(test_row2_halt_stays_when_hard_fault_clears);
    RUN_TEST(test_row3_key_does_not_leave_halt);
    RUN_TEST(test_row4_soft_fault_does_not_turn_halt_into_idle);
    RUN_TEST(test_row5_reboot_leaves_halt);
    RUN_TEST(test_row7_key_starts_from_idle);
    RUN_TEST(test_row8_soft_fault_edge_gives_idle);
    RUN_TEST(test_row9_short_press_restarts_after_soft_fault);
    RUN_TEST(test_row10_short_press_while_running_changes_nothing);
    RUN_TEST(test_row11_short_press_does_not_leave_halt);
    RUN_TEST(test_row12_no_restart_while_the_soft_fault_holds);
    RUN_TEST(test_row13_the_key_does_not_start_with_an_input_held);
    RUN_TEST(test_row14_the_restart_does_not_start_with_an_input_held);
    RUN_TEST(test_row15_never_written_the_key_does_not_start);
    RUN_TEST(test_row16_key_and_rest_in_the_same_cycle_start);
    RUN_TEST(test_row17_only_the_start_is_refused);
    RUN_TEST(test_row18_the_request_is_consumed_when_the_machine_stops_and_stops_nothing);
    RUN_TEST(test_row18_a_running_machine_keeps_its_request);
    RUN_TEST(test_row19_idle_for_fifteen_minutes_goes_to_sleep_and_a_press_wakes_it);
    RUN_TEST(test_row19_a_machine_that_runs_never_sleeps);
    RUN_TEST(test_runner_gives_a_centred_channel_back_as_it_was);
    RUN_TEST(test_runner_holds_a_value_beyond_the_bus_at_its_end);
    RUN_TEST(test_a_step_reads_the_previous_loop_from_the_snapshot);
    RUN_TEST(test_a_step_without_the_mark_reads_the_bus_now);
    RUN_TEST(test_the_snapshot_gives_a_centred_channel_its_logical_value);
    RUN_TEST(test_without_a_snapshot_the_previous_loop_is_the_bus);
    RUN_TEST(test_a_step_that_replaces_the_value_leaves_the_bus_to_the_next_step);
    RUN_TEST(test_a_block_is_filled_called_and_written_back);
    RUN_TEST(test_blocks_run_in_order);
    RUN_TEST(test_idle_timeout_the_inputs_at_rest_cut_the_contact_after_two_minutes);
    RUN_TEST(test_idle_timeout_an_input_that_moves_restarts_the_two_minutes);
    RUN_TEST(test_idle_timeout_an_input_held_keeps_the_machine_running);
    RUN_TEST(test_idle_timeout_a_start_after_a_long_rest_does_not_fall_back_at_once);
    RUN_TEST(test_idle_timeout_does_not_leave_halt);
    RUN_TEST(test_halt_once_halt_stays_whatever_a_chain_wrote);
    RUN_TEST(test_halt_before_it_every_run_level_moves_freely);

    UNITY_END();
}

void loop() {}
