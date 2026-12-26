/******************************************************************************
 * @file  input_sources.cpp
 * @brief The command sources of a machine board: its modules, run by the source manager.
 *****************************************************************************/

#include "input_sources.h"

	// The module of the remote of the project is not wired on a machine yet (only the
	// bench wires it): without it, nobody would write NODE_LINK_FAIL, and the machine
	// would stay IDLE without a word.  TODO(chantier Remote firmware): wire it here.
#if defined(HAS_REMOTE_NODE)
#error "HAS_REMOTE_NODE: the module of the remote is not wired on a machine yet (input_sources.cpp)"
#endif

#if defined(HAS_REMOTE_PS4)

#include <iterator>   // std::size

#include <combus_peer_links.h>                                    // generated: kRemote*Inputs, kRemote*RestInputs
#include <core/system/input/remote_source.h>                      // remote_sources_update()
#include <core/system/input/remote_module.h>                      // RemoteModule
#include <core/system/debug/logging/debug.h>                      // sys_log_warn()
#include <core/system/combus/combus_access.h>                     // combus_get_analog()
#include <core/system/input/ps4/ps4_backend.h>                    // ps4_backend_begin(), ps4_backend_sample_age_ms(), ps4_backend_refresh()
#include <core/config/machines/dumper_truck/inputs/ps4_map.h>     // kPs4TypeMap, ps4_instance_map()
#include <core/system/modules/key/cb_key.h>                       // kKeyEmulatedShortMs



// =============================================================================
// 1. THE SOURCES OF THE BOARD
// =============================================================================

	/// The inputs of the type on this board: what a mapper may write, what the source manager takes back.
static const RemoteInputs kInputs = {
	{ combus::peer::kRemoteAnalogInputs,  combus::peer::kRemoteAnalogInputCount },
	{ combus::peer::kRemoteDigitalInputs, combus::peer::kRemoteDigitalInputCount },
};


	/// The PS4 controller: one read every 10 ms (100 Hz, the ceiling), no reframing yet.
static constexpr uint32_t kPs4PeriodMs = 10u;
static_assert(remote_period_ok(kPs4PeriodMs), "PS4 module: read period over kRemoteSourceMaxHz");

	/// Oldest report that still drives.  Measured on the Volvo: about 760 reports per second, 55 ms between
	/// two at most in good reception, over 130 ms at the limit of range.
static constexpr uint32_t kPs4MaxAgeMs = 250u;   // under a Bluetooth reconnection (> 1 s): the values of before a loss never drive (review 09)

#if defined(PS4_BLUETOOTH_ADDRESS)
static const char kPs4Address[] = PS4_BLUETOOTH_ADDRESS;
#endif

static RemoteModuleCfg s_ps4Cfg = {
	.name        = "ps4",
#if defined(PS4_BLUETOOTH_ADDRESS)
	.backend     = { ps4_backend_begin, ps4_backend_sample_age_ms, ps4_backend_refresh, const_cast<char*>(kPs4Address) },
#else
	.backend     = { ps4_backend_begin, ps4_backend_sample_age_ms, ps4_backend_refresh, nullptr },
#endif
	.periodMs    = kPs4PeriodMs,
	.maxAgeMs    = kPs4MaxAgeMs,
	.reframer    = { nullptr, 0u },
	.typeMap     = &kPs4TypeMap,
	.instanceMap = nullptr,          // set at boot: ps4_instance_map()
	.inputs      = &kInputs,
};

static RemoteModuleState s_ps4State;
static RemoteModule      s_ps4 = { &s_ps4Cfg, &s_ps4State };


static const RemoteSourceDev kSources[] = {
	{ "ps4", remote_module_poll, remote_module_apply, &s_ps4 },
};

	/// The inputs a source must find at rest before it drives (safeAtInit in the .cb).
static const RemoteInputs kRestInputs = {
	{ combus::peer::kRemoteAnalogRestInputs,  combus::peer::kRemoteAnalogRestInputCount },
	{ combus::peer::kRemoteDigitalRestInputs, combus::peer::kRemoteDigitalRestInputCount },
};

	/// The key a source without a key button turns at each take-over (none here: the PS4 has TRIANGLE).
static const DigitalComBusID kKeyInput = DigitalComBusID::KEY_BTN;
static_assert(kRemoteKeyPulseMs == kKeyEmulatedShortMs, "the key of a source without a key button must be a short pulse of the key module");

static RemoteSources s_sources = {
	.devs     = kSources,
	.count    = static_cast<uint8_t>(std::size(kSources)),
	.inputs   = kInputs,
	.rest     = kRestInputs,
	.keyInput = &kKeyInput,
};



// =============================================================================
// 2. API
// =============================================================================

	/// The table of the instance, if it declares one, is known at link time only.
void input_sources_begin( void )
{
	s_ps4Cfg.instanceMap = ps4_instance_map();

	remote_module_begin(s_ps4);
}


	/// The runlevel chain refuses a start while an input is held: a press of the key says which one.
static void logRefusedStart( const ComBus& bus )
{
	static bool s_keyWasPressed = false;

	const bool     pressed  = bus.digitalBus[static_cast<uint8_t>(DigitalComBusID::KEY_BTN)].value;
	const bool     atRest   = bus.digitalBus[static_cast<uint8_t>(DigitalComBusID::INPUTS_SAFE_INIT)].value;
	const int32_t  runlevel = combus_get_analog(bus, AnalogComBusID::RUNLEVEL);

		// Check for a new press, on a machine that is not running, with an input held
	if (pressed && !s_keyWasPressed && !atRest && runlevel != static_cast<int32_t>(RunLevel::RUNNING)) {
		sys_log_warn("[REMOTE_SOURCE] start refused, release these inputs:\n");
		remote_sources_log_held(s_sources, bus);
	}

	s_keyWasPressed = pressed;
}


void input_sources_update( ComBus& bus )
{
	remote_sources_update(s_sources, bus);
	logRefusedStart(bus);
}


	/// A name only in state ONE: the index of the watch is valid then only.
const char* input_sources_driver( void )
{
	if (s_sources.watch.state != RemoteSourceState::ONE) { return nullptr; }

	return s_sources.devs[s_sources.watch.active].name;
}

#else  // HAS_REMOTE_PS4

	// No source module on this board: nothing to start, nothing to run, nobody drives.
void input_sources_begin( void ) {}

void input_sources_update( ComBus& /*bus*/ ) {}

const char* input_sources_driver( void ) { return nullptr; }

#endif  // HAS_REMOTE_PS4

// EOF input_sources.cpp
