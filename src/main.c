/* ==========================================================================
 * PriorityLink - main.c (module M8: application and integration)
 * ==========================================================================
 * Demo scenario (Task 1 - Spacecraft Communication System):
 *
 *   - A flood of Normal telemetry messages (low priority).
 *   - A slow trickle of System health messages (medium priority).
 *   - One Emergency fault alarm sent DURING the flood (high priority).
 *
 * The monitor task waits for the system to drain, then verifies the run
 * against the acceptance rules and prints a summary. The process exit
 * code is 0 only if every check passes, so `make check` can prove it.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include "config.h"
#include "logger.h"
#include "msg.h"
#include "receiver.h"
#include "retry.h"
#include "queues.h"
#include "security.h"
#include "senders.h"

/* ---- Demo parameters (overridable on the command line) ----------------- */

#define EMERGENCY_ID             777u
#define SYSTEM_FIRST_ID          2020u   /* 2020 % 100 = 20 -> never fails  */

/* Task priorities (FreeRTOS: higher number = more urgent). */
#define PRIO_RECEIVER            5u
#define PRIO_EMERGENCY_SENDER    5u
#define PRIO_SYSTEM_SENDER       4u
#define PRIO_RETRY               3u
#define PRIO_MONITOR             2u
#define PRIO_NORMAL_SENDER       2u

/* ---- Run configuration -------------------------------------------------- */

typedef struct
{
    uint32_t floodCount;       /* Normal messages                          */
    uint32_t systemCount;      /* System messages                          */
    uint32_t floodIntervalMs;  /* pace of the Normal flood                 */
    uint32_t emergencyDelayMs; /* when the Emergency alarm is injected     */
    uint32_t failPercent;      /* receiver failure injection rate          */
    const char *logPath;       /* NULL = stdout                            */
    int json;
    int baseline;              /* 1 = one shared FIFO (measurement only)   */
    const char *triggerFile;   /* live demo: send the alarm when it appears */
} RunCfg_t;

static RunCfg_t s_cfg = {
    100u, 10u, 2u, 100u, RECEIVER_FAIL_PERCENT_DEFAULT, NULL, 0, 0, NULL
};

/* ---- Shared state -------------------------------------------------------- */

static MsgQueues_t s_queues;
static volatile int s_exitCode = 0;

/* Captured log entries, filled by the logger task, read by the monitor
 * after the logger task has deleted itself (no concurrent access then). */
typedef struct
{
    uint32_t tick;
    LogEvent_t ev;
    char typeCode;
    uint32_t id;
    uint32_t queued;   /* total messages queued at the time of the event */
} CapEv_t;

static CapEv_t *s_cap;
static uint32_t s_capCount, s_capMax;

/* Terminate the run (see definition at the end of the monitor task). */
static void prvEndRun(int code);

static void prvCapture(const LogEntry_t *e)
{
    if (s_capCount < s_capMax)
    {
        s_cap[s_capCount].tick = e->tick;
        s_cap[s_capCount].ev = e->ev;
        s_cap[s_capCount].typeCode = e->typeCode;
        s_cap[s_capCount].id = e->id;
        s_cap[s_capCount].queued = (uint32_t)(e->qE + e->qS + e->qN);
        s_capCount++;
    }
}

/* ---- Monitor: wait for drain, verify, summarise -------------------------- */

#define MAX_TRACKED_IDS 4096u

typedef struct
{
    uint32_t sent;
    uint32_t delivered;
    uint32_t failed;
    int has;
} IdTrack_t;

static IdTrack_t s_track[MAX_TRACKED_IDS];

static IdTrack_t *prvTrack(uint32_t id)
{
    return (id < MAX_TRACKED_IDS) ? &s_track[id] : NULL;
}

static int s_checksFailed;

static void prvCheck(const char *name, int ok, const char *detail)
{
    printf("  [%s] %s%s%s\n", ok ? "PASS" : "FAIL", name,
           (detail != NULL) ? " - " : "", (detail != NULL) ? detail : "");
    if (!ok)
        s_checksFailed++;
}

static bool prvIsDrained(int *stable)
{
    ReceiverStats_t rs;
    uint32_t expected = s_cfg.floodCount + s_cfg.systemCount + 1u;

    Receiver_GetStats(&rs);

    if (Log_EventCount(EV_SENT) == expected &&
        Queues_TotalDepth(&s_queues) == 0u &&
        Retry_PendingCount() == 0u &&
        !Receiver_Busy() &&
        rs.delivered + rs.badChecksum + rs.deliveryFailed > 0u)
    {
        (*stable)++;
        return (*stable >= 3);
    }
    *stable = 0;
    return false;
}

