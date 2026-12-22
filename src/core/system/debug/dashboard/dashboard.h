/******************************************************************************
 * @file dashboard.h
 * @brief ANSI terminal dashboard — Layer 1 core shell.
 *
 * @details Pure rendering primitives, slot registration, keyboard dispatch,
 *   event ring buffer, and refresh timer.  Zero knowledge of any machine
 *   type, view, or module.
 *
 *   Module views (Layer 3) call the frame primitives and utility helpers
 *   declared here to compose their own screens.
 *
 *   All public functions degrade to inline no-ops when DEBUG_DASHBOARD is
 *   not defined — callers compile cleanly in release builds without any
 *   #ifdef guards.
 *****************************************************************************/
#pragma once


// =============================================================================
// 1. GUARDED SECTION — compiles only with -D DEBUG_DASHBOARD
// =============================================================================

#ifdef DEBUG_DASHBOARD

#include <stdint.h>
#include <stddef.h>

#include <defs/machines_defs.h>
#include <core/system/combus/combus_access.h>   // combus_get_analog(): the logical value
#include <core/system/combus/combus_res.h>      // CbusSide, CbusMaxVal


// =============================================================================
// 2. CONSTANTS
// =============================================================================

constexpr uint8_t  DashEventCount = 6;    ///< Event ring buffer depth.
constexpr uint8_t  DashLogCount   = 6;    ///< Serial log tail depth.
constexpr uint32_t DashRefreshMs  = 200;  ///< Redraw interval in ms.
constexpr uint8_t  DashInnerW     = 120;  ///< Inner content width in characters.


// =============================================================================
// 3. TYPES
// =============================================================================

/** @brief Render callback registered per slot. */
using DashRenderFn = void (*)(void);

/**
 * @brief Render callback for a detail sub-view item.
 *
 * @details Called by core when detail mode is active for the owning slot.
 *   Use dashboard_detail_index() to determine which sub-item to render.
 */
using DashDetailFn = void (*)(void);

/**
 * @brief Returns the number of available detail sub-items for a slot (queried at runtime).
 *
 * @details Returning 0 disables detail mode entry for that slot.
 */
using DashDetailCount = uint8_t (*)(void);


// =============================================================================
// 4. FRAME PRIMITIVES  (used by module-view files)
// =============================================================================

/** @brief Print ANSI clear-screen + cursor-home. */
void dClear();

/** @brief Print a blank line before the frame (outside the border). */
void dPre();

/** @brief Print the top border of the frame. */
void dTop();

/** @brief Print a mid-frame separator. */
void dMid();
/**
 * @brief Print a mid-frame separator with an embedded label.
 *
 *   +--- label ----------------------------------------¦
 *
 * @param label  Short section title embedded into the separator.
 */
void dMidLabel(const char* label);
/** @brief Print the bottom border of the frame. */
void dBot();

/**
 * @brief Print a plain content line padded to DashInnerW.
 *
 * @param buf  NUL-terminated string; characters beyond DashInnerW are clipped.
 */
void dContent(const char* buf);

/**
 * @brief Print a content line containing ANSI escape sequences.
 *
 *  Same as dContent() but uses @p visLen (visible characters, excluding invisible
 *  ANSI bytes) for the right-border padding calculation, preventing misalignment.
 *
 * @param buf     NUL-terminated string, may include ANSI escape codes.
 * @param visLen  Number of visible (non-escape) characters in @p buf.
 */
void dContentAnsi(const char* buf, int visLen);

/**
 * @brief Print a printf-formatted content line (truncated at DashInnerW).
 *
 * @param fmt  printf-style format string.
 */
void dLine(const char* fmt, ...);

/** @brief Print an empty content line. */
void dEmpty();


// =============================================================================
// 5. UTILITY HELPERS  (used by module-view files)
// =============================================================================

/** @brief Current uptime in milliseconds since dashboard_setup(). */
uint32_t dashUptimeMs();

/**
 * @brief Format uptime as "MM:SS" into caller-supplied buffer.
 *
 * @param out   Destination buffer (minimum 8 bytes).
 * @param size  Buffer size.
 */
void fmtUptime(char* out, size_t size);

