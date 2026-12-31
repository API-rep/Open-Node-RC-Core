/*!****************************************************************************
 * @file  ESP32_8M_6S.h
 * @brief ESP32 based 8 motors, 6 servos motherboard 
 * This board embeed :
 * - 8 DC motors driver with break, sleep, enable and fault feature
 * - 6 servos output with two dedicate power input line
 * - Battery monitoring (main, servo channel A and B)
 * - One extension port for external devices
 * 
 *  for more info : http://......
 * 
 * TODO:
 * - Create array + enum of com + ext port and put them in boardCfg
 * - Add SRV_A and SRV_B VBatSenseConfig instances once servo sensing is wired
 *******************************************************************************/// 
#pragma once

#if defined(BOARD_ESP32_8M_6S)

  #include <const.h>
  #include <struct/struct.h>
  #include <defs/defs.h>
  #include <machines/config/boards/drivers/drivers.h>
  #include <core/system/hw/controllers/controller.h>   // the controller of the board: its pins, its UART, its ADC
  #include <core/system/hw/com_port.h>                 // ComPortCfg
  #include <Arduino.h>


  /**
   * The ports of the board: one per connector, described once (core/system/hw/board_port.h).
   * - M-1A to M-4B: the outputs of 8 H-bridges, in two groups (A and B).  Each group shares its
   *   brake line; enable, sleep and fault are shared by all 8 (ESP32_8M_6S.cpp).
   * - SRV-1A to SRV-3B: 6 servo connectors, a signal pin of the controller and the power of a
   *   servo rail (A or B, each rail with its own power input).
   * - USB: the USB connector of the development board soldered on the board, behind its USB to
   *   serial bridge, on UART0.
   * - COM/GPIO: the extension connector, two direct pins (a UART, an I2C, or two GPIO).
   * NOTE: the enum and boardPorts[] MUST have the same order.
   */

    // The ports, by their name on the board. Keep PORT_COUNT last.
  enum BoardPortId : uint8_t {
    PORT_M_1A = 0,
    PORT_M_2A,
    PORT_M_3A,
    PORT_M_4A,
    PORT_M_1B,
    PORT_M_2B,
    PORT_M_3B,
    PORT_M_4B,
    PORT_SRV_1A,
    PORT_SRV_2A,
    PORT_SRV_3A,
    PORT_SRV_1B,
    PORT_SRV_2B,
    PORT_SRV_3B,
    PORT_USB,
    PORT_COM_GPIO,
    PORT_COUNT
  };

    // The table of the ports. Edit data in cpp file
  extern const BoardPort boardPorts[PORT_COUNT];



  /**
   * The communication ports of the board: its connectors used as a transport (com_port.h).
   * The ports in use are the ones the links of the node (comLinks, envCfg.h) wire.
   * NOTE: the enum and comPorts[] MUST have the same order.
   */

    // The communication ports, by their name on the board. Keep COM_PORT_COUNT last.
  enum ComPortId : uint8_t {
    COM_PORT_USB = 0,   // UART0, behind the USB to serial bridge
    COM_PORT_EXT,       // UART2, on COM/GPIO: the extension port, link to the sound node (or any future ext device)
    COM_PORT_COUNT
  };

    // The table of the communication ports. Edit data in cpp file
  extern const ComPortCfg comPorts[COM_PORT_COUNT];

    // Extension port: its Arduino serial object (unused, for the cleanup).
  inline HardwareSerial& SerialExt = Serial2;       // SerialExt maps to the physical UART port

    // The ceiling of the lines of the board, for its UART ports (the UART of the controller has its own).
  static constexpr uint32_t UartMaxBaud = 115200u;

    // power sensing pins (the battery sensing channels below)
  static constexpr uint8_t SrvASensePin  = controller::GPIO39;  // SRV-A power rail ADC sense pin
  static constexpr uint8_t SrvBSensePin  = controller::GPIO35;  // SRV-B power rail ADC sense pin
  static constexpr uint8_t VBatSensePin  = controller::GPIO36;  // V-BAT main battery ADC sense pin



  /**
   * @brief Board config structure definition
   * Place here all board configuration contants
   */

  inline constexpr Board boardCfg {
    .infoName  = "ESP32 8 motors + 6 servos motherboard", // board name
    .ports     = boardPorts,                              // the ports of the board
    .portCount = PORT_COUNT                               // number of ports
  };



  /**
   * @brief Voltage sensing hardware configuration for this board.
   *
   * @details Each VBatSenseConfig instance groups all hardware parameters for
   *   one sensing channel (pin, resistor divider, diode drop, logic reference).
   *   Threshold fields (cutoff, hysteresis, interval) are filled with module
   *   defaults — overridable from platformio.ini build flags.
   *
   * NOTE: SRV_A and SRV_B instances are prepared below for future use.
   *   Their threshold parameters may differ from main battery sensing (single
   *   cell / regulator monitoring, no per-cell logic needed).
   */

  #ifdef HAS_VBAT_SENSING
    #include <core/system/vbat/vbat_sense.h>

    // --- Active sensing channels ---
    // Add or comment entries to enable/disable channels. Keep VBAT_CH_COUNT last and active.
    enum VBatChannel {
      VBAT_MAIN  = 0,
      VBAT_SRV_A,
      VBAT_SRV_B,
      VBAT_CH_COUNT
    };

      /// Board sensing channel config array — defined in .cpp, indexed by VBatChannel.
    extern const VBatSenseConfig vBatSenseConfigArray[VBAT_CH_COUNT];
      /// Board sensing channel state array — defined in .cpp, zero-initialized.
    extern VBatSenseState        vBatSenseStateArray[VBAT_CH_COUNT];
      /// Top-level sensing container — pre-wired at startup, passed to vbat_sense_init().
    extern VBatSense             vBatSense;



  #endif // HAS_VBAT_SENSING


  // =============================================================================
  // SWITCH INPUTS  (none wired on this board revision)
  // =============================================================================

  /// Switch channel index — no switches on this board revision.
  enum Switch {
    SW_CH_COUNT = 0
  };

    /// Top-level switch port container — passed to switchDevInit().
  extern SwitchPort switchPort;  ///< count = 0 (no switches configured).

#endif  // BOARD_ESP32_8M_6S

// EOF ESP32_8M_6S.h
