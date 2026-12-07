/* ==========================================================================
 * PriorityLink - receiver.c (module M5)
 * ==========================================================================
 * Pipeline per message:
 *   queue -> checksum verify (Sec_Open) -> simulated processing ->
 *   delivery (may fail -> retry task) -> log event.
 * ========================================================================== */
#include "receiver.h"

#include <stdbool.h>
#include <string.h>

#include "config.h"
#include "logger.h"
#include "msg.h"
#include "retry.h"
#include "security.h"

static const MsgQueues_t *s_queues;
static TaskHandle_t s_task;
static ReceiverStats_t s_stats;
static uint32_t s_failPercent = RECEIVER_FAIL_PERCENT_DEFAULT;
static volatile bool s_busy;

static void prvReceiverTask(void *arg);

BaseType_t Receiver_Start(const MsgQueues_t *q)
{
    s_queues = q;
    memset(&s_stats, 0, sizeof(s_stats));
    s_busy = false;

    /* Highest priority: delivery of critical messages must preempt
     * everything else (Emergency sender runs at the same level). */
    if (xTaskCreate(prvReceiverTask, "receiver", 4096, NULL, 5, &s_task) != pdPASS)
        return pdFAIL;

    /* Every successful send wakes the receiver directly (see queues.h). */
    Queues_SetNotifier((MsgQueues_t *)q, s_task);
    return pdPASS;
}

void Receiver_SetFailurePercent(uint32_t percent)
{
    s_failPercent = (percent > 100u) ? 100u : percent;
}

uint32_t Receiver_GetFailurePercent(void)
{
    return s_failPercent;
}

void Receiver_GetStats(ReceiverStats_t *stats)
{
    if (stats != NULL)
    {
        taskENTER_CRITICAL();
        *stats = s_stats;
        taskEXIT_CRITICAL();
    }
}

bool Receiver_Busy(void)
{
    return s_busy;
}

static void prvReceiverTask(void *arg)
{
    Message_t m;

    (void)arg;

    for (;;)
    {
        /* Wake on any send notification, then drain in priority order. */
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));

        while (Queues_ReceiveHighest(s_queues, &m, 0) == pdPASS)
        {
            SecStatus_t st;

            s_busy = true;
            Log_Event(EV_RECEIVED, &m);

            taskENTER_CRITICAL();
            s_stats.received++;
            taskEXIT_CRITICAL();

            st = Sec_Open(&m);
            if (st == SEC_BAD_CHECKSUM)
            {
                /* Never decrypt or use data we cannot trust. */
                Log_Event(EV_CHECKSUM_BAD, &m);
                taskENTER_CRITICAL();
                s_stats.badChecksum++;
                taskEXIT_CRITICAL();
                s_busy = false;
                continue;
            }

            /* Simulated work: with a Normal flood in progress, this delay
             * is what makes an Emergency message measurably jump the line. */
            vTaskDelay(pdMS_TO_TICKS(RECEIVER_PROCESS_DELAY_MS));

            if (Msg_FailClass(m.id) < s_failPercent)
            {
                taskENTER_CRITICAL();
                s_stats.deliveryFailed++;
                taskEXIT_CRITICAL();

                Log_Event(EV_RETRY_SCHEDULED, &m);
                (void)Retry_Report(&m);
            }
            else
            {
                Log_Event(EV_DELIVERED, &m);
                taskENTER_CRITICAL();
                s_stats.delivered++;
                taskEXIT_CRITICAL();
            }
            s_busy = false;
        }
    }
}
