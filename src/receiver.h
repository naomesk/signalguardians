/* ==========================================================================
 * PriorityLink - receiver.h (module M5: receiver task, failure injection)
 * ========================================================================== */
#ifndef PL_RECEIVER_H
#define PL_RECEIVER_H

#include <FreeRTOS.h>
#include <stdbool.h>
#include <stdint.h>

#include "queues.h"

typedef struct
{
    uint32_t received;      /* messages taken from the queues           */
    uint32_t delivered;     /* checksum OK and delivery "succeeded"     */
    uint32_t deliveryFailed;/* reported to the retry task               */
    uint32_t badChecksum;   /* rejected before decryption               */
} ReceiverStats_t;

/* Start the receiver task (highest task priority, same as senders of
 * Emergency messages). Returns pdPASS or pdFAIL. */
BaseType_t Receiver_Start(const MsgQueues_t *q);

/* Deterministic failure injection: a message fails delivery iff
 * Msg_FailClass(id) = (id*61) % 100 < percent. percent = 0 -> nothing
 * fails, percent = 100 -> every delivery fails (retry/backoff path).
 * The formula spreads failures evenly over 100 consecutive ids. */
void Receiver_SetFailurePercent(uint32_t percent);
uint32_t Receiver_GetFailurePercent(void);

/* Copy of the current statistics. */
void Receiver_GetStats(ReceiverStats_t *stats);

/* True while the receiver holds a message between receive and deliver. */
bool Receiver_Busy(void);

#endif /* PL_RECEIVER_H */
