/* ==========================================================================
 * PriorityLink - retry.h (module M6: retry management and backoff)
 * ==========================================================================
 * The receiver reports a failed delivery once via Retry_Report(). The
 * retry task resends the message into its priority queue after a backoff:
 *
 *   retry 1 -> 10 ms, retry 2 -> 20 ms, retry 3 -> 40 ms
 *   Emergency messages are retried immediately (no backoff on attempt 1).
 *
 * After RETRY_MAX_RETRIES (3) failed deliveries the message is logged as
 * FAILED and dropped. When several retries are due at once, the most
 * critical class is served first.
 * ========================================================================== */
#ifndef PL_RETRY_H
#define PL_RETRY_H

#include <FreeRTOS.h>
#include <stdbool.h>

#include "queues.h"

/* Start the retry task. Returns pdPASS or pdFAIL. */
BaseType_t Retry_Start(const MsgQueues_t *q);

/* Report a delivery failure for *msg. The message is copied; the caller
 * keeps ownership. When the message already reached RETRY_MAX_RETRIES it
 * is marked SLOT_FAILED and the retry task logs EV_FAILED. Returns false when the retry table is full (the message is
 * then logged FAILED as well). */
bool Retry_Report(const Message_t *msg);

/* Number of messages currently waiting for a retry (or being re-sent). */
uint32_t Retry_PendingCount(void);

#endif /* PL_RETRY_H */
