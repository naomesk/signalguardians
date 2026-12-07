/* ==========================================================================
 * PriorityLink - test_security.c
 * Module M3 acceptance test, runs on a plain PC (no FreeRTOS needed).
 * ==========================================================================
 * Acceptance criteria (spec):
 *   1. Seal then Open returns the ORIGINAL payload for 1000 random messages.
 *   2. Corrupting one byte of a covered field (payload, id, type, length)
 *      makes Sec_Open return SEC_BAD_CHECKSUM, payload left untouched.
 *   3. Changing retries/timestamp does NOT break verification.
 *   4. Invalid arguments (NULL, length > MSG_PAYLOAD_MAX) are rejected.
 *   5. CRC-32 sanity: the classic check value of "123456789".
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "config.h"
#include "security.h"

static unsigned long failures = 0;

#define CHECK(cond, name)                                                  \
    do {                                                                   \
        if (cond) { printf("  [PASS] %s\n", (name)); }                     \
        else      { printf("  [FAIL] %s\n", (name)); failures++; }         \
    } while (0)

/* Build a random message; keep a copy of the plaintext payload. */
static void make_random(Message_t *m, uint8_t *plain, size_t *plen)
{
    size_t len = 1u + (size_t)(rand() % (MSG_PAYLOAD_MAX - 1));

    memset(m, 0, sizeof(*m));
    m->id = ((uint32_t)rand() << 16) ^ (uint32_t)rand();
    m->type = (MsgType_t)(rand() % MSG_TYPE_COUNT);
    m->length = (uint16_t)len;
    for (size_t i = 0; i < len; i++)
        m->payload[i] = (uint8_t)(rand() & 0xFF);
    m->retries = (uint8_t)(rand() & 0xFF);
    m->timestamp = (uint32_t)rand();

    if (plain != NULL)
        memcpy(plain, m->payload, MSG_PAYLOAD_MAX);
    if (plen != NULL)
        *plen = len;
}

