/* ==========================================================================
 * PriorityLink - senders.h (module M4: sender tasks)
 * ========================================================================== */
#ifndef PL_SENDERS_H
#define PL_SENDERS_H

#include <FreeRTOS.h>
#include <stdint.h>

#include "queues.h"

/* Configuration for one sender task. */
typedef struct
{
    const MsgQueues_t *queues;
    MsgType_t type;
    uint32_t firstId;
    uint32_t count;        /* number of messages to send, then self-delete */
    uint32_t intervalMs;   /* delay between messages (0 = as fast as possible) */
    const char *payloadFmt;/* printf format, takes one uint32 (seq number) */
} SenderCfg_t;

/* Task body. arg must be a SenderCfg_t* that outlives the task
 * (e.g. a static array). The task deletes itself after `count` messages. */
void Sender_Task(void *arg);

/* Helper used by Sender_Task and by the demo command: build a message,
 * fill length BEFORE encryption (team agreement #2), seal it, log SENT,
 * then enqueue (retrying while the lane is full: delayed, never dropped). */
void Sender_SendOne(const MsgQueues_t *queues, uint32_t id, MsgType_t type,
                    const char *payload);

#endif /* PL_SENDERS_H */
