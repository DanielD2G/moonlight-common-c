// CLUE: Rubylight's FEC loss report, control message 0x5539 (client to host).
//
// The block accounting is translated from Rubylight's Nightjar client,
// client/protocol/core/src/fec_report.rs (FecTally, blocks_never_seen, FecReport::encode),
// https://github.com/RamazanKara/Rubylight
// Copyright (C) RamazanKara and the Rubylight contributors. Licensed under GPL-3.0.
// Modified for Clue: translated from Rust to C, and split between the video receive
// thread (block accounting into atomic counters, no locks or allocation) and the control
// stream's periodic thread (the report once a second, or early after an unrecovered block).
#include "RlFecReport.h"

#include <stdatomic.h>
#include <string.h>

static uint32_t satAdd(uint32_t a, uint32_t b) {
    uint32_t sum = a + b;
    return sum < a ? UINT32_MAX : sum;
}

static uint32_t satMul(uint32_t a, uint32_t b) {
    uint64_t product = (uint64_t)a * b;
    return product > UINT32_MAX ? UINT32_MAX : (uint32_t)product;
}

static void count(RL_FEC_COUNTS* counts, uint32_t data, uint32_t parity, uint32_t missing, uint32_t unrecovered) {
    counts->dataShards = satAdd(counts->dataShards, data);
    counts->parityShards = satAdd(counts->parityShards, parity);
    counts->missingShards = satAdd(counts->missingShards, missing);
    counts->unrecoveredBlocks = satAdd(counts->unrecoveredBlocks, unrecovered);
}

// Blocks that never arrived between two finished blocks: those after `last` in its frame, and
// those before `next` (whole frames in between, then the earlier blocks of next's frame).
static void blocksNeverSeen(const RL_FEC_BLOCK* last, const RL_FEC_BLOCK* next, uint32_t* afterLast, uint32_t* beforeNext) {
    uint32_t frames = next->frame - last->frame;

    *afterLast = 0;
    *beforeNext = 0;
    if (frames == 0) {
        uint32_t following = (uint32_t)last->blockIndex + 1;
        *beforeNext = next->blockIndex > following ? next->blockIndex - following : 0;
        return;
    }
    if (frames > RL_FEC_MAX_SKIPPED_FRAMES + 1) {
        return;
    }
    if (!last->unrecovered) {
        uint32_t following = (uint32_t)last->blockIndex + 1;
        *afterLast = last->blockCount > following ? last->blockCount - following : 0;
    }
    *beforeNext = frames - 1 + next->blockIndex;
}

static void lost(RL_FEC_COUNTS* counts, const RL_FEC_BLOCK* like, uint32_t blocks) {
    if (blocks > 0) {
        uint32_t data = satMul(like->dataShards, blocks);
        uint32_t parity = satMul(like->parityShards, blocks);
        count(counts, data, parity, satAdd(data, parity), blocks > UINT16_MAX ? UINT16_MAX : blocks);
    }
}

void RlFecTallyBlock(RL_FEC_SEQUENCE* sequence, const RL_FEC_BLOCK* block, RL_FEC_COUNTS* counts) {
    uint32_t total = satAdd(block->dataShards, block->parityShards);
    uint32_t sent, missing, data;

    if (block->unrecovered) {
        // All of a block that did not recover counts, and every shard that did not arrive
        sent = total;
        missing = total > block->arrivedShards ? total - block->arrivedShards : 0;
    }
    else {
        // A rebuilt block counts up to the last shard that arrived
        uint32_t seen = satAdd(block->arrivedShards, block->missingShards);
        sent = seen < total ? seen : total;
        missing = block->missingShards < sent ? block->missingShards : sent;
    }
    data = sent < block->dataShards ? sent : block->dataShards;
    count(counts, data, sent - data, missing, block->unrecovered ? 1 : 0);

    if (sequence->hasLast) {
        uint32_t afterLast, beforeNext;

        blocksNeverSeen(&sequence->last, block, &afterLast, &beforeNext);
        lost(counts, &sequence->last, afterLast);
        lost(counts, block, beforeNext);
    }
    sequence->last = *block;
    sequence->hasLast = true;
}

