/* ==========================================================================
 * PriorityLink - test_retry.c (module M6 unit test)
 * ==========================================================================
 * Yadav Roshan Kumar's retry test (main branch, src/test/test_retry.c),
 * ported to the integrated interfaces: Queues_Send() and Log_Event() are
 * replaced by stubs, so the retry task is tested alone on the real kernel.
 *
 *   Case 1: Normal message  -> resent after 10, 20, 40 ms, retries 1..3,
 *           then no 4th resend and EV_FAILED logged exactly once.
 *   Case 2: Emergency message -> resent immediately (<= 2 ms).
 *
 * Exit code 0 = all passed.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include "config.h"
#include "logger.h"
#include "queues.h"
#include "retry.h"

#define TOL_MS 3

static TaskHandle_t s_testTask;
static volatile TickType_t s_resentTick;
static Message_t s_resentMsg;
static volatile int s_failedCount;
static int s_errors;

/* ---- Stubs replacing the queue and logger modules ------------------------ */

BaseType_t Queues_Send(const MsgQueues_t *q, const Message_t *m, TickType_t timeout)
{
    (void)q;
    (void)timeout;
    s_resentMsg = *m;
    s_resentTick = xTaskGetTickCount();
    xTaskNotifyGive(s_testTask);
    return pdPASS;
}

void Log_Event(LogEvent_t ev, const Message_t *m)
{
    const char *name = (ev == EV_FAILED) ? "EV_FAILED"
                     : (ev == EV_RETRIED) ? "EV_RETRIED" : "EV_OTHER";

    printf("    [%lu] %s id=%lu retries=%u\n", (unsigned long)xTaskGetTickCount(),
           name, (unsigned long)m->id, (unsigned)m->retries);
    if (ev == EV_FAILED)
        s_failedCount++;
}

/* ---- Test ------------------------------------------------------------------ */

static void prvEnd(void)
{
    printf("\n%s (%d error%s)\n", s_errors ? "RETRY TEST FAILED" : "ALL RETRY TESTS PASSED",
           s_errors, s_errors == 1 ? "" : "s");
#ifdef _WIN32
    exit(s_errors ? 1 : 0);
#else
    vTaskEndScheduler();
#endif
}

static void check(int cond, const char *what)
{
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond)
        s_errors++;
}

static Message_t prvMsg(uint32_t id, MsgType_t type)
{
    Message_t m;

    memset(&m, 0, sizeof(m));
    m.id = id;
    m.type = type;
    m.length = 4u;
    memcpy(m.payload, "test", 4u);
    return m;
}

static void Test_Task(void *pv)
{
    const uint32_t expect_ms[3] = { 10, 20, 40 };
    Message_t m;
    TickType_t t0;
    char buf[96];
    int i;

    (void)pv;

    printf("PriorityLink - M6 retry unit test (FreeRTOS POSIX port)\n\n");
    printf("Case 1: Normal message\n");
    m = prvMsg(1u, MSG_NORMAL);

    for (i = 0; i < 3; i++)
    {
        uint32_t d;

        t0 = xTaskGetTickCount();
        (void)Retry_Report(&m);
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(300)) == 0)
        {
            check(0, "resend arrived");
            break;
        }
        d = (uint32_t)(s_resentTick - t0) * 1000u / configTICK_RATE_HZ;
        snprintf(buf, sizeof(buf), "retry %d after %lu ms (expected ~%lu)", i + 1,
                 (unsigned long)d, (unsigned long)expect_ms[i]);
        check(d + TOL_MS >= expect_ms[i] && d <= expect_ms[i] + TOL_MS, buf);
        check(s_resentMsg.retries == (uint8_t)(i + 1), "retries counter incremented");
        m = s_resentMsg;
    }
    (void)Retry_Report(&m);
    check(ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(150)) == 0,
          "no further resend after 3 retries");
    check(s_failedCount == 1, "logged EV_FAILED exactly once");

    printf("Case 2: Emergency message\n");
    m = prvMsg(2u, MSG_EMERGENCY);
    t0 = xTaskGetTickCount();
    (void)Retry_Report(&m);
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100)) == 0)
    {
        check(0, "Emergency resend arrived");
    }
    else
    {
        uint32_t d = (uint32_t)(s_resentTick - t0) * 1000u / configTICK_RATE_HZ;
        snprintf(buf, sizeof(buf), "Emergency resent after %lu ms (expected <= 2)",
                 (unsigned long)d);
        check(d <= 2u, buf);
    }

    prvEnd();
    vTaskDelete(NULL);
}

int main(void)
{
    static MsgQueues_t dummy;   /* never used: Queues_Send is stubbed */

    if (Retry_Start(&dummy) != pdPASS)
    {
        printf("Retry_Start failed\n");
        return 1;
    }
    xTaskCreate(Test_Task, "Test", 8192, NULL, 5, &s_testTask);
    vTaskStartScheduler();
    return s_errors ? 1 : 0;
}
