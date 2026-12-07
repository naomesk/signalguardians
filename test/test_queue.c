/* ==========================================================================
 * PriorityLink - test_queue.c (module M2 unit test)
 * ==========================================================================
 * Runs on the real FreeRTOS kernel (POSIX port). One test task exercises
 * the queue module directly, without the senders, receiver or retry task:
 *
 *   1. strict priority: Emergency > System > Normal, whatever the send order
 *   2. FIFO inside one lane (same type keeps its order)
 *   3. a full lane refuses the message (pdFAIL) and the other lanes still work
 *   4. depth reporting per lane and in total
 *   5. empty queues: non-blocking receive fails at once
 *   6. blocking receive wakes up when ANY lane gets a message, and an
 *      Emergency sent while the receiver is blocked is taken immediately
 *   7. baseline mode is a plain FIFO (arrival order, no priority)
 *
 * Exit code 0 = all passed.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include "queues.h"

static int s_failed;
static int s_passed;

#define CHECK(cond, name)                                               \
    do {                                                                \
        if (cond) { s_passed++; printf("  [PASS] %s\n", name); }        \
        else      { s_failed++; printf("  [FAIL] %s  (%s:%d)\n", name,  \
                                       __FILE__, __LINE__); }           \
    } while (0)

/* POSIX port: vTaskEndScheduler() returns to main(). Windows port: the
 * scheduler cannot be left, so end the process here (as main.c does). */
static void prvEnd(void)
{
#ifdef _WIN32
    exit((s_failed == 0) ? 0 : 1);
#else
    vTaskEndScheduler();
#endif
}

static Message_t prvMsg(uint32_t id, MsgType_t type)
{
    Message_t m;

    memset(&m, 0, sizeof(m));
    m.id = id;
    m.type = type;
    return m;
}

static BaseType_t prvSend(MsgQueues_t *q, uint32_t id, MsgType_t type)
{
    Message_t m = prvMsg(id, type);
    return Queues_Send(q, &m, 0);
}

/* Receive everything queued, ids into out[]; returns the count. */
static int prvDrain(MsgQueues_t *q, uint32_t *out, int max)
{
    Message_t m;
    int n = 0;

    while (n < max && Queues_ReceiveHighest(q, &m, 0) == pdPASS)
        out[n++] = m.id;
    return n;
}

/* ---- Test 6 helper: a sender that fires an Emergency after 20 ms -------- */

static MsgQueues_t *s_lateQ;
static TickType_t s_lateSentAt;

static void prvLateEmergency(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(20));
    s_lateSentAt = xTaskGetTickCount();
    (void)prvSend(s_lateQ, 900u, MSG_EMERGENCY);
    vTaskDelete(NULL);
}

static void prvTestTask(void *arg)
{
    static MsgQueues_t q;
    uint32_t ids[64];
    int n, i, ok;

    (void)arg;

    printf("PriorityLink - M2 queue unit test (FreeRTOS POSIX port)\n\n");

    if (Queues_Create(&q) != pdPASS)
    {
        printf("  [FAIL] Queues_Create\n");
        s_failed++;
        prvEnd();
    }
    Queues_SetNotifier(&q, xTaskGetCurrentTaskHandle());

    /* 1 + 2: mixed send order, expect E, then S in order, then N in order. */
    (void)prvSend(&q, 1u, MSG_NORMAL);
    (void)prvSend(&q, 2u, MSG_NORMAL);
    (void)prvSend(&q, 10u, MSG_SYSTEM);
    (void)prvSend(&q, 3u, MSG_NORMAL);
    (void)prvSend(&q, 100u, MSG_EMERGENCY);
    (void)prvSend(&q, 11u, MSG_SYSTEM);
    n = prvDrain(&q, ids, 64);
    {
        const uint32_t want[] = { 100u, 10u, 11u, 1u, 2u, 3u };
        ok = (n == 6);
        for (i = 0; ok && i < 6; i++)
            ok = (ids[i] == want[i]);
    }
    CHECK(ok, "strict priority E > S > N, whatever the send order");
    CHECK(ok, "FIFO order kept inside each lane");

    /* 3: fill the Normal lane. */
    for (i = 0; i < (int)QUEUE_LANE_CAPACITY; i++)
        (void)prvSend(&q, (uint32_t)(200 + i), MSG_NORMAL);
    CHECK(prvSend(&q, 999u, MSG_NORMAL) == pdFAIL,
          "full Normal lane refuses a message (sender must retry, nothing silently lost)");
    CHECK(prvSend(&q, 101u, MSG_EMERGENCY) == pdPASS,
          "Emergency still accepted while the Normal lane is full");

    /* 4: depths. */
    {
        UBaseType_t e, s, nn;

        Queues_GetDepths(&q, &e, &s, &nn);
        CHECK(e == 1u && s == 0u && nn == QUEUE_LANE_CAPACITY,
              "per-lane depths reported correctly");
        CHECK(Queues_TotalDepth(&q) == QUEUE_LANE_CAPACITY + 1u,
              "total depth = sum of the lanes");
    }
    n = prvDrain(&q, ids, 64);
    CHECK(n == (int)QUEUE_LANE_CAPACITY + 1 && ids[0] == 101u,
          "Emergency taken first out of a full backlog");

    /* 5: empty. */
    {
        Message_t m;
        CHECK(Queues_ReceiveHighest(&q, &m, 0) == pdFAIL,
              "non-blocking receive on empty queues fails at once");
    }

    /* 6: block for up to 500 ms; an Emergency arrives after 20 ms. */
    {
        Message_t m;
        TickType_t got;

        s_lateQ = &q;
        (void)xTaskCreate(prvLateEmergency, "late_em", 2048, NULL,
                          tskIDLE_PRIORITY + 2, NULL);
        ok = (Queues_ReceiveHighest(&q, &m, pdMS_TO_TICKS(500)) == pdPASS);
        got = xTaskGetTickCount();
        CHECK(ok && m.id == 900u,
              "blocking receive returns the Emergency sent while blocked");
        printf("         (sent at t=%lu, received at t=%lu: %lu ms)\n",
               (unsigned long)s_lateSentAt, (unsigned long)got,
               (unsigned long)(got - s_lateSentAt));
        CHECK(ok && (got - s_lateSentAt) <= pdMS_TO_TICKS(2),
              "Emergency wakes a blocked receiver within 2 ms (not at timeout)");
    }

    /* 7: baseline = plain FIFO. */
    Queues_SetBaseline(&q, pdTRUE);
    (void)prvSend(&q, 1u, MSG_NORMAL);
    (void)prvSend(&q, 10u, MSG_SYSTEM);
    (void)prvSend(&q, 100u, MSG_EMERGENCY);
    {
        UBaseType_t e, s, nn;
        Queues_GetDepths(&q, &e, &s, &nn);
        CHECK(e == 0u && s == 0u && nn == 3u,
              "baseline: one shared queue holds every type");
    }
    n = prvDrain(&q, ids, 64);
    CHECK(n == 3 && ids[0] == 1u && ids[1] == 10u && ids[2] == 100u,
          "baseline: arrival order only (Emergency waits its turn)");
    Queues_SetBaseline(&q, pdFALSE);

    printf("\n%s: %d passed, %d failed\n",
           (s_failed == 0) ? "ALL QUEUE TESTS PASSED" : "QUEUE TESTS FAILED",
           s_passed, s_failed);
    prvEnd();
}

int main(void)
{
    (void)xTaskCreate(prvTestTask, "test", 8192, NULL, tskIDLE_PRIORITY + 1, NULL);
    vTaskStartScheduler();
    return (s_failed == 0) ? 0 : 1;
}
