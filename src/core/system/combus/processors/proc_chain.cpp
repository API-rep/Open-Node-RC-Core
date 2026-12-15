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
 * @details A centred channel (`zeroAt: neutral`) is read as its logical value, signed:
 *   0 at the neutral, `-CbusNeutral` to `+CbusSide` at the ends.  Any other channel is
 *   read as it is.
 */

static int32_t cbRead(const ComBus& bus, const ChanOpt& ch)
{
	if (!ch.has_value()) return 0u;
	if (std::holds_alternative<AnalogComBusID>(*ch)) {
		const auto& slot = bus.analogBus[static_cast<uint8_t>(std::get<AnalogComBusID>(*ch))];

			// Check for a centred channel: the chain sees its logical value
		if (slot.zeroAtNeutral) {
			return static_cast<int32_t>(slot.value) - static_cast<int32_t>(CbusNeutral);
		}

		return slot.value;
	}
	const uint8_t idx = static_cast<uint8_t>(std::get<DigitalComBusID>(*ch));
	return bus.digitalBus[idx].value ? 1u : 0u;
}

/**
 * @brief Read a channel variant as it was at the end of the previous loop.
 *
 * @details Same conversion as cbRead(); without a snapshot, the bus itself is read.
 */

static int32_t cbReadPrev(const ComBus& bus, const CbSnapshot* prev, const ChanOpt& ch)
{
	if (prev == nullptr) return cbRead(bus, ch);
	if (!ch.has_value()) return 0u;
	if (std::holds_alternative<AnalogComBusID>(*ch)) {
		const uint8_t idx = static_cast<uint8_t>(std::get<AnalogComBusID>(*ch));

			// Check for a centred channel: the chain sees its logical value
		if (bus.analogBus[idx].zeroAtNeutral) {
			return static_cast<int32_t>(prev->analog[idx]) - static_cast<int32_t>(CbusNeutral);
		}

		return prev->analog[idx];
	}
	return prev->digital[static_cast<uint8_t>(std::get<DigitalComBusID>(*ch))] ? 1u : 0u;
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

			// The bus holds 16 bits unsigned: a value beyond them is held at the nearest end
		if (value < 0)          { value = 0; }
		if (value > CbusMaxVal) { value = CbusMaxVal; }

		combus_set_raw_analog(bus, id, static_cast<uint16_t>(value));
	} else {
		combus_set_digital(bus, std::get<DigitalComBusID>(*ch), value != 0u);
	}
}


// =============================================================================
// 1. PUBLIC API
// =============================================================================

void proc_chain_snapshot(const ComBus& bus, CbSnapshot& snap)
{
	for (size_t i = 0; i < static_cast<size_t>(AnalogComBusID::CH_COUNT); ++i) {
		snap.analog[i] = bus.analogBus[i].value;
	}
	for (size_t i = 0; i < static_cast<size_t>(DigitalComBusID::CH_COUNT); ++i) {
		snap.digital[i] = bus.digitalBus[i].value;
	}
}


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
 *        a. Inject secondary input: `proc.inValue` ← bus[proc.inCh], or the
 *           snapshot of the previous loop when `proc.inPrev`.
 *        b. Skip when `claimed = true`.
 *        c. Call `proc.fn(&proc, value, claimed)`.
 *        d. Commit proc side-output: bus[proc.outCh] ← proc.outValue.
 *   3. Commit final value to chain.outCh.
 *
 * @param ch    Channel descriptor (procs).
 * @param bus   Shared ComBus for this cycle.
 * @param prev  Snapshot of the previous loop; nullptr = every step reads the bus.
 */
void proc_chain_step(CbChain& ch, ComBus& bus, const CbSnapshot* prev)
{
	// --- 1. Seed pipeline from chain.inCh ------------------------------------
	int32_t  value   = cbRead(bus, ch.inCh);
	bool     claimed = false;

	// --- 2. Process chain ----------------------------------------------------
	for (uint8_t p = 0; p < ch.procCount; ++p) {
		CbProc& proc = ch.procs[p];
		if (proc.fn == nullptr) continue;

		//  a. Inject secondary input from proc.inCh.
		proc.inValue = proc.inPrev ? cbReadPrev(bus, prev, proc.inCh) : cbRead(bus, proc.inCh);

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
 * @brief Run one block.
 *
 * @details In order: 1. every read field of `io` is filled from its bus (or from the
 *   snapshot when the field reads the bus of another chain); 2. the block is called; 3. every write field is
 *   written to its bus.  A field the block does not set keeps its last value.
 */
void proc_block_step(CbBlock& m, ComBus& bus, const CbSnapshot* prev)
{
	uint8_t* io = static_cast<uint8_t*>(m.io);

		// 1. Read
	for (uint8_t i = 0; i < m.readCount; ++i) {
		const CbBlockBinding& r = m.reads[i];
		const ChanOpt ch = r.ch;
		*reinterpret_cast<int32_t*>(io + r.offset) = r.prev ? cbReadPrev(bus, prev, ch) : cbRead(bus, ch);
	}

		// 2. Call
	m.fn(m.cfg, m.state, m.io);

		// 3. Write
	for (uint8_t i = 0; i < m.writeCount; ++i) {
		const CbBlockBinding& w = m.writes[i];
		cbWrite(bus, ChanOpt(w.ch), *reinterpret_cast<const int32_t*>(io + w.offset));
	}
}


void proc_block_update(CbBlock* blocks, uint8_t count, ComBus& bus, const CbSnapshot* prev)
{
	for (uint8_t i = 0; i < count; ++i) {
		proc_block_step(blocks[i], bus, prev);
	}
}


/**
 * @brief Update all channels — iterates the array and calls proc_chain_step().
 *
 * @param channels  Channel array (may be nullptr when count == 0).
 * @param count     Number of channels.
 * @param bus       Shared ComBus — forwarded to each proc_chain_step().
 * @param prev      Snapshot of the previous loop — forwarded as well.
 */
void proc_chain_update(CbChain* channels, uint8_t count, ComBus& bus, const CbSnapshot* prev)
{
	for (uint8_t p = 0; p < count; ++p) {
		proc_chain_step(channels[p], bus, prev);
	}
}

// EOF proc_chain.cpp
