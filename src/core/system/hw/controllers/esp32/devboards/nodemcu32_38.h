/******************************************************************************
 * @file  nodemcu32_38.h
 * @brief The NodeMCU-style ESP32 development board, 38 pins (a clone): its module, its busy pins.
 *
 * @details No datasheet: a clone, sold under many names.  Its facts come from the boards of the
 *   project:
 *   - its module: an ESP32-WROOM-32;
 *   - it leads the pins of the flash out (SD0 to SD3, CMD, CLK): busy on its module;
 *   - a USB to serial bridge on GPIO1 and GPIO3: the UART0 of the console, already known to the
 *     controller (kUart0TxPin, kUart0RxPin);
 *   - a button on GPIO0 (BOOT) and a LED on GPIO2: both strapping pins, already at risk in the
 *     line of the chip.  A PWM on the LED raised no problem;
 *   - no busy pin of its own;
 *   - its mapper is symmetric: it prints the numbers of the pins, and its prints vary from one
 *     batch to another.
 *****************************************************************************/
#pragma once

#include <core/system/hw/controllers/controller.h>
#include <core/system/hw/controllers/esp32/modules/wroom32.h>



// =============================================================================
// 1. THE DEVELOPMENT BOARD
// =============================================================================

namespace controller {
namespace esp32 {

static constexpr ControllerCarrier kNodeMcu32_38 = {
	.infoName = "NodeMCU-32 38 pins",
	.kind     = CarrierKind::DEVBOARD,
	.parent   = &kWroom32,
	.chip     = nullptr,
	.busy     = 0u,
	.names    = nullptr,   // symmetric: the names of its module
};

}  // namespace esp32
}  // namespace controller

// EOF nodemcu32_38.h
