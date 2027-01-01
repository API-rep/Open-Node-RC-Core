/*!****************************************************************************
 * @file  ESP32_8M_6S.cpp
 * @brief ESP32_8M_6S motherboard backend.
 *
 * Defines the complete hardware description of the ESP32_8M_6S motherboard.
 * This backend instantiates every board-level configuration object declared
 * in ESP32_8M_6S.h:
 *   - The ports, and what is behind them
 *   - Battery sensing channels
 *   - Switch inputs
 *
 * This file is intentionally declarative and shall not contain runtime logic.
 ******************************************************************************/

#if defined(BOARD_ESP32_8M_6S)
  #include "ESP32_8M_6S.h"
  #include <core/config/vbat/config.h>        // HAS_VBAT_SENSING
  #include <core/system/hw/dev/dc/dc_drv.h>     // DcDrvPins

  using namespace controller;   // GPIOn

  // =============================================================================
  // WHAT IS BEHIND THE PORTS
  // =============================================================================

    // The pins common to the two groups of H-bridge outputs: a brake line each; enable, sleep
    // and fault shared by all 8.  A common instance has no control pin of its own.
  static const DcDrvPins drvCommonA = {
    .enPin       = GPIO33,
    .brkPin      = GPIO26,
    .slpPin      = GPIO25,
    .fltPin      = GPIO34,
    .driverModel = boardDcDrivers
  };

  static const DcDrvPins drvCommonB = {
    .enPin       = GPIO33,
    .brkPin      = GPIO15,
    .slpPin      = GPIO25,
    .fltPin      = GPIO34,
    .driverModel = boardDcDrivers
  };

    // The H-bridge outputs, by their port: their control pin, the rest from their group
  static const DcDrvPins drvM1A = { .ctrlPin = GPIO32, .common = &drvCommonA };
  static const DcDrvPins drvM2A = { .ctrlPin = GPIO27, .common = &drvCommonA };
  static const DcDrvPins drvM3A = { .ctrlPin = GPIO14, .common = &drvCommonA };
  static const DcDrvPins drvM4A = { .ctrlPin = GPIO12, .common = &drvCommonA };
  static const DcDrvPins drvM1B = { .ctrlPin = GPIO21, .common = &drvCommonB };
  static const DcDrvPins drvM2B = { .ctrlPin = GPIO5,  .common = &drvCommonB };
  static const DcDrvPins drvM3B = { .ctrlPin = GPIO0,  .common = &drvCommonB };
  static const DcDrvPins drvM4B = { .ctrlPin = GPIO2,  .common = &drvCommonB };

    // The signal pins of the servo connectors
  static const DirectPins sigSrv1A = { .pins = { GPIO19 }, .pinCount = 1u };
  static const DirectPins sigSrv2A = { .pins = { GPIO22 }, .pinCount = 1u };
  static const DirectPins sigSrv3A = { .pins = { GPIO23 }, .pinCount = 1u };
  static const DirectPins sigSrv1B = { .pins = { GPIO4  }, .pinCount = 1u };
  static const DirectPins sigSrv2B = { .pins = { GPIO16 }, .pinCount = 1u };
  static const DirectPins sigSrv3B = { .pins = { GPIO17 }, .pinCount = 1u };

    // The pins of the communication connectors: TX first, RX second
  static const DirectPins pinsUsb    = { .pins = { static_cast<uint8_t>(kUart0TxPin), static_cast<uint8_t>(kUart0RxPin) }, .pinCount = 2u };
  static const DirectPins pinsComExt = { .pins = { GPIO18, GPIO13 }, .pinCount = 2u };


  // =============================================================================
  // THE PORTS
  // Order must match BoardPortId enum in ESP32_8M_6S.h.
  // =============================================================================

    // What a H-bridge output delivers, and what the signal of a servo connector delivers
  static constexpr uint32_t kBridgeCaps = PortCap::TWO_WAY_PWM | PortCap::ONE_WAY_PWM | PortCap::ON_OFF;
  static constexpr uint32_t kServoCaps  = PortCap::SERVO_SIG | PortCap::ONE_WAY_PWM | PortCap::ON_OFF
                                        | PortCap::DIGITAL_IN | PortCap::PULSE_IN;

  const BoardPort boardPorts[PORT_COUNT] = {

      // The H-bridge outputs: a POWER signal
    { .infoName = "M-1A",   .portCaps = kBridgeCaps, .signalPower = SignalPower::POWER, .hw = &drvM1A },
    { .infoName = "M-2A",   .portCaps = kBridgeCaps, .signalPower = SignalPower::POWER, .hw = &drvM2A },
    { .infoName = "M-3A",   .portCaps = kBridgeCaps, .signalPower = SignalPower::POWER, .hw = &drvM3A },
    { .infoName = "M-4A",   .portCaps = kBridgeCaps, .signalPower = SignalPower::POWER, .hw = &drvM4A },
    { .infoName = "M-1B",   .portCaps = kBridgeCaps, .signalPower = SignalPower::POWER, .hw = &drvM1B },
    { .infoName = "M-2B",   .portCaps = kBridgeCaps, .signalPower = SignalPower::POWER, .hw = &drvM2B },
    { .infoName = "M-3B",   .portCaps = kBridgeCaps, .signalPower = SignalPower::POWER, .hw = &drvM3B },
    { .infoName = "M-4B",   .portCaps = kBridgeCaps, .signalPower = SignalPower::POWER, .hw = &drvM4B },

      // The servo connectors: a LOGIC signal
    { .infoName = "SRV-1A", .portCaps = kServoCaps,  .signalPower = SignalPower::LOGIC, .hw = &sigSrv1A },
    { .infoName = "SRV-2A", .portCaps = kServoCaps,  .signalPower = SignalPower::LOGIC, .hw = &sigSrv2A },
    { .infoName = "SRV-3A", .portCaps = kServoCaps,  .signalPower = SignalPower::LOGIC, .hw = &sigSrv3A },
    { .infoName = "SRV-1B", .portCaps = kServoCaps,  .signalPower = SignalPower::LOGIC, .hw = &sigSrv1B },
    { .infoName = "SRV-2B", .portCaps = kServoCaps,  .signalPower = SignalPower::LOGIC, .hw = &sigSrv2B },
    { .infoName = "SRV-3B", .portCaps = kServoCaps,  .signalPower = SignalPower::LOGIC, .hw = &sigSrv3B },

      // The communication connectors: LOGIC signals
    { .infoName = "USB",      .portCaps = PortCap::USB_SERIAL,  .signalPower = SignalPower::LOGIC, .hw = &pinsUsb },
    { .infoName = "COM/GPIO", .portCaps = PortCap::UART | PortCap::I2C | PortCap::ON_OFF | PortCap::DIGITAL_IN,
      .signalPower = SignalPower::LOGIC, .hw = &pinsComExt },
  };


  // =============================================================================
  // THE COMMUNICATION PORTS
  // Order must match ComPortId enum in ESP32_8M_6S.h.
  // =============================================================================

  const ComPortCfg comPorts[COM_PORT_COUNT] = {
    ComPortCfg::makeUart("USB",      boardPorts[PORT_USB],      { 0, UartMaxBaud }),   // UART0, behind the USB to serial bridge
    ComPortCfg::makeUart("COM/GPIO", boardPorts[PORT_COM_GPIO], { 2, UartMaxBaud }),   // UART2, the extension port
  };



  // =============================================================================
  // BATTERY SENSING
  // Order must match VBatChannel enum in ESP32_8M_6S.h.
  // =============================================================================

  #ifdef HAS_VBAT_SENSING
    const VBatSenseConfig vBatSenseConfigArray[VBAT_CH_COUNT] = {
    
      {   // VBAT_MAIN — main battery (pin 36, 10k/1.5k divider)
        .infoName      = "Main battery",
        .pin           = VBatSensePin,
        .adcRefVoltage = controller::kAdcFullScaleVolt,
        .hsResOhm      = 10000,
        .lsResOhm      = 1500,
        .diodeDrop     = 0.00f,
        .cutoffVolt    = VBatCutoffVoltage,
        .chargedVolt   = VBatChargedVoltage,
        .hysteresis    = VBatHysteresis,
        .intervalMs    = VBatSenseInterval,
      },
    
      {   // VBAT_SRV_A — servo channel A power rail
        .infoName      = "Servo A power",
        .pin           = SrvASensePin,
        .adcRefVoltage = controller::kAdcFullScaleVolt,
        .hsResOhm      = 10000,
        .lsResOhm      = 1500,
        .diodeDrop     = 0.00f,
        .cutoffVolt    = VBatCutoffVoltage,
        .chargedVolt   = VBatChargedVoltage,
        .hysteresis    = VBatHysteresis,
        .intervalMs    = VBatSenseInterval,
      },
    
      {   // VBAT_SRV_B — servo channel B power rail
        .infoName      = "Servo B power",
        .pin           = SrvBSensePin,
        .adcRefVoltage = controller::kAdcFullScaleVolt,
        .hsResOhm      = 10000,
        .lsResOhm      = 1500,
        .diodeDrop     = 0.00f,
        .cutoffVolt    = VBatCutoffVoltage,
        .chargedVolt   = VBatChargedVoltage,
        .hysteresis    = VBatHysteresis,
        .intervalMs    = VBatSenseInterval,
      },
    };

    VBatSenseState vBatSenseStateArray[VBAT_CH_COUNT];

    VBatSense vBatSense {
      vBatSenseConfigArray,
      VBAT_CH_COUNT,
      vBatSenseStateArray
    };

  #endif // HAS_VBAT_SENSING


  // =============================================================================
  // SWITCH INPUTS
  // =============================================================================
  // No switches are wired on this board revision.

  SwitchPort switchPort;  // count = 0, cfg/state = nullptr

#endif  // BOARD_ESP32_8M_6S

// EOF ESP32_8M_6S.cpp
