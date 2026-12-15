// CLUE: the client microphone stream's negotiation and framing, the parts with no connection
// state, so they can be tested on their own (Clue's test/clue_mic_test.c).
//
// Wire format: docs/microphone.md ("For client developers") in RamazanKara/Rubylight, the same as
// Apollo's microphone passthrough (Apollo pull request #1428). Written from that document; no
// Nightjar code is translated here. The stream is set up only when the host offers it in its
// DESCRIBE answer, never because of the host's name.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// x-ss-general.encryption* bit for microphone packets. Hosts never take the microphone in the
// clear, so the stream is only set up when the host lists this bit as supported.
#define CLUE_MIC_SS_ENC_MICROPHONE 0x08

// The DESCRIBE line that offers the stream. The host's own audio uses payload type 97 and video
// uses 96 with a video codec, so "rtpmap:96 opus/" appears only in the microphone offer.
#define CLUE_MIC_SDP_RTPMAP "a=rtpmap:96 opus/48000/"

// SETUP streamid=mic answer header and ANNOUNCE attribute for single PKCS#7 framing
// (Rubylight's rubylight_protocol::mic::FRAMING_HEADER / FRAMING_ATTRIBUTE).
#define CLUE_MIC_FRAMING_HEADER "X-RL-Mic-Framing"
#define CLUE_MIC_FRAMING_ATTRIBUTE "x-rl-mic.framing"
#define CLUE_MIC_FRAMING_SINGLE_PKCS7 1

#define CLUE_MIC_HEADER_BYTES 12
#define CLUE_MIC_PACKET_TYPE_OPUS 0x61
#define CLUE_MIC_MAGIC 0x12345678u
// Keep a datagram within this many bytes.
#define CLUE_MIC_MAX_DATAGRAM 1400
// The largest Opus packet that still fits a datagram after the header and the worst-case
// padding (16 bytes of inner padding at most 15, plus a full outer PKCS#7 block).
#define CLUE_MIC_MAX_OPUS_BYTES (CLUE_MIC_MAX_DATAGRAM - CLUE_MIC_HEADER_BYTES - 32)

// Whether the DESCRIBE answer (NUL-terminated) offers a microphone stream we can use: the rtpmap
// line at the start of a line, and microphone encryption among the supported features.
bool ClueMicHostOffers(const char* sdp, uint32_t encryptionSupported);

// Whether the X-RL-Mic-Framing header value of the SETUP answer (NULL when absent) offers single
// PKCS#7 framing. Only the exact mode 1 counts; surrounding blanks are allowed.
bool ClueMicOffersSinglePkcs7(const char* headerValue);

// Writes the 12-byte little-endian header: flags 0, type 0x61, sequence, the millisecond timestamp
// and the magic.
void ClueMicWriteHeader(uint8_t* out, uint16_t sequence, uint32_t timestampMs);

// The 16-byte AES-CBC IV: the big-endian 32-bit sum of the launch's rikeyid and the sequence
// number, then 12 zero bytes (the IV scheme of the host's audio packets).
void ClueMicIv(uint8_t iv[16], uint32_t riKeyId, uint16_t sequence);

// Legacy (Apollo) framing pads the Opus packet to whole blocks with PKCS#7 before the cipher adds
// its own full PKCS#7 block. Pads buf[0..length) in place and returns the new length, which is
// length itself when it is already whole blocks. buf must hold length + 15 bytes.
int ClueMicPadToBlock(uint8_t* buf, int length);
