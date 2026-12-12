/*!****************************************************************************
 * @file  combus_proc_struct.h
 * @brief ComBus processor pipeline — unified CbProc / CbChain types.
 *
 * @details Defines the single shared proc/channel types used by both the
 *   simulation layer (CbChain) and the ctrl layer (CbChain).
 *
 *   **Key architectural rules:**
 *   - `CbProcFn` has NO `ComBus& bus` parameter.
 *     Primary I/O: runner seeds / commits via `CbChain::inCh` / `outCh`.
 *     `cb_in_fn` / `cb_out_fn` remain available for secondary read-modify-write
 *     patterns; intermediate procs use `CbProc::inCh` / `outCh`.
 *   - Each proc declares exactly one secondary input (`inCh`) and at most
 *     one output (`outCh`) — both optional.  No channel IDs inside `cfg`.
 *   - Processors run with BOARD-level access (local firmware).
 *
 *   **Runner contract (cb_chain_update):**
 *   1. Seed `value` from `CbChain::inCh` (0 when inCh = nullopt).
 *   2. Proc loop — all procs, in order:
 *        a. Inject secondary input: `inValue` ← `bus[inCh]`.
 *        b. Skip when `claimed = true`.
 *        c. Call `proc.fn(&proc, value, claimed)`.
 *        d. Commit proc side-output: `bus[outCh]` ← `outValue`.
 *   3. Commit `value` to `CbChain::outCh`.
 *
 *   **Adding a new CbProcFn:**
 *   1. Add cfg + state structs in the appropriate layer struct file
 *      (`simulation_struct.h` or a dedicated proc header).
 *   2. Create `<layer>_<name>.h/.cpp` in `src/core/system/simulation/`
 *      (temporary location — future home: `src/core/system/combus/processor/`).
 *   3. Register in the relevant config file (`sim_config.cpp`, `ctrl_config.cpp`).
 *   4. Nothing else changes here.
 *****************************************************************************/
#pragma once

#include <stdint.h>
#include <optional>
#include <variant>

#include <core/system/combus/combus_defs.h>              // ChanLayer

// Forward declaration only — AnalogComBusID/DigitalComBusID used
// below solely as type parameters for SrvDevice structure.
enum class AnalogComBusID  : uint8_t;
enum class DigitalComBusID : uint8_t;

// =============================================================================
// 1. FORWARD DECLARATION
// =============================================================================

struct CbProc;  ///< Forward — allows CbProcFn to reference CbProc by pointer.


// =============================================================================
// 2. FUNCTION POINTER TYPE
// =============================================================================

/**
 * @brief ComBus processor function — one per CbProc instance.
 *
 * @details Called once per channel per runner cycle.  The function must NOT
 *   access `ComBus` directly — all bus I/O is injected/committed by the
 *   runner via `CbProc::inValue` and `CbProc::outValue`.
 *
 * @param proc     Processor descriptor — cast `cfg`/`state` to concrete types.
 *                 May also read `proc->inValue` and write `proc->outValue`.
 * @param value    Pipeline value (in/out) — seeded by runner from `CbChain::inCh`;
 *                 committed by runner to `CbChain::outCh` after all procs.
 * @param claimed  Set to `true` to abort the remaining proc chain.
 *                 Does NOT suppress the final channel write.
 */
using CbProcFn = void (*)(CbProc* proc, int32_t& value, bool& claimed);


// =============================================================================
// 3. PROC DESCRIPTOR
// =============================================================================

/**
 * @brief One processing unit within a CbChain pipeline.
 *
 * @details One optional secondary input (`inCh`) and one optional output
 *   (`outCh`) — never read from a bus parameter directly.
 *
 *   `dynCfg` is an optional runtime-override for `cfg`: a preceding proc
 *   may write `proc->dynCfg` to point at a RAM-resident (mutable) config
 *   struct to allow per-cycle mutation without touching flash.  The fn
 *   resolves the effective config as:
 *   @code
 *   const MyCfg* eff = proc->dynCfg
 *                          ? static_cast<const MyCfg*>(proc->dynCfg)
 *                          : static_cast<const MyCfg*>(proc->cfg);
 *   @endcode
 *
 * @note `inValue` and `outValue` are written/read by the runner —
 *   they are mutable even though the rest of the struct may be `constexpr`.
 *   In practice the proc array is declared `static` (non-const) so the
 *   runner can update these fields each cycle.
 */
