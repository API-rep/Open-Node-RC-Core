/******************************************************************************
 * @file  light_flasher_links.h
 * @brief The flasher and the links: a link must carry its rhythm without making it uneven.
 *
 * @details Why.  The indicator channels carry the rhythm itself: the flasher of the main board
 *   switches INDICATOR_LEFT_BUS on and off, the other boards (and a trailer) copy what they
 *   receive, as the wire of a 13-pin plug carries the flashing.  So nothing drifts: only the
 *   main board counts the time.  But an edge waits for the next frame of the link: it arrives
 *   late by 0 to one period of the frames, and that delay changes at each edge.  A constant
 *   delay would be harmless (the lamps only shift); a varying one makes the flashes uneven, one
 *   a little longer, the next a little shorter.
 *
 *   The rule.  The delay a link may add to an edge is a share of the shortest phase of the
 *   rhythm (the flash or the pause): `linkJitterPermil` of the flasher, 25 % by default.  With
 *   the defaults (1.5 Hz, half on: phases of 333 ms), a frame every 83 ms at most.  The limit
 *   follows the setting of the flasher: a faster rhythm asks faster links, without anything to
 *   write elsewhere.
 *
 *   The check.  At boot, on the main board (the board of the flasher), each link of the board
 *   that sends an indicator is checked against the limit: a warning, never a refusal (the link
 *   works, its rhythm is only uneven).  The fix is a higher txHz of the link.
 *
 *   Not covered here: a frame lost, a slow loop on the board that receives.  Measuring the real
 *   gap between the frames received (a jitter, as the ping of a game measures a delay) would
 *   catch them; kept as an idea, if the check of the config is not enough (doc/WIP - Light
 *   rework.md).
 *****************************************************************************/
#pragma once

#include <stdint.h>

#include "light_flasher.h"                                     // LightFlasherCfg
#include <core/system/combus/protocol/link/combus_link_defs.h>  // ComDevMap



// =============================================================================
// 1. API
// =============================================================================

/**
 * @brief The longest period of frames a link may have to carry the rhythm of the flasher.
 *
 * @param cfg  The flasher: its rhythm (`periodMs`, `onMs`) and its tolerance (`linkJitterPermil`).
 * @return `linkJitterPermil` of the shortest phase, in ms (at least 1).
 */

uint32_t light_flasher_max_frame_ms(const LightFlasherCfg& cfg);


/**
 * @brief The links that send one of the channels of the rhythm at a longer period.
 *
 * @param cfg      The flasher.
 * @param maps     The links of the board.
 * @param count    Their number.
 * @param ids      The channels that carry the rhythm (the indicators, DigitalComBusID).
 * @param idCount  Their number.
 * @param first    Out, optional: the index of the first slow link in `maps`.
 * @return How many links are too slow.
 */

uint8_t light_flasher_slow_links(const LightFlasherCfg& cfg, const ComDevMap* maps, uint8_t count,
                                 const uint8_t* ids, uint8_t idCount, uint8_t* first = nullptr);

// EOF light_flasher_links.h