bool RlFecReportDue(uint64_t elapsedMs, uint32_t unrecoveredBlocks) {
    return elapsedMs >= RL_FEC_NOMINAL_INTERVAL_MS ||
           (unrecoveredBlocks > 0 && elapsedMs >= RL_FEC_MIN_INTERVAL_MS);
}

static void put16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

void RlFecEncodeReport(const RL_FEC_REPORT* report, uint8_t out[RL_FEC_REPORT_BYTES]) {
    memset(out, 0, RL_FEC_REPORT_BYTES);
    out[0] = 1; // version; flags and reserved stay 0
    put32(out + 4, report->seq);
    put32(out + 8, report->dataShards);
    put32(out + 12, report->parityShards);
    put32(out + 16, report->missingShards);
    put16(out + 20, report->unrecoveredBlocks);
    put16(out + 22, report->intervalMs);
}

// Written by the video receive thread, consumed by the control thread. A block adds data,
// parity, missing, then unrecovered (sequentially consistent); the reader takes them in the
// reverse order, so a report
// never holds a block's missing shards without the data and parity they belong to.
static atomic_uint_fast32_t accData, accParity, accMissing, accUnrecovered;
static atomic_uint_fast64_t firstBlockMs; // 0 until the first block
static atomic_bool enabledFlag;

// Control thread only
static uint64_t sinceMs;
static uint32_t nextSeq;

void RlFecReportReset(void) {
    atomic_store(&accData, 0);
    atomic_store(&accParity, 0);
    atomic_store(&accMissing, 0);
    atomic_store(&accUnrecovered, 0);
    atomic_store(&firstBlockMs, 0);
    atomic_store(&enabledFlag, false);
    sinceMs = 0;
    nextSeq = 0;
}

void RlFecReportSetEnabled(bool enabled) {
    atomic_store(&enabledFlag, enabled);
}

bool RlFecReportEnabled(void) {
    return atomic_load_explicit(&enabledFlag, memory_order_relaxed);
}

void RlFecReportNoteBlock(RL_FEC_SEQUENCE* sequence, const RL_FEC_BLOCK* block, uint64_t nowMs) {
    RL_FEC_COUNTS counts = { 0 };
    uint_fast64_t expected = 0;

    RlFecTallyBlock(sequence, block, &counts);
    atomic_compare_exchange_strong(&firstBlockMs, &expected, nowMs != 0 ? nowMs : 1);
    atomic_fetch_add(&accData, counts.dataShards);
    atomic_fetch_add(&accParity, counts.parityShards);
    atomic_fetch_add(&accMissing, counts.missingShards);
    atomic_fetch_add(&accUnrecovered, counts.unrecoveredBlocks);
}

static uint32_t clamp32(uint_fast32_t v) {
    return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v;
}

bool RlFecReportTake(uint64_t nowMs, RL_FEC_REPORT* report) {
    uint64_t first = atomic_load(&firstBlockMs);
    uint64_t elapsed;
    uint32_t unrecovered, missing, parity, data;

    // Reports start with the stream's first video block
    if (first == 0) {
        return false;
    }
    if (sinceMs == 0) {
        sinceMs = first;
    }
    elapsed = nowMs > sinceMs ? nowMs - sinceMs : 0;
    if (!RlFecReportDue(elapsed, (uint32_t)atomic_load(&accUnrecovered))) {
        return false;
    }

    unrecovered = clamp32(atomic_exchange(&accUnrecovered, 0));
    missing = clamp32(atomic_exchange(&accMissing, 0));
    parity = clamp32(atomic_exchange(&accParity, 0));
    data = clamp32(atomic_exchange(&accData, 0));
    sinceMs = nowMs;

    // After a stall longer than the host accepts, start a fresh interval. While sending is
    // off the counts are dropped here without using a sequence number.
    if (elapsed > RL_FEC_MAX_INTERVAL_MS || !RlFecReportEnabled()) {
        return false;
    }

    report->seq = nextSeq++;
    report->dataShards = data;
    report->parityShards = parity;
    report->missingShards = missing;
    report->unrecoveredBlocks = unrecovered > UINT16_MAX ? UINT16_MAX : (uint16_t)unrecovered;
    report->intervalMs = (uint16_t)elapsed;
    return true;
}
