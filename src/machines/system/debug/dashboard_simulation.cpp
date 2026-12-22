/******************************************************************************
 * @file dashboard_simulation.cpp
 * @brief ANSI terminal dashboard — Layer 3 simulation module view.
 *****************************************************************************/

#ifdef DEBUG_DASHBOARD

#include "dashboard_simulation.h"
#include <core/system/debug/dashboard/dashboard.h>
#include <struct/combus_proc_struct.h>                          // CbChain, CbProc
#include <machines/config/config.h>                          // Combus definitions
#include <core/system/combus/processors/motion/cb_ramp.h>    // CbRampCfg, CbRampState
#include <core/system/combus/processors/base/cb_bypass.h>    // CbBypassCfg
#include <core/system/combus/processors/modules/gear/gear_struct.h>    // GearProcCfg, GearFsmState
#include <core/system/combus/combus_res.h>                   // CbusNeutral (RPM computation)
#include <machines/system/chain_runner.h>                      // chains_active()

#include <Arduino.h>
#include <stdio.h>
#include <string.h>


// =============================================================================
// 1. PRIVATE STATE
// =============================================================================

static const ComBus*  s_bus  = nullptr;
static const EnvCfg*  s_mach = nullptr;


// =============================================================================
// 2. PRIVATE HELPERS
// =============================================================================

/** @brief Short display name for an AnalogComBusID channel. */
static const char* aCh(AnalogComBusID id)
{
	switch (id) {
		case AnalogComBusID::ENGINE_RPM_BUS:       return "RPM";
		case AnalogComBusID::STEERING_BUS:         return "STEER_IN";
		case AnalogComBusID::DUMP_BUS:             return "DUMP_IN";
		case AnalogComBusID::TRACTION_BUS:         return "TRACTION";
		case AnalogComBusID::GEAR_BUS:             return "GEAR";
		case AnalogComBusID::DIRECTION_BUS:        return "DIRECTION";
		case AnalogComBusID::BRAKE_BUS:            return "BRAKE";
		case AnalogComBusID::GEAR_SUB_CTRL:          return "SUBGEAR";
		case AnalogComBusID::ENGINE_LOAD_BUS:      return "LOAD";
		case AnalogComBusID::CRUISE_CTRL:          return "CRUISE";
		case AnalogComBusID::THROTTLE_STICK:       return "THR_STK";
		default:                                    return "?";
	}
}

/** @brief Name of a stage of the stack, for the table. */
static const char* stageName(ChainStage stage)
{
	switch (stage) {
		case ChainStage::BODY:       return "body";
		case ChainStage::PROCESSING: return "process";
		default:                     return "simul.";
	}
}

/** @brief Short display name for a DigitalComBusID channel. */
static const char* dCh(DigitalComBusID id)
{
	switch (id) {
		case DigitalComBusID::HORN_BTN:      return "HORN_BTN";
		case DigitalComBusID::LIGHTS_BUS:   return "LIGHTS";
		case DigitalComBusID::KEY_BTN:       return "KEY_BTN";
		case DigitalComBusID::VBAT_FAIL:  return "FS_VBAT";
		case DigitalComBusID::BRAKING:       return "BRAKING";
		case DigitalComBusID::DIRECT_DRIVE_BTN: return "DIR_BTN";
		case DigitalComBusID::SUBGEAR_SET_BTN: return "SG_SET";
		case DigitalComBusID::GEAR_UP_BTN:     return "GR_UP";
		case DigitalComBusID::GEAR_DOWN_BTN:   return "GR_DN";
		default:                             return "?";
	}
}

/// @brief Name of the channel of a chain end, for the table.
static const char* endName(const std::optional<std::variant<AnalogComBusID, DigitalComBusID>>& ch)
{
	if (!ch.has_value()) { return "-"; }

	const char* name = std::holds_alternative<AnalogComBusID>(*ch)
	                 ? s_bus->analogBus[static_cast<uint8_t>(std::get<AnalogComBusID>(*ch))].infoName
	                 : s_bus->digitalBus[static_cast<uint8_t>(std::get<DigitalComBusID>(*ch))].infoName;

	return name ? name : "?";
}


