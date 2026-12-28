/******************************************************************************
 * @file  light_render.h
 * @brief The render of the lights: the table of the lamps of a board, turned into a level per lamp.
 *
 * @details The board that carries the lamps describes them in one table, one line per lamp, one
 *   lamp per output (`LightDev`).  A line gives the roles the lamp serves, each with its level
 *   (the rear left light: position 30 %, stop 100 %, left indicator 100 %), one effect for the
 *   whole lamp, and its output channel.
 *
 *   Once per loop, `light_update()`:
 *   1. reads which roles are on: the commands of the norm (`LIGHTS_BUS`, the beams, the
 *      indicators...), the stop (`BRAKE_BUS` beyond `brakeOnPermil`), the reverse
 *      (`DIRECTION_BUS` below 0);
 *   2. gives each lamp the strongest of its roles that are on;
 *   3. applies its effect: none, a fade, a xenon start;
 *   4. writes the level on the output channel of the lamp (0 = off, CbusMaxVal = full).
 *   The DcDevice of the lamp reads that channel, as for a motor: the render never knows a pin.
 *
 *   The run level:
 *   - STARTING, RUNNING, TURNING_OFF: every role;
 *   - IDLE: the commands only (the chains already chose what stays on); no stop, no reverse;
 *   - SLEEPING, SHUTDOWN, an unknown value: everything off.
 *
 *   The effects:
 *   - `FADE`: a linear ramp, the full scale in `fadeMs`, on and off, and between two levels;
 *   - `XENON`: from off, a short flash, then a rise from 30 % to the level in about 1 s, with a
 *     light flicker (computed, never random); off and the changes of level, as `FADE`;
 *   - a lamp that serves an indicator never fades: the indicator carries its own rhythm.
 *
 *   The table is in the config of the board (`EnvCfg::light`).  A board without a table lights
 *   nothing.  Compiled with HAS_LIGHT_RENDER: the board carries lamps, and its machine type has
 *   the light channels (the pack light_truck).
 *****************************************************************************/
#pragma once

#include <stdint.h>



// =============================================================================
// 1. THE TABLE
// =============================================================================

	// Forward declaration only: the output channel of a lamp.
enum class AnalogComBusID : uint8_t;


/**
 * @brief What a lamp shows.  Each role is on by its command, or by the drive (stop, reverse).
 */

enum class LightRole : uint8_t {
	POSITION,           ///< LIGHTS_BUS
	LOW_BEAM,           ///< LOW_BEAM_BUS
	HIGH_BEAM,          ///< HIGH_BEAM_BUS
	INDICATOR_LEFT,     ///< INDICATOR_LEFT_BUS (the rhythm and the hazards are in it)
	INDICATOR_RIGHT,    ///< INDICATOR_RIGHT_BUS
	FOG_REAR,           ///< FOG_REAR_BUS
	BEACON,             ///< BEACON_BUS
	WORK,               ///< WORK_LIGHTS_BUS
	CAB,                ///< CAB_LIGHT_BUS
	STOP,               ///< BRAKE_BUS beyond LightBoard::brakeOnPermil, in the levels of the drive
	REVERSE,            ///< DIRECTION_BUS below 0, in the levels of the drive
	COUNT
};


/**
 * @brief The effect of a lamp, for all its roles.
 */

enum class LightEffect : uint8_t {
	NONE,     ///< the level at once
	FADE,     ///< a ramp, as a bulb
	XENON     ///< from off: a flash, then a slow rise with a flicker
};


/**
 * @brief One role of a lamp, and its level.
 */

struct LightRoleLevel {
	LightRole role;
	uint8_t   percent;   ///< its level, 0..100
};


/**
 * @brief One lamp: one output.
 */

struct LightDev {
	const char*           infoName;                   ///< for the logs and the dashboard
	const LightRoleLevel* roles;                      ///< the roles it serves
	uint8_t               roleCount;
	LightEffect           effect = LightEffect::FADE;
	uint16_t              fadeMs = 60u;               ///< the full scale, for FADE and XENON; 0 = at once
	AnalogComBusID        out;                        ///< its output: an analog BOARD channel, read by its DcDevice
};


/**
 * @brief The lamps of a board, and the settings of their render.
 */

struct LightBoard {
	const LightDev* dev;
	uint8_t         count;
	uint16_t        brakeOnPermil = 50u;   ///< the stop: BRAKE_BUS beyond this share of its scale
};


	/// The most lamps a board renders.
inline constexpr uint8_t kLightDevMax = 16u;

	/// The xenon start: the flash, the rise, its start, its flicker.
inline constexpr uint16_t kLightXenonFlashMs   = 40u;
inline constexpr uint16_t kLightXenonRiseMs    = 1000u;
inline constexpr uint8_t  kLightXenonFromPct   = 30u;
inline constexpr uint8_t  kLightXenonFlickPct  = 3u;
inline constexpr uint16_t kLightXenonFlickMs   = 50u;   ///< one dip every three steps of this length



// =============================================================================
// 2. API
// =============================================================================

#if defined(HAS_LIGHT_RENDER)

#include <core/config/machines/combus_types.h>   // ComBus

/**
 * @brief Boot: check the table, forget the levels.
 *
 * @param board  The lamps of the board; nullptr: none, the render does nothing.
 * @return What is wrong with the table, or nullptr.  A wrong table is not rendered.
 */

const char* light_update_init(const LightBoard* board);


/**
 * @brief Once per loop, right before hw_update(): the level of each lamp, on its output.
 *
 * @param bus  The ComBus: the commands, BRAKE_BUS, DIRECTION_BUS, RUNLEVEL; the outputs.
 */

void light_update(ComBus& bus);

#endif  // HAS_LIGHT_RENDER

// EOF light_render.h
