/* ==========================================================================
 * PriorityLink - queues.c (module M2)
 * ==========================================================================
 * Priority queues, from Woudneh's queue design (duy-message branch):
 * one FreeRTOS queue per lane, and the receiver always dequeues the
 * highest-priority non-empty lane, picked from a snapshot of the three
 * depths taken inside a critical section.
 * Every send also wakes the receiver with a direct task notification;
 * when all lanes are empty the receiver sleeps on that notification, so
 * a message on ANY lane wakes it at once. A queue set is deliberately not used:
 * xQueueSelectFromSet() returns *a* ready member, not the
 * highest-priority one.
 *
 * Baseline mode (Queues_SetBaseline): one shared FIFO for all types, used
 * only to measure what the priority lanes buy us (`make compare`).
 * ========================================================================== */
#include "queues.h"

#include <stdbool.h>
#include <string.h>

/* Strict priority order: Emergency first, Normal last. */
static bool prvSelectNextType(const UBaseType_t *waiting, MsgType_t *next)
{
    int t;

    for (t = MSG_TYPE_COUNT - 1; t >= 0; t--)
    {
        if (waiting[t] > 0u)
        {
            *next = (MsgType_t)t;
            return true;
        }
    }
    return false;
}

BaseType_t Queues_Create(MsgQueues_t *q)
{
    int t;

    if (q == NULL)
        return pdFAIL;

    memset(q, 0, sizeof(*q));
    for (t = 0; t < MSG_TYPE_COUNT; t++)
    {
        q->lane[t] = xQueueCreate(QUEUE_LANE_CAPACITY, sizeof(Message_t));
        if (q->lane[t] == NULL)
        {
            /* Free the lanes that were created. */
            while (t-- > 0)
                vQueueDelete(q->lane[t]);
            memset(q, 0, sizeof(*q));
            return pdFAIL;
        }
    }
    q->fifo = xQueueCreate(QUEUE_LANE_CAPACITY * MSG_TYPE_COUNT, sizeof(Message_t));
    if (q->fifo == NULL)
    {
        for (t = 0; t < MSG_TYPE_COUNT; t++)
            vQueueDelete(q->lane[t]);
        memset(q, 0, sizeof(*q));
        return pdFAIL;
    }
    q->baseline = pdFALSE;
    q->notifier = NULL;
    return pdPASS;
}

void Queues_SetBaseline(MsgQueues_t *q, BaseType_t on)
{
    if (q != NULL)
        q->baseline = on ? pdTRUE : pdFALSE;
}

/* The queue a message of this type goes into. */
static QueueHandle_t prvLaneFor(const MsgQueues_t *q, MsgType_t type)
{
    return q->baseline ? q->fifo : q->lane[type];
}

void Queues_SetNotifier(MsgQueues_t *q, TaskHandle_t notifier)
{
    if (q != NULL)
        q->notifier = notifier;
}

BaseType_t Queues_Send(const MsgQueues_t *q, const Message_t *msg, TickType_t timeout)
{
    BaseType_t ok;

    if (q == NULL || msg == NULL || msg->type >= MSG_TYPE_COUNT)
        return pdFAIL;

    ok = xQueueSend(prvLaneFor(q, msg->type), msg, timeout);

    /* Notify AFTER the item is visible in the queue. The receiver drains
     * every queue in priority order each time it is woken, so a missed
     * wake-up cannot reorder anything - it can only add latency. */
    if (ok == pdPASS && q->notifier != NULL)
        (void)xTaskNotifyGive(q->notifier);

    return ok;
}

BaseType_t Queues_ReceiveHighest(const MsgQueues_t *q, Message_t *out, TickType_t timeout)
{
    TimeOut_t start;
    TickType_t left = timeout;

    if (q == NULL || out == NULL)
        return pdFAIL;

    /* Baseline: plain FIFO, arrival order only. */
    if (q->baseline)
        return xQueueReceive(q->fifo, out, timeout);

    vTaskSetTimeOutState(&start);

    for (;;)
    {
        MsgType_t next;
        BaseType_t ok = pdFAIL;

        /* Snapshot the three lane depths in a critical section, then
         * dequeue from the lane the selector picked. Single-core: no
         * producer can run between the snapshot and the dequeue, so
         * strict priority is preserved. */
        taskENTER_CRITICAL();
        {
            UBaseType_t waiting[MSG_TYPE_COUNT];
            int t;

            for (t = 0; t < MSG_TYPE_COUNT; t++)
                waiting[t] = uxQueueMessagesWaiting(q->lane[t]);

            if (prvSelectNextType(waiting, &next))
                ok = xQueueReceive(q->lane[next], out, 0);
        }
        taskEXIT_CRITICAL();

        if (ok == pdPASS)
            return pdPASS;

        /* Everything empty: wait for the next send, on ANY lane, or the
         * timeout. Blocking on one lane (e.g. Normal) would leave an
         * Emergency sent meanwhile waiting until the timeout expires
         * (found by test_queue: 480 ms instead of 0). Every send notifies
         * q->notifier, so the registered receiver sleeps on its task
         * notification; any other caller re-checks once per tick. */
        if (timeout == 0 || xTaskCheckForTimeOut(&start, &left) != pdFALSE)
            return pdFAIL;

        if (q->notifier != NULL && q->notifier == xTaskGetCurrentTaskHandle())
            (void)ulTaskNotifyTake(pdTRUE, left);
        else
            vTaskDelay(1);
    }
}

UBaseType_t Queues_Depth(const MsgQueues_t *q, MsgType_t type)
{
    if (q == NULL || type >= MSG_TYPE_COUNT)
        return 0u;
    if (q->baseline)
        return (type == MSG_NORMAL) ? uxQueueMessagesWaiting(q->fifo) : 0u;
    return uxQueueMessagesWaiting(q->lane[type]);
}

void Queues_GetDepths(const MsgQueues_t *q, UBaseType_t *qE, UBaseType_t *qS, UBaseType_t *qN)
{
    UBaseType_t e = 0u, s = 0u, n = 0u;

    if (q != NULL && q->baseline)
    {
        n = uxQueueMessagesWaiting(q->fifo);
    }
    else if (q != NULL)
    {
        e = uxQueueMessagesWaiting(q->lane[MSG_EMERGENCY]);
        s = uxQueueMessagesWaiting(q->lane[MSG_SYSTEM]);
        n = uxQueueMessagesWaiting(q->lane[MSG_NORMAL]);
    }

    if (qE != NULL) *qE = e;
    if (qS != NULL) *qS = s;
    if (qN != NULL) *qN = n;
}

UBaseType_t Queues_TotalDepth(const MsgQueues_t *q)
{
    UBaseType_t e, s, n;

    Queues_GetDepths(q, &e, &s, &n);
    return (UBaseType_t)(e + s + n);
}
