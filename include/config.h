/* ==========================================================================
 * PriorityLink - config.h
 * Single source of truth for every tunable constant.
 *
 * Values follow the team's "Final design v1.0 (24 Nov)" and the agreements
 * in TEAM_AGREEMENTS.txt of the original SignalGuardians repository:
 *   - 128-byte payloads (MESSAGE_PAYLOAD_CAPACITY)
 *   - queues of 16 messages
 *   - 3 retries with 10/20/40 ms backoff
 *   - XOR demo key kept here only
 * ========================================================================== */
#ifndef PL_CONFIG_H
#define PL_CONFIG_H

/* ---- Message (module M1) ---------------------------------------------- */

/* Maximum payload size carried by one message, in bytes. */
#define MSG_PAYLOAD_MAX          128u

/* Sentinel value for an invalid / uninitialised message id. */
#define MSG_ID_INVALID           0xFFFFFFFFu

/* ---- Security (module M3) ---------------------------------------------- */

/* Demo XOR cipher key. XOR is a DEMO cipher, NOT flight-grade security.
 * A wider key can be swapped in later without changing the API. */
#define XOR_KEY                  0x5Au

/* ---- Queue (module M2) -------------------------------------------------- */

/* Capacity of EACH priority lane (Emergency / System / Normal). */
#define QUEUE_LANE_CAPACITY      16u

/* ---- Receiver (module M5) ----------------------------------------------- */

/* Simulated processing time per message, in ms. Makes the demo visible:
 * under a Normal flood, an Emergency message measurably jumps the line. */
#define RECEIVER_PROCESS_DELAY_MS  5u

/* Default delivery-failure injection rate, in percent of message ids.
 * Deterministic: a message fails delivery iff (id % 100) < percent.
 * 0 = nothing ever fails, 100 = everything always fails. */
#define RECEIVER_FAIL_PERCENT_DEFAULT  20

/* ---- Retry (module M6) --------------------------------------------------- */

/* Maximum retry attempts per message before it is logged FAILED. */
#define RETRY_MAX_RETRIES        3u

/* Backoff before retry n (n = 1, 2, 3): base << (n-1) => 10, 20, 40 ms. */
#define RETRY_BACKOFF_BASE_MS    10u
#define RETRY_BACKOFF_CAP_MS     1000u

/* Emergency messages are retried immediately (no backoff on first retry). */
#define RETRY_EMERGENCY_IMMEDIATE 1

/* If a re-send hits a full queue, wait this long before trying again. */
#define RETRY_REQUEUE_DELAY_MS   5u

/* Slots for messages waiting to be retried. */
#define RETRY_PENDING_MAX        16u

/* How often the retry task wakes up when it has nothing due. */
#define RETRY_IDLE_POLL_MS       10u

/* ---- Logger (module M7) --------------------------------------------------- */

/* Pending log entries buffered before the logger task writes them. */
#define LOG_RING_CAPACITY        256u

/* 0 = human-readable text lines, 1 = one JSON object per line.
 * Can be switched at runtime with Logger_SetJson(). */
#ifndef LOG_JSON
#define LOG_JSON                 0
#endif

#endif /* PL_CONFIG_H */