/// @brief Live value of a chain end: percent of one side for a centred analog, raw for another, ON / off for a digital.
static void endValue(const std::optional<std::variant<AnalogComBusID, DigitalComBusID>>& ch, char* out, size_t n)
{
	if (!ch.has_value()) { snprintf(out, n, "-"); return; }

	if (std::holds_alternative<DigitalComBusID>(*ch)) {
		const bool on = s_bus->digitalBus[static_cast<uint8_t>(std::get<DigitalComBusID>(*ch))].value;
		snprintf(out, n, "%s", on ? "ON" : "off");
		return;
	}

	const AnalogComBus& a = s_bus->analogBus[static_cast<uint8_t>(std::get<AnalogComBusID>(*ch))];

	if (a.zeroAtNeutral) { snprintf(out, n, "%+d%%", (int)dashPctBipolar(a.value, s_bus->analogBusMaxVal)); }
	else                 { snprintf(out, n, "%u", (unsigned)a.value); }
}


/**
 * @brief Render one proc slot as a single dLine().
 *
 * @details Always produces exactly one dLine() call — guarantees uniform
 *   row height in the detail sub-view regardless of proc count.
 *   Shows config content for known proc types ("bypass", "ramp");
 *   generic fallback for others; "---" for empty slots (nullptr or fn==nullptr).
 *
 * @param idx   Slot index (0-based) shown in the row label.
 * @param proc  Pointer to the CbProc; nullptr or fn==nullptr → "---" row.
 */
