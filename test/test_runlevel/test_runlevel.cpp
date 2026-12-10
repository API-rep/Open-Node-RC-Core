/******************************************************************************
 * @file test_runlevel.cpp
 * @brief Runlevel chain of the Volvo: HALT held until a reboot.
 *
 * @details The real chain (kRunlevelProcs, runlevel_config.h) runs through the
 *   real runner (proc_chain_step), one call = one cycle.  The levers
 *   (FAILSAFE_HARD, FAILSAFE_SOFT, KEY_ACTIVE) and RUNLEVEL are written
 *   directly on the bus, as their sources would.
 *
 *   Rows of the table validated by the owner:
 *     1  RUNNING, hard fault → HALT;
 *     2  HALT, hard fault cleared → stays HALT;
 *     3  HALT, fault cleared, key pressed → stays HALT (was STARTING);
 *     4  soft fault raised during HALT, hard fault cleared → stays HALT (was IDLE);
 *     5  reboot (RUNLEVEL back to its init value IDLE) → IDLE, the key starts again;
 *     7  IDLE, key pressed → STARTING;
 *     8  RUNNING, soft fault rising edge → IDLE;
 *     9  IDLE after a soft fault, KEY_ACTIVE still 1, short press of KEY_BTN → STARTING;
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
 *   Row 6 (unknown value → HALT) is in main.cpp: build and review only.
 *
 *   Then the brake input chain of the Volvo (INPUT_BRAKE, kBrakeInputProcs):
 *   BRAKE_STICK released at neutral → BRAKE_BUS 0, full at max → max.
 *
 *   No jumper needed.  Run: pio test -e test_runlevel
 *****************************************************************************/

#include <Arduino.h>
#include <unity.h>
#include <iterator>   // std::size

#include "combus.h"
#include <core/system/combus/combus_defs.h>
#include <core/system/combus/processors/proc_chain.h>
#include <core/system/combus/processors/base/cb_runlevel.h>

  // The chain under test, with the context its umbrella (proc_config.cpp) gives it.
#include <machines/config/machines/volvo_A60H_bruder/combus/processors/input/runlevel_config.h>

  // The brake input chain, with its context.
#include <core/system/combus/processors/math/cb_center.h>
#include <core/system/combus/processors/math/cb_abs.h>
#include <core/system/combus/processors/math/cb_scale.h>
#include <core/system/combus/combus_res.h>   // CbusNeutral
#include <combus_chain_brake_input.h>   // generated from brake_input.cbchain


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


static void setRunLevel(RunLevel rl) { comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::RUNLEVEL)].value = static_cast<uint16_t>(rl); }
static RunLevel runLevel(void)       { return static_cast<RunLevel>(comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::RUNLEVEL)].value); }
static void setHard(bool v)          { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::FAILSAFE_HARD)].value = v; }
static void setSoft(bool v)          { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::FAILSAFE_SOFT)].value = v; }
static void setKey(bool v)           { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::KEY_ACTIVE)].value = v; }
static void setKeyBtn(bool v)        { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::KEY_BTN)].value = v; }
static void setInputsSafe(bool v)    { comBus.digitalBus[static_cast<uint8_t>(DigitalComBusID::INPUTS_SAFE_INIT)].value = v; }

  /** One cycle of the runlevel chain. */
static void cycle(void) { proc_chain_step(s_chain, comBus); }


  /** Fresh start: levers at rest, edge memories cleared, RUNLEVEL at its init value. */
void setUp(void) {
    setHard(false);
    setSoft(false);
    setKey(false);
    setKeyBtn(false);
    setInputsSafe(true);   // the source manager found the inputs at rest
    gRunlevelOnceState   = {};
    gResumeOnceState     = {};
    setRunLevel(RunLevel::IDLE);
}

void tearDown(void) {}


  /** From IDLE, the key brings the machine to RUNNING (as main.cpp would after STARTING). */
static void startRunning(void) {
    setKey(true);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), static_cast<int>(runLevel()));
    setRunLevel(RunLevel::RUNNING);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), static_cast<int>(runLevel()));
}


// =============================================================================
// ROWS
// =============================================================================

