#pragma once

#include <stdint.h>

#define SPAM_MAX_PACKET 31
#define SPAM_MODE_COUNT 20

typedef enum {
    ModeKindPair,
    ModeKindNearby,
    ModeKindFastPair,
    ModeKindEasySetup,
    ModeKindSwiftPair,
    ModeKindFindMy,
    ModeKindNameFlood,
    ModeKindSink,
} ModeKind;

typedef struct {
    const char* name;
    ModeKind kind;
    uint8_t param;
} SpamMode;

/* Builds a legacy advertising packet (<=31 bytes). Returns length. */
uint8_t payload_build(uint8_t mode_index, uint8_t* out);

const char* payload_mode_name(uint8_t index);
uint8_t payload_mode_count(void);