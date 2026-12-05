/* ==========================================================================
 * PriorityLink - msg.c (module M1)
 * ==========================================================================
 * Message types and creation, from Duy's message module (duy-message
 * branch). On the shared Message_t the payload length is filled here,
 * before encryption (team agreement #2).
 * ========================================================================== */
#define _POSIX_C_SOURCE 200809L /* clock_gettime / CLOCK_MONOTONIC */

#include "msg.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* This module must stay OS-free: it also builds in the PC unit test
 * (test/test_security.c) with no FreeRTOS available. */

const char *MsgType_Name(MsgType_t type)
{
    switch (type)
    {
        case MSG_NORMAL:    return "NORMAL";
        case MSG_SYSTEM:    return "SYSTEM";
        case MSG_EMERGENCY: return "EMERGENCY";
        default:            return "UNKNOWN";
    }
}

char MsgType_Code(MsgType_t type)
{
    switch (type)
    {
        case MSG_NORMAL:    return 'N';
        case MSG_SYSTEM:    return 'S';
        case MSG_EMERGENCY: return 'E';
        default:            return '?';
    }
}

/* Numeric priority of a message type, 0 = invalid type. */
int MsgType_Priority(MsgType_t type)
{
    switch (type)
    {
        case MSG_NORMAL:    return 1;
        case MSG_SYSTEM:    return 2;
        case MSG_EMERGENCY: return 3;
        default:            return 0;
    }
}

/* Shared by Msg_Create and Msg_CreateWithId. */
static MsgCreateResult_t prvCreate(uint32_t id, MsgType_t type,
                                   const char *payload, Message_t *out)
{
    size_t length;

    if (payload == NULL || out == NULL || MsgType_Priority(type) == 0)
        return MSG_INVALID_ARGUMENT;

    length = strlen(payload);
    if (length > MSG_PAYLOAD_MAX)
        return MSG_PAYLOAD_TOO_LONG;

    memset(out, 0, sizeof(*out));
    out->id = id;
    out->type = type;

    /* Agreement #2: length is recorded BEFORE encryption, because sealed
     * bytes may contain 0x00 (strlen would then be meaningless). */
    out->length = (uint16_t)length;
    memcpy(out->payload, payload, length);
    return MSG_CREATED;
}

MsgCreateResult_t Msg_Create(MsgCreator_t *creator, MsgType_t type,
                             const char *payload, Message_t *out)
{
    if (creator == NULL || creator->nextId == MSG_ID_INVALID)
        return MSG_INVALID_ARGUMENT;

    {
        MsgCreateResult_t r = prvCreate(creator->nextId, type, payload, out);
        if (r == MSG_CREATED)
            creator->nextId++;
        return r;
    }
}

MsgCreateResult_t Msg_CreateWithId(uint32_t id, MsgType_t type,
                                   const char *payload, Message_t *out)
{
    if (id == MSG_ID_INVALID)
        return MSG_INVALID_ARGUMENT;
    return prvCreate(id, type, payload, out);
}

uint32_t Msg_FailClass(uint32_t id)
{
    return (id * 61u) % 100u;
}

#ifdef _WIN32
/* Windows: monotonic high-resolution counter. */
#include <windows.h>

uint32_t Now_Ms(void)
{
    static LARGE_INTEGER freq = { { 0 } };
    LARGE_INTEGER now, elapsed;
    static LARGE_INTEGER start;

    if (freq.QuadPart == 0)
    {
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&start);
    }
    QueryPerformanceCounter(&now);
    elapsed.QuadPart = now.QuadPart - start.QuadPart;
    return (uint32_t)(elapsed.QuadPart * INT64_C(1000) / freq.QuadPart);
}
#else
/* POSIX: CLOCK_MONOTONIC. */
uint32_t Now_Ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0u;

    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}
#endif /* _WIN32 */
