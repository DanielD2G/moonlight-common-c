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