struct CbProc {
    const char*  name;   ///< Human-readable stage label (debug / dashboard).

    // --- Bus input (injected by runner before fn call) -------------------------
    /// Input channel — nullopt = no read.
    std::optional<std::variant<AnalogComBusID, DigitalComBusID>> inCh;
    /// true: `inCh` is read as it was at the end of the previous loop (the snapshot), not as it is now.
    bool         inPrev = false;
    int32_t      inValue = 0;      ///< Populated by runner from inCh before fn call.

    // --- Proc output (committed by runner after fn call) ----------------------
    /// Optional output channel — nullopt = no write.
    std::optional<std::variant<AnalogComBusID, DigitalComBusID>> outCh;
    int32_t      outValue = 0;        ///< Written by fn; committed by runner to outCh.

    // --- Behaviour -----------------------------------------------------------
    CbProcFn     fn;               ///< Processing function. nullptr = passthrough.
    const void*  cfg;              ///< Flash — static config struct. Cast inside fn.
    void*        dynCfg = nullptr; ///< Runtime cfg override — nullptr = use cfg.
    void*        state;            ///< RAM — mutable runtime state. Cast inside fn.
};


// =============================================================================
// 3 bis. MODULE DESCRIPTOR
// =============================================================================

/**
 * @brief One bus a module reads or writes: a field of its `io` structure, and the bus it is bound to.
 *
 * @details The module never touches the bus.  Before the call the runner fills each read
 *   field, after the call it writes each write field (an `int32_t`, signed for a centred
 *   bus, as in a chain).  `prev` reads the bus as it was at the end of the previous loop.
 */
struct CbModuleBinding {
    uint16_t offset;                                    ///< Offset of the field in the `io` structure.
    std::variant<AnalogComBusID, DigitalComBusID> ch;   ///< The bus.
    bool     prev;                                      ///< Read: the snapshot of the previous loop, not the bus now.
};

/// A module: reads its `io`, writes its `io`, keeps its `state`; no bus access.
using CbModuleFn = void (*)(const void* cfg, void* state, void* io);

/**
 * @brief Code that holds a whole section of a chain, as a unit that runs after the chains of its stage.
 *
 * @details Generated by the ComBus Builder from the fiche `@cbmodule` of the module header.
 */
struct CbModule {
    const char*             name;         ///< The chain it belongs to (debug / dashboard).
    CbModuleFn              fn;           ///< Calls the module with its cfg, state and io.
    const void*             cfg;          ///< Configuration (flash), nullptr if none.
    void*                   state;        ///< Private state (RAM), nullptr if none.
    void*                   io;           ///< The structure the runner fills and reads back.
    const CbModuleBinding*  reads;
    uint8_t                 readCount;
    const CbModuleBinding*  writes;
    uint8_t                 writeCount;
};


// =============================================================================
// 4. CHAIN DESCRIPTOR
// =============================================================================

/**
 * @brief One named combus processing chain — ordered CbProc list.
 *
 * @details Primary I/O: the runner seeds `value` from `inCh` before the first
 *   proc, and commits `value` to `outCh` after the last proc.
 *   `cb_in_fn` / `cb_out_fn` are no longer needed for primary I/O; they remain
 *   available for secondary read-modify-write patterns inside a proc array.
 *   Remaining procs are skipped when `claimed = true`; the final commit to
 *   `outCh` still happens (value = claimed value).
 *
 *   Processors run with BOARD-level access (local firmware).
 */
struct CbChain {
    const char*  name;  ///< Human-readable chain name (debug / dashboard).

    // --- Primary I/O (seeded / committed by runner) --------------------------
    /// Primary source — runner seeds pipeline value from this channel before first proc.
    std::optional<std::variant<AnalogComBusID, DigitalComBusID>> inCh;
    /// Primary sink — runner commits final pipeline value to this channel after last proc.
    std::optional<std::variant<AnalogComBusID, DigitalComBusID>> outCh;

    // --- Proc chain ----------------------------------------------------------
    CbProc*  procs;      ///< Processor array (nullptr when procCount == 0).
    uint8_t  procCount;  ///< Number of processors in procs[].
};


// EOF combus_proc_struct.h