void test_row1_hard_fault_gives_halt(void) {
    startRunning();
    setHard(true);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), static_cast<int>(runLevel()));
}


void test_row2_halt_stays_when_hard_fault_clears(void) {
    startRunning();
    setHard(true);
    cycle();
    setHard(false);
    for (int i = 0; i < 5; i++) cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), static_cast<int>(runLevel()));
}


void test_row3_key_does_not_leave_halt(void) {
    startRunning();
    setHard(true);
    cycle();
    setHard(false);
    cycle();
    setKey(false);   // key off ...
    cycle();
    setKey(true);    // ... and on again
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), static_cast<int>(runLevel()));
}


void test_row4_soft_fault_does_not_turn_halt_into_idle(void) {
    startRunning();
    setHard(true);
    cycle();
    setSoft(true);   // soft fault raised while the hard one holds
    cycle();
    setHard(false);  // hard fault clears, the soft one stays
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), static_cast<int>(runLevel()));
}


void test_row5_reboot_leaves_halt(void) {
    startRunning();
    setHard(true);
    cycle();
    setHard(false);
    cycle();

    setUp();         // reboot: init.cpp writes RUNLEVEL = IDLE, the chain states restart at zero
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), static_cast<int>(runLevel()));
    setKey(true);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), static_cast<int>(runLevel()));
}


void test_row7_key_starts_from_idle(void) {
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), static_cast<int>(runLevel()));
    setKey(true);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), static_cast<int>(runLevel()));
}


void test_row8_soft_fault_edge_gives_idle(void) {
    startRunning();
    setSoft(true);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), static_cast<int>(runLevel()));
}


  /** A short press of the key: pressed one cycle, released the next. */
static void pressKeyBtn(void) {
    setKeyBtn(true);
    cycle();
    setKeyBtn(false);
}


void test_row9_short_press_resumes_after_soft_fault(void) {
    startRunning();
    setSoft(true);
    cycle();
    setSoft(false);   // the source is back; KEY_ACTIVE is still 1
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), static_cast<int>(runLevel()));
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), static_cast<int>(runLevel()));
}


void test_row10_short_press_while_running_changes_nothing(void) {
    startRunning();
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::RUNNING), static_cast<int>(runLevel()));
}


  /** Row 12: soft fault still raised, IDLE: neither a short press nor the key restarts (review 05, BUG03). */
void test_row12_no_restart_while_the_soft_fault_holds(void) {
    startRunning();
    setSoft(true);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), static_cast<int>(runLevel()));

    cycle();                                                      // the fault holds
    pressKeyBtn();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), static_cast<int>(runLevel()), "a short press restarted during the soft fault");
    cycle();

    setKey(false);                                                // key off ...
    cycle();
    setKey(true);                                                 // ... and on again
    cycle();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), static_cast<int>(runLevel()), "the key restarted during the soft fault");

    setSoft(false);                                               // the fault clears: no restart by itself ...
    cycle();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), static_cast<int>(runLevel()), "the key turned during the fault restarted at its end");
    pressKeyBtn();                                                // ... a press restarts
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), static_cast<int>(runLevel()));
}


void test_row11_short_press_does_not_leave_halt(void) {
    startRunning();
    setHard(true);
    cycle();
    setHard(false);
    cycle();
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), static_cast<int>(runLevel()));
}


// =============================================================================
// START REFUSED WHILE AN INPUT IS HELD (INPUTS_SAFE_INIT, review 08)
// =============================================================================

static int rl(void) { return static_cast<int>(runLevel()); }


void test_row13_the_key_does_not_start_with_an_input_held(void) {
    cycle();
    setInputsSafe(false);                                         // a stick held
    setKey(true);                                                 // the key turned
    cycle();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "the key started with an input held");

    setInputsSafe(true);                                          // the stick released, the key still on
    for (int i = 0; i < 5; i++) cycle();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "a refused start came back by itself");

    pressKeyBtn();                                                // pressed again: it starts
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row14_the_resume_does_not_start_with_an_input_held(void) {
    startRunning();
    setSoft(true);
    cycle();
    setSoft(false);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());

    setInputsSafe(false);
    pressKeyBtn();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "a short press started with an input held");
    cycle();

    setInputsSafe(true);
    cycle();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::IDLE), rl(), "a refused start came back by itself");
    pressKeyBtn();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row15_never_written_the_key_does_not_start(void) {
    const DigitalComBusID id = DigitalComBusID::INPUTS_SAFE_INIT;
    TEST_ASSERT_FALSE_MESSAGE(comBus.digitalBus[static_cast<uint8_t>(id)].safe, "the safe value of INPUTS_SAFE_INIT lets a start through");

    setInputsSafe(comBus.digitalBus[static_cast<uint8_t>(id)].safe);
    cycle();
    setKey(true);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
}


