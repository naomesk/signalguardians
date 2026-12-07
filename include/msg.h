/* ==========================================================================
 * PriorityLink - msg.h (module M1: message types and format)
 * ==========================================================================
 * The ONE canonical Message definition for the whole project (team
 * agreement #1: no second message definition may exist).
 *
 * Field rules (team agreement #2):
 *   - `length` is filled BEFORE encryption, because strlen() cannot be
 *     used on encrypted bytes (they may contain 0x00).
 *   - `retries` and `timestamp` are intentionally NOT covered by the
 *     checksum: the retry task and the logger may update them freely.
 * ========================================================================== */
#ifndef PL_MSG_H
#define PL_MSG_H

#include <stdint.h>

#include "config.h"

/* The three message types, by decreasing urgency. The numeric order
 * (0 < 1 < 2) doubles as the priority order used by the queue module. */
typedef enum
{
    MSG_NORMAL    = 0,   /* routine telemetry, low priority       */
    MSG_SYSTEM    = 1,   /* subsystem status/health, medium prio  */
    MSG_EMERGENCY = 2    /* fault alarm / abort, high priority    */
} MsgType_t;

/* Number of message types. */
#define MSG_TYPE_COUNT 3

/* Message structure exchanged between tasks. */
typedef struct
{
    uint32_t id;                         /* unique message id               */
    MsgType_t type;                      /* NORMAL / SYSTEM / EMERGENCY     */
    uint16_t length;                     /* payload length in bytes         */
    uint8_t payload[MSG_PAYLOAD_MAX];    /* payload (XOR-sealed in flight)  */
    uint8_t retries;                     /* retry counter (not checksummed) */
    uint32_t timestamp;                  /* send tick in ms (not checksummed) */
    uint32_t checksum;                   /* set by Sec_Seal, checked by Sec_Open */
} Message_t;

/* Human-readable name: "NORMAL", "SYSTEM", "EMERGENCY". */
const char *MsgType_Name(MsgType_t type);

/* One-letter code used in log lines: 'N', 'S', 'E'. */
char MsgType_Code(MsgType_t type);

/* Scheduling priority of a message type (higher = more urgent, 0 = bad
 * type), from Duy's message module. */
int MsgType_Priority(MsgType_t type);

/* ---- Message creation (from Duy's message module) ---- */

typedef enum
{
    MSG_CREATED = 0,
    MSG_INVALID_ARGUMENT,
    MSG_PAYLOAD_TOO_LONG,
    MSG_IDS_EXHAUSTED
} MsgCreateResult_t;

/* Auto-increment id source: initialize to the first id to hand out, and
 * serialize calls when shared across tasks. */
typedef struct
{
    uint32_t nextId;
} MsgCreator_t;

/* Create a message on the shared Message_t: the explicit `length` is
 * filled HERE, BEFORE encryption (agreement #2: strlen() is meaningless
 * on sealed bytes). */
MsgCreateResult_t Msg_Create(MsgCreator_t *creator, MsgType_t type,
                             const char *payload, Message_t *out);

/* Same, for commands whose id is fixed by the scenario (e.g. the
 * Emergency alarm with a well-known id). */
MsgCreateResult_t Msg_CreateWithId(uint32_t id, MsgType_t type,
                                   const char *payload, Message_t *out);

/* Deterministic failure-injection class of a message id, in [0,99].
 * (id * 61) % 100 is a bijection over any 100 consecutive ids, so a
 * failure rate of P% spreads the injected failures evenly across the
 * traffic instead of concentrating them on the first ids. Used by the
 * receiver, the monitor and the tests, so all three agree. */
uint32_t Msg_FailClass(uint32_t id);

/* Monotonic milliseconds since an arbitrary fixed point ("the tick").
 * 1 tick = 1 ms, matching the team's demo convention. */
uint32_t Now_Ms(void);

#endif /* PL_MSG_H */