int main(void)
{
    unsigned long seed = (unsigned long)time(NULL);
    srand((unsigned)seed);

    printf("=== PriorityLink security unit test (seed=%lu, XOR_KEY=0x%02X) ===\n",
           seed, XOR_KEY);

    /* ---- 1. 1000 random round-trips (spec demand) ---- */
    {
        const int N = 1000;
        Message_t m;
        uint8_t plain[MSG_PAYLOAD_MAX];
        size_t plen = 0;
        int bad = 0;

        for (int i = 0; i < N; i++)
        {
            make_random(&m, plain, &plen);

            if (Sec_Seal(&m) != SEC_OK)                          bad++;
            else if (Sec_Open(&m) != SEC_OK)                     bad++;
            else if (m.length != (uint16_t)plen)                 bad++;
            else if (memcmp(m.payload, plain, plen) != 0)        bad++;
        }
        printf("[1] Round-trip (%d random messages):\n", N);
        CHECK(bad == 0, "Seal -> Open restores the original payload every time");
    }

    /* ---- 2. Single-byte corruption of every covered field ---- */
    {
        int ok_all = 1;

        /* a) flip one bit at several payload positions */
        int positions[] = { 0, MSG_PAYLOAD_MAX / 4, MSG_PAYLOAD_MAX / 2,
                            (int)MSG_PAYLOAD_MAX - 1 };

        for (unsigned p = 0; p < sizeof(positions) / sizeof(positions[0]); p++)
        {
            Message_t m;
            uint8_t wire[MSG_PAYLOAD_MAX];
            size_t plen;

            make_random(&m, NULL, &plen);
            m.length = (uint16_t)(positions[p] + 1);
            Sec_Seal(&m);

            m.payload[positions[p]] ^= 0x01;          /* flip ONE bit */
            memcpy(wire, m.payload, MSG_PAYLOAD_MAX); /* on-wire bytes   */
            if (Sec_Open(&m) != SEC_BAD_CHECKSUM)     ok_all = 0;
            /* payload must be left untouched after rejection */
            if (memcmp(m.payload, wire, MSG_PAYLOAD_MAX) != 0) ok_all = 0;
        }
        printf("[2a] Flip 1 payload bit:\n");
        CHECK(ok_all, "SEC_BAD_CHECKSUM returned, payload untouched");

        /* b) flip one bit of each checksummed header field */
        int ok_hdr = 1;
        {
            Message_t m; size_t plen;
            make_random(&m, NULL, &plen);
            Sec_Seal(&m);
            m.id ^= 0x1u;                              /* corrupt id */
            if (Sec_Open(&m) != SEC_BAD_CHECKSUM) ok_hdr = 0;
        }
        {
            Message_t m; size_t plen;
            make_random(&m, NULL, &plen);
            Sec_Seal(&m);
            m.type = (m.type == MSG_EMERGENCY) ? MSG_NORMAL : MSG_EMERGENCY;
            if (Sec_Open(&m) != SEC_BAD_CHECKSUM) ok_hdr = 0;
        }
        {
            Message_t m; size_t plen;
            make_random(&m, NULL, &plen);
            m.length = MSG_PAYLOAD_MAX / 2;
            Sec_Seal(&m);
            m.length = (uint16_t)(MSG_PAYLOAD_MAX / 2 - 1); /* corrupt length */
            if (Sec_Open(&m) != SEC_BAD_CHECKSUM) ok_hdr = 0;
        }
        printf("[2b] Flip 1 bit in id / type / length:\n");
        CHECK(ok_hdr, "all header corruptions detected");
    }

    /* ---- 3. retries / timestamp are NOT covered by the checksum ---- */
    {
        Message_t m;
        uint8_t plain[MSG_PAYLOAD_MAX];
        size_t plen;
        SecStatus_t st;

        make_random(&m, plain, &plen);
        Sec_Seal(&m);
        m.retries++;                    /* retry task bumps this    */
        m.timestamp += 1234u;           /* logger may adjust this   */
        st = Sec_Open(&m);
        printf("[3] Retry/timestamp not checksummed:\n");
        CHECK(st == SEC_OK && memcmp(m.payload, plain, plen) == 0,
              "message still opens after retry/timestamp updates");
    }

    /* ---- 4. Bad arguments ---- */
    {
        Message_t m;
        size_t plen;

        make_random(&m, NULL, &plen);
        m.length = (uint16_t)(MSG_PAYLOAD_MAX + 1u);

        printf("[4] Bad arguments:\n");
        CHECK(Sec_Seal(NULL) == SEC_BAD_ARG, "Sec_Seal(NULL) rejected");
        CHECK(Sec_Open(NULL) == SEC_BAD_ARG, "Sec_Open(NULL) rejected");
        CHECK(Sec_Seal(&m) == SEC_BAD_ARG,   "oversize length rejected by Seal");
        CHECK(Sec_Open(&m) == SEC_BAD_ARG,   "oversize length rejected by Open");
    }

    /* ---- 5. CRC-32 known check value ---- */
    {
        /* The standard CRC-32 check value for "123456789" is 0xCBF43926. */
        Message_t m;
        memset(&m, 0, sizeof(m));
        m.id = 0x39383736u;              /* arbitrary header            */
        m.type = MSG_SYSTEM;
        m.length = 9u;
        memcpy(m.payload, "123456789", 9);
        /* reference computed over header + payload with the same recipe */
        {
            /* Build the exact byte stream used by Msg_Checksum and compare
             * against a direct bit-by-bit CRC-32 of that stream. */
            uint8_t stream[2 * sizeof(uint32_t) + sizeof(uint16_t) + 9];
            size_t off = 0;
            uint32_t crc = 0xFFFFFFFFu;

            memcpy(stream + off, &m.id, sizeof(m.id));    off += sizeof(m.id);
            memcpy(stream + off, &m.type, sizeof(m.type)); off += sizeof(m.type);
            memcpy(stream + off, &m.length, sizeof(m.length)); off += sizeof(m.length);
            memcpy(stream + off, m.payload, 9);           off += 9;

            for (size_t i = 0; i < off; i++)
            {
                crc ^= stream[i];
                for (int b = 0; b < 8; b++)
                    crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320u : (crc >> 1);
            }
            crc ^= 0xFFFFFFFFu;

            /* A plain CRC-32 of just "123456789" must be 0xCBF43926. */
            uint32_t k = 0xFFFFFFFFu;
            const char *s = "123456789";
            for (size_t i = 0; i < 9; i++)
            {
                k ^= (uint8_t)s[i];
                for (int b = 0; b < 8; b++)
                    k = (k & 1u) ? (k >> 1) ^ 0xEDB88320u : (k >> 1);
            }
            k ^= 0xFFFFFFFFu;

            printf("[5] CRC-32 sanity:\n");
            CHECK(k == 0xCBF43926u, "CRC-32(\"123456789\") == 0xCBF43926");
            CHECK(crc == Msg_Checksum(&m),
                  "Msg_Checksum matches a direct CRC-32 over the same bytes");
        }
    }

    /* ---- 6. XOR cipher sanity ---- */
    {
        uint8_t buf[4] = { 0x5A, 0x00, 0xFF, 0xA5 };
        uint8_t orig[4];
        memcpy(orig, buf, sizeof(buf));

        Xor_Encrypt(buf, sizeof(buf));
        int changed = memcmp(buf, orig, sizeof(buf)) != 0;
        Xor_Decrypt(buf, sizeof(buf));
        int restored = memcmp(buf, orig, sizeof(buf)) == 0;

        printf("[6] Cipher sanity:\n");
        CHECK(changed && restored, "encrypt changes bytes, decrypt restores them");
    }

    printf("\n%s (%lu failure(s))\n",
           failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED", failures);
    return failures == 0 ? 0 : 1;
}
