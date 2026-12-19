/*!****************************************************************************
 * @file  cb_time.h
 * @brief Clock of the processors: `millis()` in production, replaceable by a test.
 *
 * @details A processor never calls `millis()` itself: it calls `cb_now_ms()`.
 *   In production the two are the same.  A test installs its own source with
 *   `cb_time_set_source()` and plays any hour it wants, a counter close to its
 *   wrap-around to zero (49.7 days) included.
 *
 *   Rule for the processors (WIP ComBus processors, section 5.5, T2): a time
 *   window is a flag and a start, compared with an unsigned subtraction
 *   (`now - start < duration`).  An absolute deadline is never stored, and `0`
 *   is never used as a "no window" marker.
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <Arduino.h>  // millis()


/** @brief Source of the hour, in milliseconds. */

using CbNowFn = uint32_t (*)();


/**
 * @brief The source installed by a test.
 *
 * @details nullptr in production: `cb_now_ms()` then reads `millis()`.
 */

inline CbNowFn gCbNowFn = nullptr;


/**
 * @brief Hour of the processors, in milliseconds.
 *
 * @return `millis()`, or the hour given by the source a test installed.
 */

inline uint32_t cb_now_ms()
{
		// Check whether a test installed its own source
	return (gCbNowFn != nullptr) ? gCbNowFn() : millis();
}


/**
 * @brief Install the source of the hour (tests only).
 *
 * @param fn  Source of the hour; nullptr gives `millis()` back.
 */

inline void cb_time_set_source(CbNowFn fn)
{
		// Set the source
	gCbNowFn = fn;
}

// EOF cb_time.h
