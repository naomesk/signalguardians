/* ==========================================================================
 * PriorityLink - senders.c (module M4)
 * ========================================================================== */
#include "senders.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "logger.h"
#include "msg.h"
#include "security.h"

void Sender_SendOne(const MsgQueues_t *queues, uint32_t id, MsgType_t type,
                    const char *payload)
{
    Message_t m;

    /* Module M1 creation API: the payload length goes in BEFORE
     * encryption (agreement #2). */
    if (Msg_CreateWithId(id, type, payload, &m) != MSG_CREATED)
        return;
    m.retries = 0u;
    m.timestamp = xTaskGetTickCount();

    (void)Sec_Seal(&m);
    Log_Event(EV_SENT, &m);

    /* Back off while the lane is full: under overload the message is
     * delayed by its own lane, never dropped. */
    while (Queues_Send(queues, &m, 0) != pdPASS)
        vTaskDelay(pdMS_TO_TICKS(2));
}

void Sender_Task(void *arg)
{
    const SenderCfg_t *cfg = (const SenderCfg_t *)arg;
    MsgCreator_t creator;   /* one id source per sender lane */
    uint32_t i;
    char payload[MSG_PAYLOAD_MAX];

    creator.nextId = cfg->firstId;
    for (i = 0; i < cfg->count; i++)
    {
        (void)snprintf(payload, sizeof(payload), cfg->payloadFmt,
                       (unsigned long)(cfg->firstId + i));
        Sender_SendOne(cfg->queues, creator.nextId, cfg->type, payload);
        creator.nextId++;

        if (cfg->intervalMs > 0u)
            vTaskDelay(pdMS_TO_TICKS(cfg->intervalMs));
    }

    vTaskDelete(NULL);
}
