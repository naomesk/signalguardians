/* ==========================================================================
 * PriorityLink - logger.c (module M7)
 * ========================================================================== */
#include "logger.h"

#include <string.h>

#include "config.h"
#include "msg.h"

typedef struct
{
    QueueHandle_t xQueue;
    TaskHandle_t xTask;
    FILE *out;
    const MsgQueues_t *queues;
    LogCaptureFn capture;
    volatile BaseType_t stopRequested;
    volatile BaseType_t json;
    uint32_t dropped;
    uint32_t counts[EV_COUNT];
} LoggerState_t;

static LoggerState_t s_log;

static void prvLoggerTask(void *arg);

static const char *prvEventName(LogEvent_t ev)
{
    switch (ev)
    {
        case EV_SENT:            return "SENT";
        case EV_RECEIVED:        return "RECEIVED";
        case EV_DELIVERED:       return "DELIVERED";
        case EV_RETRY_SCHEDULED: return "RETRY_SCHED";
        case EV_RETRIED:         return "RETRIED";
        case EV_FAILED:          return "FAILED";
        case EV_CHECKSUM_BAD:    return "CHECKSUM_BAD";
        case EV_CMD:             return "CMD";
        default:                 return "UNKNOWN";
    }
}

/* JSON event names (same set, per the team's log format). */
static const char *prvEventJson(LogEvent_t ev)
{
    switch (ev)
    {
        case EV_SENT:            return "SENT";
        case EV_RECEIVED:        return "RECEIVED";
        case EV_DELIVERED:       return "DELIVERED";
        case EV_RETRY_SCHEDULED: return "RETRY_SCHEDULED";
        case EV_RETRIED:         return "RETRIED";
        case EV_FAILED:          return "FAILED";
        case EV_CHECKSUM_BAD:    return "CHECKSUM_BAD";
        case EV_CMD:             return "CMD";
        default:                 return "UNKNOWN";
    }
}

BaseType_t Logger_Start(const MsgQueues_t *queues, FILE *out)
{
    memset(&s_log, 0, sizeof(s_log));
    s_log.out = (out != NULL) ? out : stdout;
    s_log.queues = queues;

    s_log.xQueue = xQueueCreate(LOG_RING_CAPACITY, sizeof(LogEntry_t));
    if (s_log.xQueue == NULL)
        return pdFAIL;

    if (xTaskCreate(prvLoggerTask, "logger", 4096, NULL,
                    1 /* lowest task priority */, &s_log.xTask) != pdPASS)
        return pdFAIL;

    return pdPASS;
}

void Logger_RequestStop(void)
{
    s_log.stopRequested = pdTRUE;
}

TaskHandle_t Logger_Handle(void)
{
    return s_log.xTask;
}

void Log_SetJson(int json)
{
    s_log.json = json ? pdTRUE : pdFALSE;
}

void Log_SetCapture(LogCaptureFn fn)
{
    s_log.capture = fn;
}

uint32_t Log_EventCount(LogEvent_t ev)
{
    return (ev >= 0 && ev < EV_COUNT) ? s_log.counts[ev] : 0u;
}

uint32_t Log_DroppedCount(void)
{
    return s_log.dropped;
}

void Log_Event(LogEvent_t ev, const Message_t *msg)
{
    LogEntry_t e;

    memset(&e, 0, sizeof(e));
    e.tick = xTaskGetTickCount();
    e.ev = ev;
    e.typeCode = (msg != NULL) ? MsgType_Code(msg->type) : '?';
    e.id = (msg != NULL) ? msg->id : MSG_ID_INVALID;
    e.retries = (msg != NULL) ? msg->retries : 0u;
    e.plen = (msg != NULL) ? msg->length : 0u;
    if (e.plen > 0u)
        memcpy(e.payload, msg->payload, e.plen);
    Queues_GetDepths(s_log.queues, &e.qE, &e.qS, &e.qN);

    taskENTER_CRITICAL();
    s_log.counts[ev]++;
    taskEXIT_CRITICAL();

    /* Non-blocking: a full log queue must never stall a sender. */
    if (xQueueSend(s_log.xQueue, &e, 0) != pdPASS)
    {
        taskENTER_CRITICAL();
        s_log.dropped++;
        taskEXIT_CRITICAL();
    }
}

void Log_Cmd(uint32_t tick)
{
    LogEntry_t e;

    memset(&e, 0, sizeof(e));
    e.tick = tick;
    e.ev = EV_CMD;
    e.typeCode = '?';
    e.id = MSG_ID_INVALID;
    Queues_GetDepths(s_log.queues, &e.qE, &e.qS, &e.qN);

    taskENTER_CRITICAL();
    s_log.counts[EV_CMD]++;
    taskEXIT_CRITICAL();

    (void)xQueueSend(s_log.xQueue, &e, 0);
}

static void prvWriteEntry(const LogEntry_t *e)
{
    if (s_log.json)
    {
        /* Payload hex ("px"): sealed bytes on SENT/RETRIED, plaintext on
         * DELIVERED — shows the XOR protection in flight. */
        char px[MSG_PAYLOAD_MAX * 2 + 1];
        size_t i;

        px[0] = '\0';
        for (i = 0; i < e->plen; i++)
            (void)snprintf(&px[i * 2], 3u, "%02x", e->payload[i]);

        fprintf(s_log.out,
                "{\"t\":%lu,\"type\":\"%c\",\"ev\":\"%s\",\"id\":%lu,\"r\":%lu,"
                "\"qE\":%lu,\"qS\":%lu,\"qN\":%lu,"
                "\"plen\":%lu,\"px\":\"%s\"}\n",
                (unsigned long)e->tick, e->typeCode,
                prvEventJson(e->ev), (unsigned long)e->id,
                (unsigned long)e->retries, (unsigned long)e->qE,
                (unsigned long)e->qS, (unsigned long)e->qN,
                (unsigned long)e->plen, px);
    }
    else
    {
        fprintf(s_log.out,
                "[%6lu] [%c] [%-11s] id=%-7lu retries=%lu qE=%lu qS=%lu qN=%lu\n",
                (unsigned long)e->tick, e->typeCode,
                prvEventName(e->ev), (unsigned long)e->id,
                (unsigned long)e->retries, (unsigned long)e->qE,
                (unsigned long)e->qS, (unsigned long)e->qN);
    }
}

static void prvLoggerTask(void *arg)
{
    LogEntry_t e;

    (void)arg;

    for (;;)
    {
        if (xQueueReceive(s_log.xQueue, &e, pdMS_TO_TICKS(20)) == pdPASS)
        {
            prvWriteEntry(&e);
            if (s_log.capture != NULL)
                s_log.capture(&e);
        }
        else if (s_log.stopRequested != pdTRUE)
        {
            /* Idle for 20 ms: push buffered lines out, so a live viewer
             * tailing the log file sees events while the run goes on.
             * Done only when idle, never per line, so it costs nothing
             * under load. */
            fflush(s_log.out);
        }
        else
        {
            /* Drain everything still queued, then exit. */
            while (xQueueReceive(s_log.xQueue, &e, 0) == pdPASS)
            {
                prvWriteEntry(&e);
                if (s_log.capture != NULL)
                    s_log.capture(&e);
            }
            fflush(s_log.out);
            vTaskDelete(NULL);
        }
    }
}
