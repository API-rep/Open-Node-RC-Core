/******************************************************************************
 * @file  wroom32.h
 * @brief The ESP32-WROOM-32 module: its chip, its busy pins, the names of its pins.
 *
 * @details No datasheet read for this module.  Its facts come from the boards of the project:
 *   - its chip: an ESP32-D0WD-V3, revision v3.1, read by esptool (chip_id) on a test board.  The
 *     first WROOM-32 carried a D0WDQ6: these modules come from a later batch or a clone;
 *   - its flash: 4 MB, outside the chip (esptool flash_id), on GPIO6 to GPIO11;
 *   - busy: GPIO6 to GPIO11, wired to its flash (led out by some development boards as SD0 to
 *     SD3, CMD and CLK); GPIO20, GPIO37 and GPIO38, not led out.  Seen on the boards, the same as
 *     the WROOM-32E;
 *   - its mapper is symmetric: a pin keeps the name of the chip.
 *   Not testable; the suite test_controller checks that its busy pins are pins of its chip.
 *****************************************************************************/
#pragma once

#include <core/system/hw/controllers/controller.h>



// =============================================================================
// 1. THE MODULE
// =============================================================================

namespace controller {
namespace esp32 {

static constexpr ControllerCarrier kWroom32 = {
	.infoName = "ESP32-WROOM-32",
	.kind     = CarrierKind::MODULE,
	.parent   = nullptr,
	.chip     = &kD0wdV3,
	.busy     = (1ULL << 6) | (1ULL << 7) | (1ULL << 8) | (1ULL << 9) | (1ULL << 10) | (1ULL << 11)
	          | (1ULL << 20) | (1ULL << 37) | (1ULL << 38),
	.names    = nullptr,   // symmetric: the name of the chip
};

}  // namespace esp32
}  // namespace controller

// EOF wroom32.h