static void render_proc_row(uint8_t idx, const CbProc* proc)
{
	if (proc == nullptr || proc->fn == nullptr) {
		dLine("  Proc %u : ---", (unsigned)idx);
		return;
	}
	const char* pname = proc->name ? proc->name : "?";

	if (strcmp(pname, "bypass") == 0) {
		DigitalComBusID condCh = DigitalComBusID{};
		if (proc->inCh.has_value() && std::holds_alternative<DigitalComBusID>(*proc->inCh))
			condCh = std::get<DigitalComBusID>(*proc->inCh);
		const bool active = s_bus->digitalBus[static_cast<uint8_t>(condCh)].value;
		dLine("  Proc %u : bypass    condCh: %-10s  active: %-3s",
		      (unsigned)idx, dCh(condCh), active ? "YES" : "no ");
	}
	else if (strcmp(pname, "ramp") == 0 && proc->cfg) {
		const CbRampCfg*   cfg = static_cast<const CbRampCfg*>(proc->cfg);
		const CbRampState* st  = static_cast<const CbRampState*>(proc->state);
		const uint16_t      pos = st ? static_cast<uint16_t>(st->currentPos + CbusNeutral) : 0u;   // shown raw
		const int16_t       pct = st ? dashPctBipolar(pos, s_bus->analogBusMaxVal) : 0;
		if (cfg->accelDownSteps != 0u) {
			dLine("  Proc %u : ramp     period: %3u ms  accel+: %5u  accel-: %5u  brake: %5u  |  pos: %5u %+4d%%",
			      (unsigned)idx,
			      (unsigned)cfg->rampTimeMs,
			      (unsigned)cfg->accelSteps,
			      (unsigned)cfg->accelDownSteps,
			      (unsigned)cfg->brakeSteps,
			      (unsigned)pos, (int)pct);
		} else {
			dLine("  Proc %u : ramp     period: %3u ms  accel:  %5u  brake:  %5u  |  pos: %5u %+4d%%",
			      (unsigned)idx,
			      (unsigned)cfg->rampTimeMs,
			      (unsigned)cfg->accelSteps,
			      (unsigned)cfg->brakeSteps,
			      (unsigned)pos, (int)pct);
		}
	}
	else if (strcmp(pname, "gear-fsm") == 0 && proc->cfg) {
		const GearProcCfg*  cfg  = static_cast<const GearProcCfg*>(proc->cfg);
		const GearFsmState* st   = static_cast<const GearFsmState*>(proc->state);
		const int8_t        gear = st ? st->gear    : 0;
		const int8_t        sg   = st ? st->subGear : 0;
		const uint16_t      ramp = (gear >= 1)
		                         ? cfg->profile->gear[gear - 1].rampTime : 0u;
		//  RPM is now fed directly from ENGINE_RPM_BUS (seeded from inCh); read live from bus.
		const uint16_t rpm = s_bus->analogBus[static_cast<uint8_t>(AnalogComBusID::ENGINE_RPM_BUS)].value;
		const uint16_t maxRpm = cfg->profile->gear[cfg->profile->gearCount - 1].upShift;
		dLine("  Proc %u : gear-fsm  gear: %d/%d  sub: %d/%d  ramp: %4u ms  rpm: %4u/%u",
		      (unsigned)idx,
		      (int)gear, (int)cfg->profile->gearCount,
		      (int)sg,   (int)cfg->profile->subGearCount,
		      (unsigned)ramp,
		      (unsigned)rpm,  (unsigned)maxRpm);
	}
	else if (strcmp(pname, "gear-ratio") == 0 && proc->cfg) {
		const GearProcCfg* cfg  = static_cast<const GearProcCfg*>(proc->cfg);
		const uint16_t     curG = s_bus->analogBus[static_cast<uint8_t>(AnalogComBusID::GEAR_BUS)].value;
		{
			char rbuf[48]; int rp = 0;
			for (uint8_t g = 0u; g < cfg->profile->gearCount && rp < 40; ++g)
				rp += snprintf(rbuf + rp, sizeof(rbuf) - (size_t)rp,
				               "G%u:R%-4u  ", g + 1u, (unsigned)cfg->profile->gear[g].gearRatio);
			dLine("  Proc %u : gear-ratio  G%u active  |  %s",
			      (unsigned)idx, (unsigned)curG, rbuf);
		}
	}
	else {
		dLine("  Proc %u : %-10s  fn: %s",
		      (unsigned)idx, pname, proc->fn ? "active" : "null");
	}
}


// =============================================================================
// 3. MAIN VIEW  (the chains that run)
// =============================================================================

