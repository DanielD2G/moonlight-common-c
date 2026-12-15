// CLUE: the client microphone stream (client to host), as Rubylight and Apollo take it.
// docs/microphone.md in RamazanKara/Rubylight. Off unless the client asks for it with
// LiClueMicSetRequested(true) before LiStartConnection(); then it is set up only when the host
// offers it (ClueMicWire.h). A host that does not offer it, or a client that does not ask, sees no
// change at all: no extra RTSP request, SDP attribute, socket or thread.
//
// Threads: LiClueMicSetRequested() before the connection starts; LiClueMicStart() and
// LiClueMicSendOpus() from the client's microphone thread.
// LiClueMicStop() and LiStopConnection() may run while the microphone thread sends: a lock makes
// the stop wait for at most the packet in flight, and any send after it returns an error.
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Whether the next connection should set up the microphone stream if the host offers it.
void LiClueMicSetRequested(bool requested);

// After the connection started: the host offered the stream and the ANNOUNCE enabled it.
bool LiClueMicNegotiated(void);

// Opens the microphone socket and cipher. Returns 0, or a negative value when the stream was not
// negotiated or the socket could not be opened.
int LiClueMicStart(void);

// Encrypts and sends one Opus packet (mono, 48 kHz). Allocates nothing; the socket never blocks.
// Returns 0, or a negative value when the packet was not sent.
int LiClueMicSendOpus(const unsigned char* opus, int length);

// Closes the socket and cipher. Safe to call when not started.
void LiClueMicStop(void);

// Internal to moonlight-common-c: the connection's hooks, in the order they run.
// LiStartConnection(): forget the last connection's negotiation (the request is kept).
void ClueMicReset(void);
// RTSP DESCRIBE answer: whether the host offers the stream.
void ClueMicOnDescribe(const char* sdp, unsigned int encryptionSupported);
// Whether to send SETUP streamid=mic (asked for, offered, and a Sunshine-family host).
bool ClueMicWantsSetup(void);
// The SETUP answer: its status, the port from Transport (0 when missing) and the
// X-RL-Mic-Framing header (NULL when missing). Anything but 200 with a port leaves the
// microphone off; the rest of the stream goes on either way.
void ClueMicOnSetup(int statusCode, unsigned short port, const char* framingHeader);
// ANNOUNCE: whether to set the microphone bit in x-ss-general.encryptionEnabled.
bool ClueMicEnabledInAnnounce(void);
// ANNOUNCE: whether to add x-rl-mic.framing:1 (single PKCS#7 framing).
bool ClueMicSinglePkcs7(void);

#ifdef __cplusplus
}
#endif