/**
 * @brief Format relative event age as "-MM:SS.t" into caller-supplied buffer.
 *
 * @param eventMs  Absolute timestamp returned by dashUptimeMs() at push time.
 * @param out      Destination buffer (minimum 11 bytes).
 * @param size     Buffer size.
 */
void fmtEventTime(uint32_t eventMs, char* out, size_t size);

/**
 * @brief Render the event ring buffer section into the current frame.
 *
 * @details Prints up to DashEventCount lines (or a "(no events yet)"
 *   placeholder).  Must be called between dMid() and dBot() by the
 *   overview view.
 */
void dashboard_render_events();

/**
 * @brief Push a line of serial log output into the log tail ring buffer.
 *
 * @details Called automatically by log_impl when DEBUG_DASHBOARD is active.
 *   Lines longer than 70 characters are silently truncated.
 *
 * @param msg  Formatted log string (\n stripped).
 */
void dashboard_push_log(const char* msg);

/**
 * @brief Render the serial log tail section into the current frame.
 *
 * @details Prints up to DashLogCount lines (or a placeholder when empty).
 *   Call between dMid() and dBot().
 */
void dashboard_render_log();

/**
 * @brief Map a RunLevel to a human-readable string.
 *
 * @param rl  RunLevel value from core_defs.h.
 * @return Pointer to a static literal string.
 */
const char* dashRunLevelStr(RunLevel rl);

/**
 * @brief Map a raw combus value to a bipolar percent [-100, +100].
 *
 * @param raw     Raw analog bus value.
 * @param maxVal  Maximum bus value (typically 65535).
 */
inline int16_t dashPctBipolar(uint16_t raw, uint32_t maxVal) {
return (int16_t)(((int32_t)raw - (int32_t)(maxVal / 2)) * 200 / (int32_t)maxVal);
}

/**
 * @brief Map a raw combus value to a one-way percent [0, 100].
 *
 * @param raw     Raw analog bus value.
 * @param maxVal  Maximum bus value (typically 65535).
 */
inline int16_t dashPctOneway(uint16_t raw, uint32_t maxVal) {
return (int16_t)((int32_t)raw * 100 / (int32_t)maxVal);
}

/**
 * @brief The percent of the logical value of an analog channel, as its .cb codes it.
 *
 * @details A centred channel (`zeroAt: neutral`): one side, [-100, +100].  Another one:
 *   the range, [0, 100].
 *
 * @param bus  ComBus.
 * @param ch   Channel.
 */
inline int16_t dashPctLogical(const ComBus& bus, AnalogComBusID ch) {
	const int32_t v = combus_get_analog(bus, ch);

	return bus.analogBus[static_cast<uint8_t>(ch)].zeroAtNeutral ? (int16_t)(v * 100 / CbusSide)
	                                                             : (int16_t)(v * 100 / CbusMaxVal);
}


// =============================================================================
// 6. PUBLIC API
// =============================================================================

/**
 * @brief Initialize the core dashboard shell — record start time, reset state.
 *
 * @details Called internally by the env-layer setup (dashboard_machine_setup).
 *   Not intended to be called directly from application code.
 */
void dashboard_setup();

/**
 * @brief Register a render slot activated by a keyboard key.
 *
 * @details Slot '0' is reserved for the env-layer overview and must be
 *   registered by the env dashboard.  Slot 'Q'/'q' is reserved to core.
 *   Maximum 8 slots; extra registrations are silently ignored.
 *
 * @param key    Keyboard character that selects this view.
 * @param label  Short label for the nav bar (max 15 chars).
 * @param fn     Render callback invoked once per redraw.
 */
void dashboard_register_slot(uint8_t key, const char* label, DashRenderFn fn);

/**
 * @brief Register a detail sub-view for a slot.
 *
 * @details After registration, pressing Enter while the slot is active
 *   opens the detail renderer.  Left/Right arrows navigate between
 *   sub-items; Q returns to the parent slot.
 *
 *   The detail nav bar replaces the normal slot bar entirely while active.
 *
 * @param slotKey   Key of the parent slot (must match a registered slot).
 * @param countFn   Callback returning the number of sub-items at runtime.
 *                  Returning 0 prevents entering detail mode.
 * @param renderFn  Render callback; call dashboard_detail_index() inside
 *                  to know which sub-item to display.
 */
