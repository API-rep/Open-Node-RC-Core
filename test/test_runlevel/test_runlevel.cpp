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
#include <machines/config/machines/volvo_A60H_bruder/combus/processors/input/brake_input_config.h>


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

  /** One cycle of the runlevel chain. */
static void cycle(void) { proc_chain_step(s_chain, comBus); }


  /** Fresh start: levers at rest, edge memories cleared, RUNLEVEL at its init value. */
void setUp(void) {
    setHard(false);
    setSoft(false);
    setKey(false);
    setKeyBtn(false);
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
// BRAKE INPUT CHAIN (INPUT_BRAKE: BRAKE_STICK -> BRAKE_BUS)
// The input is released at neutral, BRAKE_BUS at 0: the real proc array
// (kBrakeInputProcs) run on one value, as the runner would.
// =============================================================================

  /** One pass of the brake procs on `stick`; the value they commit to BRAKE_BUS. */
static uint16_t brake(uint16_t stick) {
    uint16_t value   = stick;
    bool     claimed = false;
    for (CbProc& p : kBrakeInputProcs) { p.fn(&p, value, claimed); }
    TEST_ASSERT_FALSE(claimed);
    return value;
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

    RUN_TEST(test_brake_released_at_neutral);
    RUN_TEST(test_brake_full_at_max);
    RUN_TEST(test_brake_half_way);
    RUN_TEST(test_brake_below_neutral_brakes_too);

    UNITY_END();
}

void loop() {}
