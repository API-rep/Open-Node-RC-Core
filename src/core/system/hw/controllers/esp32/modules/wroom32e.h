/******************************************************************************
 * @file  wroom32e.h
 * @brief The ESP32-WROOM-32E module: its chip, its busy pins, the names of its pins.
 *
 * @details Source: ESP32-WROOM-32E Datasheet v2.1, section 3, table 3.  Not testable; the suite
 *   test_controller checks that its busy pins are pins of its chip.
 *   - its chip: an ESP32-D0WD-V3 (note 2);
 *   - busy: GPIO6 to GPIO11, wired to its flash and not led out (note 2); GPIO20, GPIO37 and
 *     GPIO38, not led out (absent from table 3);
 *   - its variants with a PSRAM also take GPIO16 (note 3): they need a module of their own;
 *   - its mapper is symmetric for now: a pin keeps the name of the chip.  Table 3 names them
 *     otherwise (IO0, SENSOR_VP, TXD0): a table of names, when a board needs it.
 *****************************************************************************/
#pragma once

#include <core/system/hw/controllers/controller.h>



// =============================================================================
// 1. THE MODULE
// =============================================================================

namespace controller {
namespace esp32 {

static constexpr ControllerCarrier kWroom32E = {
	.infoName = "ESP32-WROOM-32E",
	.kind     = CarrierKind::MODULE,
	.parent   = nullptr,
	.chip     = &kD0wdV3,
	.busy     = (1ULL << 6) | (1ULL << 7) | (1ULL << 8) | (1ULL << 9) | (1ULL << 10) | (1ULL << 11)
	          | (1ULL << 20) | (1ULL << 37) | (1ULL << 38),
	.names    = nullptr,   // symmetric: the name of the chip
};

}  // namespace esp32
}  // namespace controller

// EOF wroom32e.h
