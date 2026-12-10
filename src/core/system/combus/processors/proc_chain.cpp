/******************************************************************************
 * @file  proc_chain.cpp
 * @brief CbChain dispatcher — init and update implementation.
 *****************************************************************************/

#include "proc_chain.h"

#include <core/system/combus/combus_defs.h>              // ComBus
#include <core/system/combus/combus_access.h>  // combus_set_raw_analog, combus_set_digital
#include <core/system/combus/combus_res.h>     // CbusNeutral


// =============================================================================
// 0. INTERNAL HELPERS
// =============================================================================

using ChanOpt = std::optional<std::variant<AnalogComBusID, DigitalComBusID>>;

/**
 * @brief Read a channel variant from the bus into a pipeline value.
 *
 * @details A centred channel (`zeroAt: neutral`) is read as its logical value, signed and
 *   packed in 16 bits (two's complement): 0 at the neutral.  Any other channel is read as it
 *   is.  `+CbusSide` does not fit in 16 signed bits and reads as `-CbusSide`: a processor
 *   that needs the sign at full travel waits for the 32-bit pipeline (WIP ComBus
 *   processors, 2.7).
 */

static int32_t cbRead(const ComBus& bus, const ChanOpt& ch)
{
	if (!ch.has_value()) return 0u;
	if (std::holds_alternative<AnalogComBusID>(*ch)) {
		const auto& slot = bus.analogBus[static_cast<uint8_t>(std::get<AnalogComBusID>(*ch))];

			// Check for a centred channel: the chain sees its logical value
		if (slot.zeroAtNeutral) {
			return static_cast<uint16_t>(slot.value - CbusNeutral);
		}

		return slot.value;
	}
	const uint8_t idx = static_cast<uint8_t>(std::get<DigitalComBusID>(*ch));
	return bus.digitalBus[idx].value ? 1u : 0u;
}

/** @brief Write a pipeline value to a channel variant on the bus.
 *
 *  @note  Proc-chain outputs are internal computed values, not physical inputs:
 *         they never touch link-health state.  Each input backend
 *         (PS4_BT, UART, ...) writes its own *_LINK_LOST contributor channel,
 *         and the aggregator chain (`failsafe_soft_chain.cpp`) handles
 *         the OR-aggregation into `FAILSAFE_SOFT`.
 */
static void cbWrite(ComBus& bus, const ChanOpt& ch, int32_t value)
{
	if (!ch.has_value()) return;
	if (std::holds_alternative<AnalogComBusID>(*ch)) {
		const AnalogComBusID id = std::get<AnalogComBusID>(*ch);

			// Check for a centred channel: back from the logical value, the reverse of cbRead
		if (bus.analogBus[static_cast<uint8_t>(id)].zeroAtNeutral) {
			value += CbusNeutral;
		}

			// The bus holds 16 bits
		combus_set_raw_analog(bus, id, static_cast<uint16_t>(value));
	} else {
		combus_set_digital(bus, std::get<DigitalComBusID>(*ch), value != 0u);
	}
}


// =============================================================================
// 1. PUBLIC API
// =============================================================================

/**
 * @brief Placeholder lifecycle init for the CbChain array.
 *
 * @details Kept as a symmetric counterpart to dc_dev_init() / srv_dev_init().
 *   Each CbProcFn self-inits on first update call via zero-state detection.
 */
void proc_chain_init(CbChain* /*channels*/, uint8_t /*count*/)
{
	// Stages self-init on first update call (zero-state detection).
}


/**
 * @brief Process a single CbChain — dispatch all processors.
 *
 * @details Sequence:
 *   1. Seed value from chain.inCh (0 when inCh = nullopt).
 *   2. Proc loop — all procs, in order:
 *        a. Inject secondary input: `proc.inValue` ← bus[proc.inCh].
 *        b. Skip when `claimed = true`.
 *        c. Call `proc.fn(&proc, value, claimed)`.
 *        d. Commit proc side-output: bus[proc.outCh] ← proc.outValue.
 *   3. Commit final value to chain.outCh.
 *
 * @param ch   Channel descriptor (procs).
 * @param bus  Shared ComBus for this cycle.
 */
void proc_chain_step(CbChain& ch, ComBus& bus)
{
	// --- 1. Seed pipeline from chain.inCh ------------------------------------
	int32_t  value   = cbRead(bus, ch.inCh);
	bool     claimed = false;

	// --- 2. Process chain ----------------------------------------------------
	for (uint8_t p = 0; p < ch.procCount; ++p) {
		CbProc& proc = ch.procs[p];
		if (proc.fn == nullptr) continue;

		//  a. Inject secondary input from proc.inCh.
		proc.inValue = cbRead(bus, proc.inCh);

		//  b. Skip when claimed.
		if (claimed) continue;

		//  c. Call proc fn (no bus access inside fn).
		proc.fn(&proc, value, claimed);

		//  d. Commit proc side-output.
		cbWrite(bus, proc.outCh, proc.outValue);
	}

	// --- 3. Commit final pipeline value to chain.outCh -----------------------
	cbWrite(bus, ch.outCh, value);
}


/**
 * @brief Update all channels — iterates the array and calls proc_chain_step().
 *
 * @param channels  Channel array (may be nullptr when count == 0).
 * @param count     Number of channels.
 * @param bus       Shared ComBus — forwarded to each proc_chain_step().
 */
void proc_chain_update(CbChain* channels, uint8_t count, ComBus& bus)
{
	for (uint8_t p = 0; p < count; ++p) {
		proc_chain_step(channels[p], bus);
	}
}

// EOF proc_chain.cpp
