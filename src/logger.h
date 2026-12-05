/* ==========================================================================
 * PriorityLink - logger.h (module M7: structured, timestamped log)
 * ==========================================================================
 * Every task reports events through a FreeRTOS log queue; one low-priority
 * logger task serialises them to text or JSON, one line per event, with
 * the tick timestamp and the three queue depths at the time of the event.
 *
 * Log line format (text mode):
 *   [tick] [TYPE] [EVENT] id=<id> retries=<n> qE=<n> qS=<n> qN=<n>
 * JSON mode (one object per line, for external tools):
 *   {"t":1042,"type":"E","ev":"RECEIVED","id":57,"r":0,"qE":0,"qS":1,"qN":14}
 * ========================================================================== */
#ifndef PL_LOGGER_H
#define PL_LOGGER_H

#include <stdio.h>

#include <FreeRTOS.h>

#include "queues.h"

typedef enum
{
    EV_SENT = 0,
    EV_RECEIVED,
    EV_DELIVERED,
    EV_RETRY_SCHEDULED,
    EV_RETRIED,
    EV_FAILED,
    EV_CHECKSUM_BAD,
    EV_CMD,
    EV_COUNT
} LogEvent_t;

/* One log record as queued between tasks. The payload bytes are carried
 * as they were AT THE TIME OF THE EVENT: sealed (encrypted) for EV_SENT /
 * EV_RETRIED, decrypted for EV_DELIVERED — JSON mode exports them as hex
 * ("px") so external tools can check the XOR protection in flight and the
 * restored plaintext at delivery. */
typedef struct
{
    uint32_t tick;
    char typeCode;          /* 'N', 'S', 'E', or '?' for command events */
    LogEvent_t ev;
    uint32_t id;
    uint32_t retries;
    UBaseType_t qE, qS, qN;
    uint16_t plen;
    uint8_t payload[MSG_PAYLOAD_MAX];
} LogEntry_t;

/* Optional observer: called by the logger task for every written entry
 * (used by main.c to compute the demo summary). */
typedef void (*LogCaptureFn)(const LogEntry_t *entry);

/* Create the log queue, set the output stream (NULL = stdout) and start
 * the logger task. Call before any Log_Event(). */
BaseType_t Logger_Start(const MsgQueues_t *queues, FILE *out);

/* Ask the logger task to finish: it drains the queue, then deletes itself.
 * Use eTaskState(Logger_Handle()) == eDeleted to know when it is done. */
void Logger_RequestStop(void);
TaskHandle_t Logger_Handle(void);

/* Thread-safe event report. Non-blocking: if the log queue is full the
 * entry is dropped and counted (never blocks a sender). */
void Log_Event(LogEvent_t ev, const Message_t *msg);

/* Command events carry no message. */
void Log_Cmd(uint32_t tick);

void Log_SetJson(int json);
void Log_SetCapture(LogCaptureFn fn);

/* Number of times each event was logged (read after Logger_RequestStop
 * drain, or accept slight raciness while running). */
uint32_t Log_EventCount(LogEvent_t ev);
uint32_t Log_DroppedCount(void);

#endif /* PL_LOGGER_H */