static void render_sim_view()
{
	if (!s_bus) return;

	char upt[12];
	fmtUptime(upt, sizeof(upt));

	dPre();
	dTop();
	{
		char left[72], right[28];
		const int lLen = snprintf(left, sizeof(left), "  [ CHAINS ]  level: %s  -  %u running",
		                          chains_sim_level() ? "simulation" : "minimal", (unsigned)chains_active_count());
		const int rLen = snprintf(right, sizeof(right), "uptime: %s  ", upt);
		dLine("%s%*s%s", left, (int)DashInnerW - lLen - rLen, "", right);
	}
	dMid();
	dLine("  %-2s  %-6s  %-16s  %-20s %8s  %-20s %8s  steps",
	      "#", "stage", "name", "in", "", "out", "");
	dMid();
	for (uint8_t i = 0u; i < chains_active_count(); ++i) {
		const CbChain& ch = chains_active(i);

		char inVal[12], outVal[12];
		endValue(ch.inCh,  inVal,  sizeof(inVal));
		endValue(ch.outCh, outVal, sizeof(outVal));

			// Step names, '+'-separated, truncated
		char steps[28] = "";
		for (uint8_t p = 0u; p < ch.procCount && ch.procs != nullptr && p < 4u; ++p) {
			if (p > 0u) strncat(steps, "+", sizeof(steps) - strlen(steps) - 1u);
			strncat(steps, ch.procs[p].name ? ch.procs[p].name : "?", sizeof(steps) - strlen(steps) - 1u);
		}
		if (ch.procCount == 0u) snprintf(steps, sizeof(steps), "(copy)");

		dLine("  %2u  %-6s  %-16.16s  %-20.20s %8s  %-20.20s %8s  %s",
		      (unsigned)i,
		      stageName(chains_active_stage(i)),
		      ch.name ? ch.name : "?",
		      endName(ch.inCh), inVal,
		      endName(ch.outCh), outVal,
		      steps);
	}

		// The drivetrain, as the sound will hear it: the gear (0 = a shift), the engine speed, the load
	if (chains_sim_level()) {
		const auto a = [](AnalogComBusID id) { return s_bus->analogBus[static_cast<uint8_t>(id)].value; };
		const auto centred = [](uint16_t v) { return static_cast<int>((static_cast<int32_t>(v) - CbusNeutral) * 100 / CbusSide); };

		dMid();
		dLine("  drivetrain   gear: %u   rpm: %4u   load: %3u%%   wheels: %+4d%%   cruise: %+4d%%   sub: %u",
		      (unsigned)a(AnalogComBusID::GEAR_BUS),
		      (unsigned)a(AnalogComBusID::ENGINE_RPM_BUS),
		      (unsigned)(static_cast<uint32_t>(a(AnalogComBusID::ENGINE_LOAD_BUS)) * 100u / CbusMaxVal),
		      centred(a(AnalogComBusID::TRACTION_BUS)),
		      centred(a(AnalogComBusID::CRUISE_CTRL)),
		      (unsigned)a(AnalogComBusID::GEAR_SUB_CTRL));
	}
	dBot();
}


// =============================================================================
// 4. DETAIL VIEW  (one sub-item per chain)
// =============================================================================

/// Number of step rows always rendered per detail sub-view (uniform height).
static constexpr uint8_t kMaxProcRows = 4u;

static void render_channel_detail(uint8_t idx)
{
	if (!s_bus || idx >= chains_active_count()) return;

	const CbChain& ch = chains_active(idx);

	char inVal[12], outVal[12];
	endValue(ch.inCh,  inVal,  sizeof(inVal));
	endValue(ch.outCh, outVal, sizeof(outVal));

	char upt[12];
	fmtUptime(upt, sizeof(upt));

	dPre();
	dTop();
	{
		char left[96], right[28];
		const int lLen = snprintf(left, sizeof(left), "  [ CHAINS ]  #%u - %s  (%s stage, %s level)",
		                          (unsigned)(idx + 1u),
		                          ch.name ? ch.name : "?",
		                          stageName(chains_active_stage(idx)),
		                          chains_sim_level() ? "simulation" : "minimal");
		const int rLen = snprintf(right, sizeof(right), "uptime: %s  ", upt);
		dLine("%s%*s%s", left, (int)DashInnerW - lLen - rLen, "", right);
	}
	dMid();
	dLine("  in:  %-24.24s %8s", endName(ch.inCh),  inVal);
	dLine("  out: %-24.24s %8s   (live)", endName(ch.outCh), outVal);
	dMidLabel("steps");
	for (uint8_t p = 0u; p < kMaxProcRows; ++p) {
		const CbProc* proc = (ch.procs != nullptr && p < ch.procCount) ? &ch.procs[p] : nullptr;
		render_proc_row(p, proc);
	}
	dBot();
}

static uint8_t sim_detail_count()
{
	return chains_active_count();
}

static void render_sim_detail()
{
	if (!s_bus) return;
	render_channel_detail(dashboard_detail_index());
}


// =============================================================================
// 5. PUBLIC API
// =============================================================================

void dashboard_simulation_register(const ComBus* bus, const EnvCfg* mach) {
	s_bus  = bus;
	s_mach = mach;
	dashboard_register_slot('6', "chains", render_sim_view);
	dashboard_register_detail('6', sim_detail_count, render_sim_detail);
}


#endif // DEBUG_DASHBOARD

// EOF dashboard_simulation.cpp