static void prvMonitorTask(void *arg)
{
    TickType_t start = xTaskGetTickCount();
    int stable = 0;
    uint32_t i;
    uint32_t expected, delivered, failedIds, retried, badChecksum;
    uint32_t emSentTick = 0u, emDelTick = 0u, skipped = 0u;
    uint32_t emAhead = 0u;   /* messages already queued when the alarm was sent */
    uint32_t maxWait[MSG_TYPE_COUNT] = { 0u, 0u, 0u };
    static uint32_t sentTick[MAX_TRACKED_IDS];
    char detail[160];

    (void)arg;

    /* Wait until every message has been sent, queued, retried, delivered
     * or failed - with a safety timeout. */
    while (!prvIsDrained(&stable))
    {
        if ((xTaskGetTickCount() - start) > pdMS_TO_TICKS(60000u))
        {
            printf("TIMEOUT: system did not drain in 60 s\n");
            s_exitCode = 1;
            prvEndRun(s_exitCode);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    /* Stop and flush the logger, then analyse its captured entries. */
    Logger_RequestStop();
    while (eTaskGetState(Logger_Handle()) != eDeleted)
        vTaskDelay(pdMS_TO_TICKS(5));

    expected = s_cfg.floodCount + s_cfg.systemCount + 1u;
    memset(s_track, 0, sizeof(s_track));
    memset(sentTick, 0, sizeof(sentTick));

    for (i = 0; i < s_capCount; i++)
    {
        const CapEv_t *e = &s_cap[i];
        IdTrack_t *t = prvTrack(e->id);

        if (t == NULL)
            continue;

        switch (e->ev)
        {
            case EV_SENT:
                t->sent++;
                sentTick[e->id] = e->tick;
                if (e->typeCode == 'E')
                {
                    emSentTick = e->tick;
                    emAhead = e->queued;  /* logged just before the send */
                }
                break;

            case EV_DELIVERED:
                t->delivered++;
                t->has = 1;
                if (e->typeCode == 'E')
                {
                    emDelTick = e->tick;
                }
                else if (e->typeCode == 'N' || e->typeCode == 'S')
                {
                    MsgType_t mt = (e->typeCode == 'N') ? MSG_NORMAL : MSG_SYSTEM;
                    uint32_t wait = e->tick - sentTick[e->id];

                    if (wait > maxWait[mt])
                        maxWait[mt] = wait;

                    /* Jumped the line: queued before the alarm, delivered
                     * after the alarm was delivered. */
                    if (emSentTick != 0u && emDelTick != 0u &&
                        sentTick[e->id] < emSentTick && e->tick > emDelTick)
                        skipped++;
                }
                break;

            case EV_FAILED:
                t->failed++;
                t->has = 1;
                break;

            default:
                break;
        }
    }

    delivered = failedIds = 0u;
    for (i = 0; i < MAX_TRACKED_IDS; i++)
    {
        if (s_track[i].has)
        {
            delivered += s_track[i].delivered;
            if (s_track[i].failed > 0u)
            {
                failedIds++;
                /* A message must be delivered once or fail once - not both. */
                if (s_track[i].delivered > 0u)
                {
                    printf("INCONSISTENCY: id=%lu both delivered and failed\n",
                           (unsigned long)i);
                    s_checksFailed++;
                }
            }
        }
    }
    badChecksum = Log_EventCount(EV_CHECKSUM_BAD);
    retried = Log_EventCount(EV_RETRIED);

    /* ---------------- Summary ---------------- */
    printf("\n=== PriorityLink run summary ===\n");
    printf("Queue mode: %s\n", s_cfg.baseline
               ? "BASELINE - one shared FIFO (no priority lanes)"
               : "PRIORITY LANES - one queue per type, Emergency > System > Normal");
    printf("Scenario: %lu Normal flood (+%lu ms each), %lu System, "
           "1 Emergency %s%lums, failure injection %lu%%\n",
           (unsigned long)s_cfg.floodCount, (unsigned long)s_cfg.floodIntervalMs,
           (unsigned long)s_cfg.systemCount,
           (s_cfg.triggerFile != NULL) ? "on trigger, sent at t=" : "at t=",
           (unsigned long)((s_cfg.triggerFile != NULL) ? emSentTick
                                                       : s_cfg.emergencyDelayMs),
           (unsigned long)s_cfg.failPercent);
    printf("Sent: %lu  Delivered: %lu  Failed after %u retries: %lu  "
           "Retry events: %lu  Checksum errors: %lu  Log dropped: %lu\n",
           (unsigned long)Log_EventCount(EV_SENT), (unsigned long)delivered,
           RETRY_MAX_RETRIES, (unsigned long)failedIds,
           (unsigned long)retried, (unsigned long)badChecksum,
           (unsigned long)Log_DroppedCount());
    if (emSentTick != 0u && emDelTick != 0u)
    {
        printf("Emergency id=%lu: sent t=%lums, delivered t=%lums "
               "(delivery delay %lums) - overtook %lu queued Normal messages\n",
               (unsigned long)EMERGENCY_ID, (unsigned long)emSentTick,
               (unsigned long)emDelTick,
               (unsigned long)(emDelTick - emSentTick), (unsigned long)skipped);
        printf("Messages already queued when the Emergency was sent: %lu\n",
               (unsigned long)emAhead);
    }
    /* One machine-readable line for `make compare` and the visualizer. */
    printf("RESULT mode=%s emergency_delay_ms=%ld queued_ahead=%lu overtook=%lu "
           "max_wait_normal_ms=%lu max_wait_system_ms=%lu delivered=%lu failed=%lu\n",
           s_cfg.baseline ? "baseline" : "priority",
           (emSentTick != 0u && emDelTick != 0u) ? (long)(emDelTick - emSentTick) : -1L,
           (unsigned long)emAhead, (unsigned long)skipped,
           (unsigned long)maxWait[MSG_NORMAL], (unsigned long)maxWait[MSG_SYSTEM],
           (unsigned long)delivered, (unsigned long)failedIds);
    printf("Max end-to-end wait: Normal %lums, System %lums, Emergency %lums\n",
           (unsigned long)maxWait[MSG_NORMAL], (unsigned long)maxWait[MSG_SYSTEM],
           (emDelTick != 0u && emSentTick != 0u)
               ? (unsigned long)(emDelTick - emSentTick) : 0ul);

    /* ---------------- Acceptance checks ---------------- */
    printf("\n=== Acceptance checks ===\n");

    (void)snprintf(detail, sizeof(detail), "%lu delivered + %lu failed = %lu, expected %lu",
                   (unsigned long)delivered, (unsigned long)failedIds,
                   (unsigned long)(delivered + failedIds), (unsigned long)expected);
    prvCheck("No message lost or duplicated", (delivered + failedIds) == expected, detail);

    {
        uint32_t expFailed = 0u;

        /* Deterministic injection: a message fails delivery forever iff
         * Msg_FailClass(id) < failPercent. Count the expected failures
         * over the ids we actually use. */
        for (i = 1u; i <= s_cfg.floodCount; i++)
            if (Msg_FailClass(i) < s_cfg.failPercent)
                expFailed++;
        for (i = SYSTEM_FIRST_ID; i < SYSTEM_FIRST_ID + s_cfg.systemCount; i++)
            if (Msg_FailClass(i) < s_cfg.failPercent)
                expFailed++;
        if (Msg_FailClass(EMERGENCY_ID) < s_cfg.failPercent)
            expFailed++;

        (void)snprintf(detail, sizeof(detail), "injection %lu%% -> %lu permanent failures expected, %lu observed",
                       (unsigned long)s_cfg.failPercent,
                       (unsigned long)expFailed, (unsigned long)failedIds);
        prvCheck("Failure injection behaved as configured",
                 failedIds == expFailed, detail);
    }

    (void)snprintf(detail, sizeof(detail), "%lu RETRIED events for %lu permanently failed messages (3 each)",
                   (unsigned long)retried, (unsigned long)failedIds);
    prvCheck("Retry count = 3 per failed message", retried == 3u * failedIds, detail);

    (void)snprintf(detail, sizeof(detail), "%lu events", (unsigned long)badChecksum);
    prvCheck("No checksum corruption in transit", badChecksum == 0u, detail);

    {
        int precedenceOk = 1;

        for (i = 0; i < s_capCount && precedenceOk; i++)
        {
            const CapEv_t *e = &s_cap[i];

            if (e->ev == EV_DELIVERED && e->typeCode == 'N' &&
                emSentTick != 0u && emDelTick != 0u &&
                sentTick[e->id] >= emSentTick && e->tick <= emDelTick)
            {
                precedenceOk = 0;   /* a Normal sent after the alarm beat it */
            }
        }
        prvCheck("Emergency delivered before every Normal sent after it",
                 precedenceOk, NULL);
    }

    if (s_cfg.baseline)
    {
        /* A FIFO cannot let the alarm jump the line: that is exactly what
         * this mode exists to show, so it is reported, not failed. */
        (void)snprintf(detail, sizeof(detail),
                       "not applicable in baseline mode: the alarm waited %lums "
                       "behind %lu queued messages",
                       (emSentTick != 0u && emDelTick != 0u)
                           ? (unsigned long)(emDelTick - emSentTick) : 0ul,
                       (unsigned long)emAhead);
        prvCheck("Emergency jumped the Normal line", 1, detail);
    }
    else if (emAhead == 0u)
    {
        prvCheck("Emergency jumped the Normal line", 1,
                 "not applicable: nothing was queued when the alarm was sent");
    }
    else if (delivered == 0u)
    {
        prvCheck("Emergency jumped the Normal line", 1,
                 "not applicable: no message could be delivered "
                 "(100% failure injection)");
    }
    else
    {
        (void)snprintf(detail, sizeof(detail), "delivery delay %lums, overtook %lu already-queued Normal messages",
                       (emSentTick != 0u && emDelTick != 0u)
                           ? (unsigned long)(emDelTick - emSentTick) : 0ul,
                       (unsigned long)skipped);
        prvCheck("Emergency jumped the Normal line",
                 emSentTick != 0u && emDelTick != 0u && skipped > 0u &&
                     (emDelTick - emSentTick) <= 200u,
                 detail);
    }

    printf("\n%s (%d check(s) failed)\n",
           (s_checksFailed == 0) ? "ALL CHECKS PASSED" : "CHECKS FAILED",
           s_checksFailed);

    s_exitCode = (s_checksFailed == 0) ? 0 : 1;
    prvEndRun(s_exitCode);
}

/* Terminate the run.
 * POSIX port: vTaskEndScheduler() joins everything and returns to main().
 * Windows port: vPortEndScheduler() only clears a flag and the task
 * threads cannot be joined from here - and everything is already flushed
 * (the logger task deleted itself above), so end the process directly. */
static void prvEndRun(int code)
{
#ifdef _WIN32
    (void)code;
    exit(s_exitCode);
#else
    (void)code;
    vTaskEndScheduler();
#endif
}

/* ---- Demo command task: injects the Emergency alarm mid-flood ---------- */

/* Live demo (--trigger-file): poll every 10 ms for the file the viewer
 * creates when someone presses "Send Emergency". If nobody presses it,
 * the alarm goes out on its own 200 ms after the flood ends, so the run
 * always completes and the acceptance checks still run. */
static void prvWaitForTrigger(void)
{
    TickType_t deadline = xTaskGetTickCount() +
        pdMS_TO_TICKS(s_cfg.floodCount * s_cfg.floodIntervalMs + 200u);

    for (;;)
    {
        FILE *f = fopen(s_cfg.triggerFile, "r");

        if (f != NULL)
        {
            fclose(f);
            (void)remove(s_cfg.triggerFile);
            printf("Emergency triggered from %s\n", s_cfg.triggerFile);
            return;
        }
        if ((int32_t)(xTaskGetTickCount() - deadline) >= 0)
        {
            printf("No trigger received: Emergency sent automatically\n");
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void prvCommandTask(void *arg)
{
    (void)arg;

    if (s_cfg.triggerFile != NULL)
        prvWaitForTrigger();
    else
        vTaskDelay(pdMS_TO_TICKS(s_cfg.emergencyDelayMs));
    Log_Cmd(xTaskGetTickCount());
    Sender_SendOne(&s_queues, EMERGENCY_ID, MSG_EMERGENCY,
                   "EMERGENCY: reactor overtemperature - abort docking");
    vTaskDelete(NULL);
}

/* ---- Startup ------------------------------------------------------------- */

static void prvUsage(const char *prog)
{
    printf("Usage: %s [--flood N] [--flood-interval-ms MS] [--system N] "
           "[--emergency-delay-ms MS] [--fail-percent P] [--baseline] "
           "[--json] [--log FILE] [--trigger-file FILE]\n", prog);
    printf("  --trigger-file FILE  live demo: send the Emergency when FILE "
           "appears (else after the flood)\n");
    printf("  --baseline  one shared FIFO instead of priority lanes "
           "(to measure the difference)\n");
}

int main(int argc, char **argv)
{
    int a;
    FILE *out = stdout;
    static SenderCfg_t normalCfg, systemCfg;

    for (a = 1; a < argc; a++)
    {
        if (strcmp(argv[a], "--flood") == 0 && a + 1 < argc)
            s_cfg.floodCount = (uint32_t)atoi(argv[++a]);
        else if (strcmp(argv[a], "--flood-interval-ms") == 0 && a + 1 < argc)
            s_cfg.floodIntervalMs = (uint32_t)atoi(argv[++a]);
        else if (strcmp(argv[a], "--system") == 0 && a + 1 < argc)
            s_cfg.systemCount = (uint32_t)atoi(argv[++a]);
        else if (strcmp(argv[a], "--emergency-delay-ms") == 0 && a + 1 < argc)
            s_cfg.emergencyDelayMs = (uint32_t)atoi(argv[++a]);
        else if (strcmp(argv[a], "--fail-percent") == 0 && a + 1 < argc)
            s_cfg.failPercent = (uint32_t)atoi(argv[++a]);
        else if (strcmp(argv[a], "--trigger-file") == 0 && a + 1 < argc)
            s_cfg.triggerFile = argv[++a];
        else if (strcmp(argv[a], "--baseline") == 0)
            s_cfg.baseline = 1;
        else if (strcmp(argv[a], "--json") == 0)
            s_cfg.json = 1;
        else if (strcmp(argv[a], "--log") == 0 && a + 1 < argc)
            s_cfg.logPath = argv[++a];
        else if (strcmp(argv[a], "--help") == 0)
        {
            prvUsage(argv[0]);
            return 0;
        }
        else
        {
            prvUsage(argv[0]);
            return 1;
        }
    }

    if (s_cfg.logPath != NULL)
    {
        out = fopen(s_cfg.logPath, "w");
        if (out == NULL)
        {
            fprintf(stderr, "cannot open %s\n", s_cfg.logPath);
            return 1;
        }
    }

    s_capMax = (s_cfg.floodCount + s_cfg.systemCount + 1u) * 16u + 64u;
    s_cap = (CapEv_t *)calloc(s_capMax, sizeof(CapEv_t));
    if (s_cap == NULL)
    {
        fprintf(stderr, "out of memory\n");
        return 1;
    }

    printf("PriorityLink - FreeRTOS POSIX port, tick = 1 ms\n");

    if (Queues_Create(&s_queues) != pdPASS ||
        Logger_Start(&s_queues, out) != pdPASS)
    {
        fprintf(stderr, "kernel object creation failed\n");
        return 1;
    }
    Queues_SetBaseline(&s_queues, s_cfg.baseline ? pdTRUE : pdFALSE);
    Log_SetJson(s_cfg.json);
    Log_SetCapture(prvCapture);

    Receiver_SetFailurePercent(s_cfg.failPercent);

    if (Retry_Start(&s_queues) != pdPASS ||
        Receiver_Start(&s_queues) != pdPASS)
    {
        fprintf(stderr, "task creation failed\n");
        return 1;
    }

    normalCfg.queues = &s_queues;
    normalCfg.type = MSG_NORMAL;
    normalCfg.firstId = 1u;
    normalCfg.count = s_cfg.floodCount;
    normalCfg.intervalMs = s_cfg.floodIntervalMs;
    normalCfg.payloadFmt = "Routine telemetry sample #%lu";

    systemCfg.queues = &s_queues;
    systemCfg.type = MSG_SYSTEM;
    systemCfg.firstId = SYSTEM_FIRST_ID;
    systemCfg.count = s_cfg.systemCount;
    systemCfg.intervalMs = 15u;
    systemCfg.payloadFmt = "Subsystem health report #%lu";

    if (xTaskCreate(Sender_Task, "snd_normal", 4096, &normalCfg,
                    PRIO_NORMAL_SENDER, NULL) != pdPASS ||
        xTaskCreate(Sender_Task, "snd_system", 4096, &systemCfg,
                    PRIO_SYSTEM_SENDER, NULL) != pdPASS ||
        xTaskCreate(prvCommandTask, "command", 4096, NULL,
                    PRIO_EMERGENCY_SENDER, NULL) != pdPASS ||
        xTaskCreate(prvMonitorTask, "monitor", 8192, NULL,
                    PRIO_MONITOR, NULL) != pdPASS)
    {
        fprintf(stderr, "task creation failed\n");
        return 1;
    }

    /* Blocks until a task calls vTaskEndScheduler(). */
    vTaskStartScheduler();

    if (out != stdout)
        fclose(out);
    free(s_cap);

    return s_exitCode;
}
