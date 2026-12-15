// CLUE: microphone stream negotiation and framing without connection state (see ClueMicWire.h).
#include "ClueMicWire.h"

#include <stddef.h>
#include <string.h>

bool ClueMicHostOffers(const char* sdp, uint32_t encryptionSupported) {
    const char* p;
    size_t length = strlen(CLUE_MIC_SDP_RTPMAP);

    if (sdp == NULL || !(encryptionSupported & CLUE_MIC_SS_ENC_MICROPHONE)) {
        return false;
    }
    for (p = sdp; (p = strstr(p, CLUE_MIC_SDP_RTPMAP)) != NULL; p += length) {
        if (p == sdp || p[-1] == '\n') {
            return true;
        }
    }
    return false;
}

bool ClueMicOffersSinglePkcs7(const char* headerValue) {
    const char* p = headerValue;

    if (p == NULL) {
        return false;
    }
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '0' + CLUE_MIC_FRAMING_SINGLE_PKCS7) {
        return false;
    }
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return *p == '\0';
}

static void putLe16(uint8_t* out, uint16_t v) {
    out[0] = (uint8_t)v;
    out[1] = (uint8_t)(v >> 8);
}

static void putLe32(uint8_t* out, uint32_t v) {
    out[0] = (uint8_t)v;
    out[1] = (uint8_t)(v >> 8);
    out[2] = (uint8_t)(v >> 16);
    out[3] = (uint8_t)(v >> 24);
}

void ClueMicWriteHeader(uint8_t* out, uint16_t sequence, uint32_t timestampMs) {
    out[0] = 0;
    out[1] = CLUE_MIC_PACKET_TYPE_OPUS;
    putLe16(&out[2], sequence);
    putLe32(&out[4], timestampMs);
    putLe32(&out[8], CLUE_MIC_MAGIC);
}

void ClueMicIv(uint8_t iv[16], uint32_t riKeyId, uint16_t sequence) {
    uint32_t sum = riKeyId + sequence;

    memset(iv, 0, 16);
    iv[0] = (uint8_t)(sum >> 24);
    iv[1] = (uint8_t)(sum >> 16);
    iv[2] = (uint8_t)(sum >> 8);
    iv[3] = (uint8_t)sum;
}

int ClueMicPadToBlock(uint8_t* buf, int length) {
    int pad = (16 - length % 16) % 16;

    memset(&buf[length], pad, (size_t)pad);
    return length + pad;
}
