/* ==========================================================================
 * PriorityLink - queues.h (module M2: priority message queues)
 * ==========================================================================
 * One FreeRTOS queue per priority level (Emergency > System > Normal),
 * behind a single thread-safe interface. This is the ONLY place where
 * message ordering is decided.
 *
 * How strict priority delivery works:
 *   - Every send notifies the receiver task (direct task notification).
 *   - The receiver drains the queues in strict Emergency > System > Normal
 *     order before blocking again.
 *   - We deliberately do NOT use a queue set here: xQueueSelectFromSet()
 *     returns *a* ready member, not the highest-priority one, so it cannot
 *     guarantee that an Emergency message is always taken first when
 *     System/Normal messages are also queued.
 * ========================================================================== */
#ifndef PL_QUEUES_H
#define PL_QUEUES_H

#include <FreeRTOS.h>
#include <task.h>
#include <queue.h>

#include "msg.h"

typedef struct
{
    QueueHandle_t lane[MSG_TYPE_COUNT]; /* indexed by MsgType_t            */
    QueueHandle_t fifo;                 /* baseline: one shared FIFO       */
    BaseType_t baseline;                /* pdTRUE = use the shared FIFO    */
    TaskHandle_t notifier;              /* receiver task to wake on send   */
} MsgQueues_t;

/* Create the three queues. Returns pdPASS or pdFAIL. */
BaseType_t Queues_Create(MsgQueues_t *q);

/* Baseline mode (for measurement only): every message, whatever its
 * type, goes into ONE shared FIFO of the same total capacity
 * (3 x QUEUE_LANE_CAPACITY). This is what a naive design would do, and
 * it is the reference the priority lanes are compared against
 * (`make compare`). Must be called before the scheduler starts. */
void Queues_SetBaseline(MsgQueues_t *q, BaseType_t on);

/* Register the task woken on every successful send (the receiver). */
void Queues_SetNotifier(MsgQueues_t *q, TaskHandle_t notifier);

/* Enqueue a copy of *msg into the lane for msg->type and wake the notifier.
 * Non-blocking when timeout == 0. Returns pdPASS, or pdFAIL when the lane
 * is full / arguments are bad. Messages are never silently dropped. */
BaseType_t Queues_Send(const MsgQueues_t *q, const Message_t *msg, TickType_t timeout);

/* Receive the highest-priority queued message into *out. Blocks up to
 * `timeout` while every queue is empty; a send on ANY lane ends the wait
 * at once for the registered notifier task. Returns pdPASS or pdFAIL. */
BaseType_t Queues_ReceiveHighest(const MsgQueues_t *q, Message_t *out, TickType_t timeout);

/* Depth of one lane. */
UBaseType_t Queues_Depth(const MsgQueues_t *q, MsgType_t type);

/* Depth of each lane in one call (for the logger).
 * In baseline mode qE = qS = 0 and qN is the shared FIFO depth. */
void Queues_GetDepths(const MsgQueues_t *q, UBaseType_t *qE, UBaseType_t *qS, UBaseType_t *qN);

/* Total number of messages currently queued, all lanes. */
UBaseType_t Queues_TotalDepth(const MsgQueues_t *q);

#endif /* PL_QUEUES_H */
