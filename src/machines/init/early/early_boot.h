/******************************************************************************
 * @file  early_boot.h
 * @brief The early stage of the boot: the fixed tables checked before anything starts.
 *
 * @details The boot has two stages (hw/README.md, the checks at boot):
 *   - the early stage, here: what is fixed and will not change while the machine runs (the pins
 *     of the board, its ports, its tables).  Once, first thing of setup();
 *   - the extended boot: what is dynamic (a port plugged in while running, the PWM broker, the
 *     expanders), with its own init, at boot or while running.  A refusal there is a fault of the
 *     hardware, never an error of the config.
 *
 *   The early stage, in order:
 *   1. the debug port, whatever the debug flags: the one channel of the stop;
 *   2. the indicator of errors of the board, held until the end of the stage;
 *   3. the check of every table, every problem at once (cfg_check.h, checkDrvHwConfig(),
 *      checkSrvHwConfig(), the links), unless NO_BOOT_CFG_CHECK;
 *   4. a problem: the clean stop (cfg_halt.h), setup() never returns.  Else, the boot goes on.
 *
 *   NO_BOOT_CFG_CHECK leaves the checks out of the firmware, to save room on the controller
 *   (the builder runs the same checks at build time).
 *****************************************************************************/
#pragma once



/**
 * @brief Run the early stage of the boot.
 *
 * @details Returns only when every table is right: on a problem, the board stops there.
 */

void early_boot();

// EOF early_boot.h
