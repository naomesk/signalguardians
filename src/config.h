/* ==========================================================================
 * PriorityLink - config.h
 * Shared project configuration.
 * ==========================================================================
 * NOTE: keep the values here in sync with the rest of the team.
 * XOR_KEY is the demo cipher key used by the security module (M3).
 * XOR is a DEMO cipher only, NOT flight-grade security.
 * ========================================================================== */
#ifndef CONFIG_H
#define CONFIG_H

/* Demo XOR cipher key. Single byte keeps the demo simple; the module is
 * written so a wider/multi-byte key can be swapped in later without
 * changing Sec_Seal / Sec_Open callers. */
#define XOR_KEY             0x5Au

/* Maximum payload size carried by one message.
 * Final design v1.0 (24 Nov): 32-byte payloads, queues of 16 messages. */
#define MSG_PAYLOAD_MAX     32u

/* Sentinel value for an invalid / uninitialised message id. */
#define MSG_ID_INVALID      0xFFFFFFFFu

#endif /* CONFIG_H */
