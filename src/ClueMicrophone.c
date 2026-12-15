// CLUE: the client microphone stream (see ClueMicrophone.h and ClueMicWire.h).
#include "Limelight-internal.h"

static bool requested;
static bool offered;
static bool setUp;
static bool singlePkcs7;
static uint16_t micPort;

static SOCKET micSocket = INVALID_SOCKET;
static PPLT_CRYPTO_CONTEXT micCryptoCtx;
static LC_SOCKADDR micAddr;
static uint32_t riKeyId;
static uint16_t sequence;
static uint32_t packetsSent;

// Start, send and stop hold this lock, so LiStopConnection() can close the socket while the
// client's microphone thread is anywhere, even still sending: a send after the stop finds no
// socket and returns. A send holds it only to encrypt and hand one datagram to a non-blocking
// socket, so a stop waits for at most one packet. Statically initialized and kept for the life of
// the process, so it is outside the platform layer's count of live mutexes.
#if defined(LC_WINDOWS)
static SRWLOCK micLock = SRWLOCK_INIT;
#define MIC_LOCK() AcquireSRWLockExclusive(&micLock)
#define MIC_UNLOCK() ReleaseSRWLockExclusive(&micLock)
#elif defined(LC_POSIX)
static pthread_mutex_t micLock = PTHREAD_MUTEX_INITIALIZER;
#define MIC_LOCK() pthread_mutex_lock(&micLock)
#define MIC_UNLOCK() pthread_mutex_unlock(&micLock)
#else
// Consoles: Clue builds only Android; there the caller must not stop while sending
#define MIC_LOCK() ((void)0)
#define MIC_UNLOCK() ((void)0)
#endif

// Packet buffers, reused for every packet: the plaintext with room for the legacy inner padding,
// and the datagram with room for the cipher's PKCS#7 block.
static unsigned char plaintext[CLUE_MIC_MAX_OPUS_BYTES + 16];
static unsigned char datagram[CLUE_MIC_MAX_DATAGRAM + 16];

void LiClueMicSetRequested(bool value) {
    requested = value;
}

void ClueMicReset(void) {
    offered = false;
    setUp = false;
    singlePkcs7 = false;
    micPort = 0;
}

void ClueMicOnDescribe(const char* sdp, unsigned int encryptionSupported) {
    offered = ClueMicHostOffers(sdp, encryptionSupported);
    if (offered) {
        Limelog("Host offers the microphone stream%s\n", requested ? "" : " (not requested)");
    }
}

bool ClueMicWantsSetup(void) {
    // encryptionEnabled, and so the microphone bit, is only sent to Sunshine-family hosts
    return requested && offered && IS_SUNSHINE();
}

void ClueMicOnSetup(int statusCode, unsigned short port, const char* framingHeader) {
    if (statusCode != 200 || port == 0) {
        Limelog("Microphone SETUP failed (status %d, port %u); the microphone stays off\n",
                statusCode, port);
        setUp = false;
        return;
    }
    setUp = true;
    micPort = port;
    singlePkcs7 = ClueMicOffersSinglePkcs7(framingHeader);
    Limelog("Microphone port: %u (%s framing)\n", micPort, singlePkcs7 ? "single PKCS#7" : "legacy");
}

bool ClueMicEnabledInAnnounce(void) {
    return setUp;
}

bool ClueMicSinglePkcs7(void) {
    return setUp && singlePkcs7;
}

bool LiClueMicNegotiated(void) {
    return setUp;
}

static int startLocked(void) {
    if (!setUp) {
        return -1;
    }
    if (micSocket != INVALID_SOCKET) {
        return 0;
    }

    // Best effort on the air (no WMM AC_VO): input keeps the voice queue to itself.
    micSocket = bindUdpSocket(RemoteAddr.ss_family, &LocalAddr, AddrLen, 0, SOCK_QOS_TYPE_BEST_EFFORT);
    if (micSocket == INVALID_SOCKET) {
        Limelog("Microphone socket failed: %d\n", LastSocketFail());
        return -2;
    }
    micCryptoCtx = PltCreateCryptoContext();
    if (micCryptoCtx == NULL) {
        closeSocket(micSocket);
        micSocket = INVALID_SOCKET;
        return -3;
    }

    memcpy(&micAddr, &RemoteAddr, sizeof(micAddr));
    SET_PORT(&micAddr, micPort);

    // The launch's rikeyid is the first 4 bytes of the remote input IV, big-endian
    riKeyId = ((uint32_t)(uint8_t)StreamConfig.remoteInputAesIv[0] << 24) |
              ((uint32_t)(uint8_t)StreamConfig.remoteInputAesIv[1] << 16) |
              ((uint32_t)(uint8_t)StreamConfig.remoteInputAesIv[2] << 8) |
              (uint32_t)(uint8_t)StreamConfig.remoteInputAesIv[3];
    sequence = 0;
    packetsSent = 0;
    Limelog("Microphone stream started\n");
    return 0;
}

static int sendLocked(const unsigned char* opus, int length) {
    unsigned char iv[16];
    int plaintextLength;
    int cipherLength = 0;
    int flags = 0;

    if (micSocket == INVALID_SOCKET || opus == NULL || length <= 0 || length > CLUE_MIC_MAX_OPUS_BYTES) {
        return -1;
    }

    memcpy(plaintext, opus, length);
    plaintextLength = singlePkcs7 ? length : ClueMicPadToBlock(plaintext, length);

    ClueMicWriteHeader(datagram, sequence, (uint32_t)PltGetMillis());
    ClueMicIv(iv, riKeyId, sequence);
    if (!PltEncryptMessage(micCryptoCtx, ALGORITHM_AES_CBC, CIPHER_FLAG_RESET_IV | CIPHER_FLAG_FINISH,
                           (unsigned char*)StreamConfig.remoteInputAesKey, sizeof(StreamConfig.remoteInputAesKey),
                           iv, sizeof(iv),
                           NULL, 0,
                           plaintext, plaintextLength,
                           &datagram[CLUE_MIC_HEADER_BYTES], &cipherLength)) {
        return -2;
    }
    sequence++;

#ifdef MSG_DONTWAIT
    flags |= MSG_DONTWAIT;
#endif
    if (sendto(micSocket, (char*)datagram, CLUE_MIC_HEADER_BYTES + cipherLength, flags,
               (struct sockaddr*)&micAddr, AddrLen) < 0) {
        return -3;
    }
    packetsSent++;
    return 0;
}

static void stopLocked(void) {
    if (micSocket != INVALID_SOCKET) {
        closeSocket(micSocket);
        micSocket = INVALID_SOCKET;
        Limelog("Microphone stream stopped after %u packets\n", packetsSent);
    }
    if (micCryptoCtx != NULL) {
        PltDestroyCryptoContext(micCryptoCtx);
        micCryptoCtx = NULL;
    }
}

int LiClueMicStart(void) {
    int err;
    MIC_LOCK();
    err = startLocked();
    MIC_UNLOCK();
    return err;
}

int LiClueMicSendOpus(const unsigned char* opus, int length) {
    int err;

    MIC_LOCK();
    err = sendLocked(opus, length);
    MIC_UNLOCK();
    return err;
}

void LiClueMicStop(void) {
    MIC_LOCK();
    stopLocked();
    MIC_UNLOCK();
}
