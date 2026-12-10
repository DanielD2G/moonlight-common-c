// CLUE: Rubylight protocol extensions without connection state (see RubylightExt.h).
#include "RubylightExt.h"

#include <stddef.h>
#include <string.h>

#define RL_CONTROL_ATTRIBUTE "a=x-rl-control:"

static int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void addId(RL_CONTROL_LIST* list, uint16_t id) {
    if (RlControlListHas(list, id) || list->count >= RL_MAX_CONTROL_IDS) {
        return;
    }
    list->ids[list->count++] = id;
}

// Parses the comma-separated ids of one attribute line, up to its end
static void parseIds(const char* p, RL_CONTROL_LIST* list) {
    for (;;) {
        unsigned long value = 0;
        int digits = 0;
        bool valid = true;
        bool trailing = false;

        while (*p == ' ' || *p == '\t') p++;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
        while (*p != '\0' && *p != ',' && *p != '\r' && *p != '\n') {
            int d = hexDigit(*p);
            if (d < 0) {
                // Trailing blanks are fine; anything else spoils this token
                if (*p == ' ' || *p == '\t') trailing = true;
                else valid = false;
            }
            else if (trailing) {
                valid = false; // a digit after a blank: "0x55 30"
            }
            else if (digits < 5) {
                value = value * 16 + (unsigned long)d;
                digits++;
            }
            else {
                valid = false;
            }
            p++;
        }
        if (valid && digits > 0 && value <= 0xFFFF) {
            addId(list, (uint16_t)value);
        }
        if (*p != ',') {
            return;
        }
        p++;
    }
}

void RlParseControlList(const char* sdp, RL_CONTROL_LIST* list) {
    const char* p = sdp;
    size_t attributeLength = strlen(RL_CONTROL_ATTRIBUTE);

    list->count = 0;
    if (sdp == NULL) {
        return;
    }
    while ((p = strstr(p, RL_CONTROL_ATTRIBUTE)) != NULL) {
        // Only at the start of a line
        if (p == sdp || p[-1] == '\n') {
            parseIds(p + attributeLength, list);
        }
        p += attributeLength;
    }
}

bool RlControlListHas(const RL_CONTROL_LIST* list, uint16_t id) {
    for (int i = 0; i < list->count; i++) {
        if (list->ids[i] == id) {
            return true;
        }
    }
    return false;
}
