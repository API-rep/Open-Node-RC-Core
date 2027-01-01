/*!****************************************************************************
 * @file  machines_struct.h
 * @brief machines structure and variable definition file
 * This file contain all structure used to define machine configuration and features.
 *******************************************************************************/// 
#pragma once

#include <stdint.h>
#include <optional>

#include <pin_defs.h>

#include <const.h>
#include <defs/defs.h>

#include <core/system/combus/combus_res.h>  // SrvHwAngle, pct
#include <core/system/hw/board_port.h>      // BoardPort, SignalPower
#include <struct/combus_proc_struct.h>  // CbChain

// Forward declaration only — AnalogComBusID/DigitalComBusID used
// below solely as field types (std::optional<...>).
enum class AnalogComBusID  : uint8_t;
enum class DigitalComBusID : uint8_t;

// Forward declaration only — the mode for each state of a device (core/system/hw/hw_update.h).
struct HwModeForState;

// Forward declaration only — the lamps of a board (core/system/modules/light/light_render.h).
struct LightCfg;

/**
 * @brief Board main structure
 * NOTE:
 * - Instance of these structures is created in src/config/machines/boards/borad_name.h
 * - Its ports are described once, in one table (core/system/hw/board_port.h).
 */

typedef struct {
  const char* infoName;                         // board name
  const BoardPort* ports;                       // the ports of the board, one per connector
  uint8_t portCount;                            // number of ports
} Board;




	// The devices of the machine, each with its module (core/system/hw/dev/).
#include <core/system/hw/dev/dc/dc_device.h>    // DcDevice, DcCfg
#include <core/system/hw/dev/srv/srv_device.h>   // SrvDevice, SrvCfg


/**
 * @brief Signal device structure
 *
 * @details Represents a discrete or continuous signal source (horn, lights,
 *   indicator, key…) that has no physical driver port and is read directly
 *   from a ComBus channel.  Output modules (sound, lighting…) use
 *   `usage` to determine the correct action for each signal.
 *
 *   Exactly one of `analogChannel` / `digitalChannel` must be set.
 *   The init code validates this and logs an error for misconfigured entries.
 */
typedef struct {
  const int8_t  ID;                                     // device ID (enum from machine header)
  const char*   infoName;                               // short description
  DevUsage      usage = DevUsage::UNDEFINED;            // signal role (SIG_HORN, SIG_LIGHT…)
  std::optional<AnalogComBusID>  analogChannel;         // set if signal source is a continuous channel
  std::optional<DigitalComBusID> digitalChannel;        // set if signal source is a discrete channel
} SigDevice;


/**
 * @brief EnvCfg main structure
 *  * Contain all configuration and manipulators of the machine
 * NOTE:
 * - Instance of these structures is created in config/machines/machine_name.h
 */

typedef struct {
  const char* infoName;                                 // machine name
  std::optional<float> maxFwSpeed;                      // maximum forward driving speed (0 to 100% - Defaut 100%); to be evaluated by the hardware processing, read by the dashboard only
  std::optional<float> maxBackSpeed;                     // maximum backward driving speed (0 to 100% - Defaut 100%); to be evaluated by the hardware processing, read by the dashboard only

  DcDevice*  dcDev;                                      // DC driver device config structure
  uint8_t    dcDevCount;                                  // number of DC driver device configured
  SrvDevice* srvDev;                                      // servo device config structure
  uint8_t    srvDevCount;                                 // number of servo device configured
  SigDevice* sigDev       = nullptr;                      // signal device config structure (optional)
  uint8_t    sigDevCount  = 0;                            // number of signal devices configured
  const LightCfg* light = nullptr;                        // the lamps of the board (HAS_LIGHT_MODULE); nullptr = none
} EnvCfg;


// =============================================================================
// SWITCH PORT SENSING
// =============================================================================

/**
 * @brief Hardware configuration for one polling-based switch input.
 *
 * @details Defined once per physical switch in the board config file.
 *   The switch manager reads this at init time to configure the GPIO and
 *   debounce parameters.  All fields are const — they must not change at runtime.
 */
struct SwitchPortCfg {
  const char* infoName;    ///< Human-readable channel name.
  int8_t      pin;         ///< GPIO pin number (-1 = disabled / slot unused).
  bool        pullUp;      ///< true = INPUT_PULLUP, false = INPUT_PULLDOWN.
  uint16_t    debounceMs;  ///< Debounce window in ms (0 = immediate).
};

/**
 * @brief Runtime state for one switch channel.
 *
 * @details Written exclusively by the switch manager — treat as read-only from
 *   callers.  Zero-initialised by default construction.
 */
struct SwitchPortState {
  bool     confirmed;   ///< Last debounced digitalRead() level.
  bool     pending;     ///< Candidate level pending debounce confirmation.
  uint32_t pendingMs;   ///< millis() timestamp of the most-recent raw level change.
};

/**
 * @brief Top-level switch port container.
 *
 * @details cfg points to the board-defined config array (flash).
 *   state points to the module runtime state array (RAM).
 *   count holds the number of active channels.
 *   Mirrors the VBatSense / Board / EnvCfg container pattern.
 */
struct SwitchPort {
  const SwitchPortCfg* cfg   = nullptr;  ///< Pointer to board config array (flash).
  uint8_t              count = 0;        ///< Number of registered channels.
  SwitchPortState*     state = nullptr;  ///< Pointer to runtime state array (RAM).
};

// EOF machines_struct.h