/* ==========================================================================
 * PriorityLink - msg.h (PLACEHOLDER for M1)
 * ==========================================================================
 * WARNING: This file is a MINIMAL Message_t definition written only so the
 * security module (M3) can be developed and tested before integration.
 * When M1 (queue/skeleton, Woudneh) delivers the real msg.h, REPLACE THIS
 * FILE with that version and keep the fields it defines.
 *
 * Required by security.c: id, type, length, payload, checksum.
 * Fields NOT covered by the checksum (per spec): retries, timestamp.
 * ========================================================================== */
#ifndef MSG_H
#define MSG_H

#include <stdint.h>
#include <stddef.h>

#include "config.h"

/* The three message types, by urgency. */
typedef enum
{
    MSG_TYPE_NORMAL = 0,    /* routine telemetry, low priority      */
    MSG_TYPE_SYSTEM = 1,    /* subsystem status/health, medium prio */
    MSG_TYPE_EMERGENCY = 2  /* fault alarm / abort, high priority   */
} Msg_Type_t;

/* Message structure exchanged between tasks. */
typedef struct
{
    uint32_t    id;                     /* unique message id              */
    Msg_Type_t  type;                   /* NORMAL / SYSTEM / EMERGENCY    */
    uint16_t    length;                 /* encrypted payload length       */
    uint8_t     payload[MSG_PAYLOAD_MAX];/* payload (XOR-encrypted in flight) */
    uint8_t     retries;                /* retry counter (not checksummed)*/
    uint32_t    timestamp;              /* ms tick when sent (not checksummed) */
    uint32_t    checksum;               /* set by Sec_Seal, checked by Sec_Open */
} Message_t;

#endif /* MSG_H */