void test_row16_key_and_rest_in_the_same_cycle_start(void) {
    cycle();
    setInputsSafe(false);
    cycle();
    setInputsSafe(true);                                          // released ...
    setKey(true);                                                 // ... and the key, in the same cycle
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::STARTING), rl());
}


void test_row17_only_the_start_is_refused(void) {
    startRunning();
    setInputsSafe(false);
    for (int i = 0; i < 5; i++) cycle();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::RUNNING), rl(), "an input held stopped a running machine");

    setKey(false);                                                // key off while steering
    cycle();
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(RunLevel::TURNING_OFF), rl(), "the key off was refused");

    setUp();                                                      // HALT
    startRunning();
    setHard(true);
    setInputsSafe(false);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::HALT), rl());

    setUp();                                                      // soft fault
    startRunning();
    setInputsSafe(false);
    setSoft(true);
    cycle();
    TEST_ASSERT_EQUAL(static_cast<int>(RunLevel::IDLE), rl());
}


// =============================================================================
// BRAKE INPUT CHAIN (INPUT_BRAKE: BRAKE_STICK -> BRAKE_BUS)
// The input is released at neutral, BRAKE_BUS at 0: the real chain
// (kBrakeInputChain) run by the real runner, from the bus to the bus.
// =============================================================================

  /** One pass of the brake chain with `stick` (raw) on BRAKE_STICK; what it leaves on BRAKE_BUS. */
static uint16_t brake(uint16_t stick) {
    comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::BRAKE_STICK)].value = stick;
    proc_chain_step(kBrakeInputChain, comBus);
    return comBus.analogBus[static_cast<uint8_t>(AnalogComBusID::BRAKE_BUS)].value;
}

void test_brake_released_at_neutral(void) {
    TEST_ASSERT_EQUAL_UINT16(0u, brake(CbusNeutral));
}

void test_brake_full_at_max(void) {
    TEST_ASSERT_EQUAL_UINT16(65535u, brake(65535u));
}

void test_brake_half_way(void) {
    TEST_ASSERT_UINT16_WITHIN(2u, 32767u, brake(CbusNeutral + 16384u));
}

void test_brake_below_neutral_brakes_too(void) {
    // abs: a stick pulled below neutral brakes as much (a trigger never goes there)
    TEST_ASSERT_UINT16_WITHIN(2u, 65533u, brake(0u));
}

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
    RUN_TEST(test_row9_short_press_resumes_after_soft_fault);
    RUN_TEST(test_row10_short_press_while_running_changes_nothing);
    RUN_TEST(test_row11_short_press_does_not_leave_halt);
    RUN_TEST(test_row12_no_restart_while_the_soft_fault_holds);
    RUN_TEST(test_row13_the_key_does_not_start_with_an_input_held);
    RUN_TEST(test_row14_the_resume_does_not_start_with_an_input_held);
    RUN_TEST(test_row15_never_written_the_key_does_not_start);
    RUN_TEST(test_row16_key_and_rest_in_the_same_cycle_start);
    RUN_TEST(test_row17_only_the_start_is_refused);

    RUN_TEST(test_brake_released_at_neutral);
    RUN_TEST(test_brake_full_at_max);
    RUN_TEST(test_brake_half_way);
    RUN_TEST(test_brake_below_neutral_brakes_too);
    RUN_TEST(test_runner_gives_a_centred_channel_back_as_it_was);
    RUN_TEST(test_runner_holds_a_value_beyond_the_bus_at_its_end);

    UNITY_END();
}

void loop() {}
