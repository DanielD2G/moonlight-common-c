// CLUE: Rubylight's FEC loss report, control message 0x5539 (client to host).
//
// The block accounting is translated from Rubylight's Nightjar client,
// client/protocol/core/src/fec_report.rs (FecTally, blocks_never_seen, FecReport::encode),
// https://github.com/RamazanKara/Rubylight
// Copyright (C) RamazanKara and the Rubylight contributors. Licensed under GPL-3.0.
// Modified for Clue: translated from Rust to C, and split between the video receive
// thread (block accounting into atomic counters, no locks or allocation) and the control
// stream's periodic thread (the report once a second, or early after an unrecovered block).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define RL_FEC_REPORT_MESSAGE_TYPE 0x5539
#define RL_FEC_REPORT_BYTES 24
#define RL_FEC_MIN_INTERVAL_MS 250
#define RL_FEC_MAX_INTERVAL_MS 5000
#define RL_FEC_NOMINAL_INTERVAL_MS 1000
// Past this many frames between two finished blocks the gap is a stall, not loss.
#define RL_FEC_MAX_SKIPPED_FRAMES 30

// One video FEC block whose fate is known: rebuilt (or complete), or given up.
typedef struct _RL_FEC_BLOCK {
    uint32_t frame;
    uint8_t blockIndex;
    uint8_t blockCount;
    uint32_t dataShards;
    uint32_t parityShards;
    uint32_t arrivedShards;
    // For a rebuilt block: shards missing before the last one that arrived.
    uint32_t missingShards;
    bool unrecovered;
} RL_FEC_BLOCK;

typedef struct _RL_FEC_COUNTS {
    uint32_t dataShards;
    uint32_t parityShards;
    uint32_t missingShards;
    uint32_t unrecoveredBlocks;
} RL_FEC_COUNTS;

// The last finished block, to count the blocks that never arrived in between.
typedef struct _RL_FEC_SEQUENCE {
    RL_FEC_BLOCK last;
    bool hasLast;
} RL_FEC_SEQUENCE;

typedef struct _RL_FEC_REPORT {
    uint32_t seq;
    uint32_t dataShards;
    uint32_t parityShards;
    uint32_t missingShards;
    uint16_t unrecoveredBlocks;
    uint16_t intervalMs;
} RL_FEC_REPORT;

// Pure parts, unit tested.

// Adds a finished block, and any blocks that never arrived since the previous one, to *counts.
void RlFecTallyBlock(RL_FEC_SEQUENCE* sequence, const RL_FEC_BLOCK* block, RL_FEC_COUNTS* counts);
// Whether a report is due after elapsedMs: once a second, or after 250 ms with an unrecovered block.
bool RlFecReportDue(uint64_t elapsedMs, uint32_t unrecoveredBlocks);
// The 24-byte little-endian wire form.
void RlFecEncodeReport(const RL_FEC_REPORT* report, uint8_t out[RL_FEC_REPORT_BYTES]);

// Runtime state for one connection.

// Forgets everything; call before the streams start.
void RlFecReportReset(void);
// Turns sending on or off (the client decides from the host's capabilities).
void RlFecReportSetEnabled(bool enabled);
bool RlFecReportEnabled(void);
// Video receive thread: a block finished. No locks, no allocation.
void RlFecReportNoteBlock(RL_FEC_SEQUENCE* sequence, const RL_FEC_BLOCK* block, uint64_t nowMs);
// Control thread: true with *report filled when one is due now and sending is on. Counts are
// consumed once the interval has passed either way, so they never pile up while sending is
// off, and sequence numbers count only reports handed out.
bool RlFecReportTake(uint64_t nowMs, RL_FEC_REPORT* report);
