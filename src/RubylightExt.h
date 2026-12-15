// CLUE: Rubylight protocol extensions, the parts with no connection state, so they can be tested
// on their own (Clue's test/clue_rubylight_test.c). Wire formats: docs/control-messages.md in
// RamazanKara/Rubylight. Every extension is gated on what the host advertises, never on its name.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// The control message ids a host takes, from every "a=x-rl-control:" line of its RTSP DESCRIBE
// answer, merged. Hosts that do not send the line (ClueHost, Sunshine, GFE) leave it empty, and
// then no Rubylight message is sent to them.
#define RL_MAX_CONTROL_IDS 64
typedef struct _RL_CONTROL_LIST {
    uint16_t ids[RL_MAX_CONTROL_IDS];
    int count;
} RL_CONTROL_LIST;

// Fills list from an SDP payload (NUL-terminated). Ids are hexadecimal ("0x5530"), comma
// separated; anything that is not a 16-bit hex number is skipped, and duplicates are kept once.
void RlParseControlList(const char* sdp, RL_CONTROL_LIST* list);

bool RlControlListHas(const RL_CONTROL_LIST* list, uint16_t id);

// HDR formats beyond stock HDR10 (rubylight_protocol::hdr). The host lists what a stream can carry
// in "a=x-rl-video.hdrFormats:" of its DESCRIBE answer; the client picks one bit with
// "x-rl-video[0].hdrFormat" in its ANNOUNCE, only together with HDR. No attribute, or 0, is
// stock PQ, and a host refuses an ANNOUNCE that picks a format it did not offer.
#define RL_HDR_PQ 0x01
#define RL_HDR_HLG 0x02
#define RL_HDR_DV_81 0x04 // Dolby Vision profile 8.1: HEVC Main10, PQ base layer, RPU NAL units
#define RL_HDR_DV_84 0x08 // Dolby Vision profile 8.4: HEVC Main10, HLG base layer
#define RL_HDR_DV_101 0x10 // Dolby Vision profile 10.1: AV1 Main10, RPU metadata OBUs
#define RL_HDR_ALL 0x1F
// Offer flags count down from the top bit and are never a format
#define RL_HDR_OFFER_FLAGS 0xC0

// The formats a DESCRIBE answer offers, from its "a=x-rl-video.hdrFormats:" line (decimal, offer
// flags included), or 0 when there is no such line or it is not a number from 0 to 255.
uint8_t RlParseHdrFormats(const char* sdp);

// The one format to put in the ANNOUNCE, or 0 for none: requested is a single format bit the
// DESCRIBE offered, the stream is HDR (10-bit), and the negotiated codec carries it (Dolby
// Vision profile 8 and HLG on HEVC, profile 10 and HLG on AV1). Anything else is 0, so the
// stream stays stock HDR10 or SDR and the host has nothing to refuse.
uint8_t RlChooseHdrFormat(uint8_t requested, uint8_t offered, bool tenBit, bool hevc, bool av1);
