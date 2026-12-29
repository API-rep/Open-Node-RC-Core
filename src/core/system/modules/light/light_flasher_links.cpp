/******************************************************************************
 * @file  light_flasher_links.cpp
 * @brief The flasher and the links: a link must carry its rhythm without making it uneven.
 *
 * @details Why and how: light_flasher_links.h.
 *****************************************************************************/

#include "light_flasher_links.h"

#include <core/system/combus/protocol/link/combus_link_setup.h>   // combus_link_tx_period_ms(), combus_link_sends_digital()



// =============================================================================
// 1. API
// =============================================================================

/**
 * @brief The limit: a share of the shortest phase of the rhythm.
 *
 * @details The shortest phase is the flash (`onMs`) or the pause (`periodMs - onMs`): an edge
 *   late by more than its share eats most of it.
 */

uint32_t light_flasher_max_frame_ms(const LightFlasherCfg& cfg)
{
	const uint32_t on    = cfg.onMs;
	const uint32_t off   = (cfg.periodMs > cfg.onMs) ? static_cast<uint32_t>(cfg.periodMs - cfg.onMs) : 0u;
	const uint32_t phase = (on < off) ? on : off;
	const uint32_t limit = phase * cfg.linkJitterPermil / 1000u;

	return (limit > 0u) ? limit : 1u;
}


/**
 * @brief Each link that sends a channel of the rhythm, against the limit.
 *
 * @details In order, for each link: its period of frames (0: it sends nothing, skipped), then
 *   whether it sends one of the channels of the rhythm, then the period against the limit.
 */

uint8_t light_flasher_slow_links(const LightFlasherCfg& cfg, const ComDevMap* maps, uint8_t count,
                                 const uint8_t* ids, uint8_t idCount, uint8_t* first)
{
		// Check
	if (maps == nullptr || ids == nullptr) { return 0u; }

	const uint32_t limit = light_flasher_max_frame_ms(cfg);
	uint8_t        slow  = 0u;

	for (uint8_t i = 0u; i < count; ++i) {
		const uint32_t period = combus_link_tx_period_ms(maps[i]);

			// Check: an end that sends, slower than the limit
		if (period == 0u || period <= limit) { continue; }

		for (uint8_t k = 0u; k < idCount; ++k) {
			if (combus_link_sends_digital(maps[i], ids[k])) {
				if (first != nullptr && slow == 0u) { *first = i; }
				++slow;
				break;
			}
		}
	}
	return slow;
}

// EOF light_flasher_links.cpp
