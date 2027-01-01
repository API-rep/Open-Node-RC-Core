/******************************************************************************
 * @file  cfg_halt.h
 * @brief The clean stop of a board on an error of its config: it keeps the problems, and stops.
 *
 * @details An error of the config is an error of the firmware, not a fault of the hardware (WIP
 *   Hardware ports §8): the board must not start beyond it.  The checks of the early stage
 *   (cfg_check.h) send their problems here (cfg_halt_sink()); then, when there is one,
 *   cfg_halt() stops the board:
 *   - nothing else is initialised, setup() never returns, loop() is never reached;
 *   - the list of the problems is printed again every few seconds, on the debug port, whatever
 *     the debug flags (a monitor plugged in later still sees it);
 *   - the system keeps running (a delay at each turn): no restart by the watchdog;
 *   - the indicator of errors of the board (a LED, an active buzzer), when it has one, flashes:
 *     three flashes, a pause;
 *   - no other output is touched: they stay in their reset state.
 *
 *   A conflict found later, at the init of the board (the pin registry), is a bug the checks
 *   missed: it stops the board the same way.
 *
 *   Header only: the pin registry calls it, in every env that has the registry.
 *****************************************************************************/
#pragma once

#include <Arduino.h>
#include <stdint.h>

#include <core/system/hw/check/cfg_check.h>       // CfgProblem, CfgReport
#include <core/system/debug/logging/debug.h>      // MonitorBaud



// =============================================================================
// 1. THE PROBLEMS KEPT
// =============================================================================

	/// The most problems kept for the list; beyond, they are counted, not kept.
static constexpr uint8_t kCfgHaltMax = 24u;

	/// The delay between two prints of the list, in the stop.
static constexpr uint32_t kCfgHaltReprintMs = 5000u;


/**
 * @brief The problems kept until the stop.
 */

struct CfgHaltState {
	CfgProblem problem[kCfgHaltMax];   ///< the problems, in the order they were found
	uint8_t    count = 0u;             ///< how many are kept
	uint8_t    lost  = 0u;             ///< how many came beyond kCfgHaltMax
};


	/// The one state of the board.
inline CfgHaltState& cfg_halt_state()
{
	static CfgHaltState state;
	return state;
}


/**
 * @brief Keep one problem for the stop.
 *
 * @param problem  The problem; its texts must live for the whole run (string literals, names of
 *   the tables).
 */

inline void cfg_halt_add(const CfgProblem& problem)
{
	CfgHaltState& state = cfg_halt_state();

	if (state.count < kCfgHaltMax) { state.problem[state.count++] = problem; }
	else if (state.lost < UINT8_MAX) { ++state.lost; }
}


	/// The number of problems found so far, kept or not.
inline uint16_t cfg_halt_count()
{
	return static_cast<uint16_t>(cfg_halt_state().count) + cfg_halt_state().lost;
}


	/// Forget the problems: for the tests only.
inline void cfg_halt_clear()
{
	cfg_halt_state().count = 0u;
	cfg_halt_state().lost  = 0u;
}


	/// The receiver of the checks: each problem is kept.
inline void cfg_halt_receive(void*, const CfgProblem& problem) { cfg_halt_add(problem); }


	/// Where the checks of the early stage send their problems.
inline CfgReport cfg_halt_sink() { return { cfg_halt_receive, nullptr }; }



// =============================================================================
// 2. THE INDICATOR OF ERRORS
// =============================================================================

/**
 * @brief The indicator of errors of the board: a LED or an active buzzer, on one pin.
 *
 * @details The board gives its pin in clear (ErrIndicatorPin, -1: none).  Taken by the early stage,
 *   before its checks; flashed by the stop; released when the early stage succeeds, its pin back
 *   to an input, free for the device of its port.  Driven directly: no ComBus, no device.
 */

struct CfgHaltIndicator {
	int16_t pin        = -1;      ///< its pin; -1: none, or released
	bool    activeHigh = true;    ///< true: on at the high level
};


	/// The one indicator of the board.
inline CfgHaltIndicator& cfg_halt_indicator()
{
	static CfgHaltIndicator ind;
	return ind;
}


	/// Light the indicator, or put it off; nothing when none is held.
inline void cfg_halt_indicator_write(bool lit)
{
	const CfgHaltIndicator& ind = cfg_halt_indicator();

		// Check
	if (ind.pin < 0) { return; }

	digitalWrite(static_cast<uint8_t>(ind.pin), (lit == ind.activeHigh) ? HIGH : LOW);
}


	/// Take the indicator: its pin as an output, off.  A pin below 0: none, nothing done.
inline void cfg_halt_indicator_begin(int16_t pin, bool activeHigh)
{
		// Check
	if (pin < 0) { return; }

	pinMode(static_cast<uint8_t>(pin), OUTPUT);
	cfg_halt_indicator() = { pin, activeHigh };
	cfg_halt_indicator_write(false);
}


	/// Give its pin back: off, then an input, its reset state.
inline void cfg_halt_indicator_release()
{
	CfgHaltIndicator& ind = cfg_halt_indicator();

		// Check
	if (ind.pin < 0) { return; }

	cfg_halt_indicator_write(false);
	pinMode(static_cast<uint8_t>(ind.pin), INPUT);
	ind.pin = -1;
}


/**
 * @brief Whether the indicator is lit at a moment of the stop: three flashes of 150 ms, then a
 *   pause of 1 s.
 *
 * @param ms  The time since the stop started.
 * @return true when lit.
 */

inline bool cfg_halt_indicator_lit(uint32_t ms)
{
	const uint32_t t = ms % 1900u;

	return t < 900u && (t % 300u) < 150u;
}



// =============================================================================
// 3. THE STOP
// =============================================================================

/**
 * @brief Print the list of the problems, on the debug port, whatever the debug flags.
 */

inline void cfg_halt_print()
{
	const CfgHaltState& state = cfg_halt_state();

	Serial.printf("\n[CONFIG] REFUSED: %u problem(s), the firmware stops here\n", (unsigned)cfg_halt_count());

	for (uint8_t i = 0u; i < state.count; ++i) {
		const CfgProblem& p = state.problem[i];

		Serial.printf("  - %s: %s", p.what ? p.what : "?", p.first ? p.first : "?");
		if (p.second != nullptr) { Serial.printf(" / %s", p.second); }
		if (p.port   != nullptr) { Serial.printf(", on %s", p.port); }
		if (p.pin    >= 0)       { Serial.printf(" (GPIO%d)", (int)p.pin); }
		Serial.printf("\n");
	}

	if (state.lost > 0u) { Serial.printf("  … and %u more, not kept\n", (unsigned)state.lost); }
}


/**
 * @brief Stop the board: the list printed again and again, nothing else ever runs.
 *
 * @details Steps, forever:
 *   1. print the list;
 *   2. wait kCfgHaltReprintMs, by small delays: the system keeps running, no restart; the
 *      indicator follows its rhythm (nothing when none is held).
 *   The debug port is opened again first: the stop may come before it, or without it.
 */

[[noreturn]] inline void cfg_halt()
{
	Serial.begin(MonitorBaud);

	const uint32_t start = millis();

	for (;;) {
			// 1. The list
		cfg_halt_print();

			// 2. The wait
		for (uint32_t waited = 0u; waited < kCfgHaltReprintMs; waited += 50u) {
			cfg_halt_indicator_write(cfg_halt_indicator_lit(millis() - start));
			delay(50u);
		}
	}
}

// EOF cfg_halt.h