void dashboard_register_detail(uint8_t slotKey, DashDetailCount countFn, DashDetailFn renderFn);

/**
 * @brief Return the 0-based index of the currently displayed detail sub-item.
 *
 * @details Only valid when called from within a DashDetailFn render callback.
 */
uint8_t dashboard_detail_index();

/**
 * @brief Push a timestamped event into the ring buffer.
 *
 * @param msg  Short event description (truncated at 55 chars).
 */
void dashboard_push_event(const char* msg);

/**
 * @brief Non-blocking update — keyboard handling + timed redraw.
 *
 * @details Intended as the FreeRTOS task body.  May also be called
 *   directly from loop() when the task is not used (e.g. bare-metal
 *   test builds without FreeRTOS).
 */
void dashboard_update();

/**
 * @brief Spawn the dashboard FreeRTOS task, pinned to Core 0.
 *
 * @details Creates a dedicated FreeRTOS task that loops over
 *   dashboard_update() with a 20 ms yield between iterations.
 *   Pinning to Core 0 offloads all Serial I/O away from the
 *   application loop running on Core 1.  The BT/WiFi IDF tasks
 *   also run on Core 0 but at much higher priority (=5), so the
 *   dashboard task (priority 1) fills idle time only and never
 *   interferes with the radio stack.
 *
 *   Safety notes:
 *   - Serial is IDF-protected (thread-safe) on ESP32.
 *   - Dashboard reads bus and machine state as read-only at runtime
 *     so no data-race risk.
 *   - Stack depth of 4096 words leaves comfortable headroom for
 *     snprintf rendering (worst-case ~1.5 KB).
 *
 *   Must be called after dashboard_setup() (i.e. from
 *   dashboard_machine_setup(), at the very end).
 *   dashboard_update() must NOT be called from loop() once this
 *   task is running.
 */
void dashboard_start_task();

/**
 * @brief Suspend the dashboard and print a one-shot prompt.
 *
 * @details Reuses the Q-key suspend mechanism so any subsequent serial key
 *   will resume the dashboard.  Intended for post-init boot-log pauses —
 *   the caller logs its message, calls this, then continues with non-blocking
 *   setup.  The dashboard task (Core 0) sits idle until the operator presses
 *   any key on Serial.
 *
 * @param msg  NUL-terminated message printed after the suspend banner.
 */
void dashboard_suspend_for_input(const char* msg);


#else // !DEBUG_DASHBOARD — empty stubs

using DashRenderFn    = void (*)(void);
using DashDetailFn    = void (*)(void);
using DashDetailCount = uint8_t (*)(void);

inline void dClear()                                               {}
inline void dPre()                                                 {}
inline void dTop()                                                 {}
inline void dMid()                                                 {}
inline void dBot()                                                 {}
inline void dContent(const char*)                                  {}
inline void dContentAnsi(const char*, int)                         {}
inline void dLine(const char*, ...)                                {}
inline void dEmpty()                                               {}
inline void dashboard_render_events()                              {}
inline void dashboard_push_log(const char*)                        {}
inline void dashboard_render_log()                                 {}
inline void fmtUptime(char*, size_t)                               {}
inline void fmtEventTime(uint32_t, char*, size_t)                  {}

inline void    dashboard_setup()                                                          {}
inline void    dashboard_register_slot(uint8_t, const char*, DashRenderFn)               {}
inline void    dashboard_register_detail(uint8_t, DashDetailCount, DashDetailFn)         {}
inline uint8_t dashboard_detail_index()                                                  { return 0; }
inline void    dashboard_push_event(const char*)                                         {}
inline void    dashboard_update()                                                        {}
inline void    dashboard_start_task()                                                    {}
inline void    dashboard_suspend_for_input(const char*)                                  {}
inline bool    dashboard_serial_trylock()                                                { return true; }
inline void    dashboard_serial_unlock()                                                 {}

#endif // DEBUG_DASHBOARD

// EOF dashboard.h
