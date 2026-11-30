/* ==========================================================================
 * PriorityLink - test_security.c
 * Module M3 acceptance test, runs on a plain PC (gcc test_security.c).
 * ==========================================================================
 * Acceptance criteria (spec):
 *   1. Seal then Open returns the ORIGINAL payload for 1000 random messages.
 *   2. Flipping ONE bit/byte makes Sec_Open return SEC_BAD_CHECKSUM, with
 *      the payload left untouched.
 * Also checks: header-field corruption, retry/timestamp changes do NOT
 * break the checksum, and NULL/oversize arguments are rejected.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../security.h"

static unsigned long failures = 0;

#define CHECK(cond, name)                                            \
    do {                                                             \
        if (cond) { printf("  [PASS] %s\n", (name)); }               \
        else       { printf("  [FAIL] %s\n", (name)); failures++; }  \
    } while (0)

/* Build a random message: random id, random type, random length, random payload. */
static void make_random(Message_t *m, unsigned long seed, uint8_t *plain, size_t *plen)
{
    size_t len = 1u + (size_t)(rand() % (MSG_PAYLOAD_MAX - 1));

    memset(m, 0, sizeof(*m));
    m->id   = (uint32_t)rand() << 16 ^ (uint32_t)rand();
    m->type = (Msg_Type_t)(rand() % 3);       /* NORMAL / SYSTEM / EMERGENCY */
    m->length = (uint16_t)len;
    memset(m->payload, 0, MSG_PAYLOAD_MAX);
    for (size_t i = 0; i < len; i++)
        m->payload[i] = (uint8_t)(rand() & 0xFF);
    m->retries = (uint8_t)(seed & 0xFF);
    m->timestamp = (uint32_t)rand();

    if (plain != NULL)
        memcpy(plain, m->payload, MSG_PAYLOAD_MAX);
    *plen = len;
}

int main(void)
{
    unsigned long seed = (unsigned long)time(NULL);
    srand((unsigned)seed);

    printf("=== PriorityLink M3 security test (seed=%lu, XOR_KEY=0x%02X) ===\n",
           seed, XOR_KEY);

    /* ---- 1. XXX random round-trips (spec demands 1000) ---- */
    {
        const int N = 1000;
        Message_t m;
        uint8_t plain[MSG_PAYLOAD_MAX];
        size_t plen = 0;
        int bad = 0;

        for (int i = 0; i < N; i++)
        {
            make_random(&m, (unsigned long)i, plain, &plen);

            if (Sec_Seal(&m) != SEC_OK)                              bad++;
            else if (Sec_Open(&m) != SEC_OK)                         bad++;
            /* length is the same before/after; payload must equal original */
            else if (m.length != (uint16_t)plen)                     bad++;
            else if (memcmp(m.payload, plain, plen) != 0)            bad++;
        }
        printf("[1] Round-trip (%d random messages):\n", N);
        char name[64];
        snprintf(name, sizeof(name), "%d/%d round-trips OK (got %d bad)", N - bad, N, bad);
        CHECK(bad == 0, name);
    }

    /* ---- 2. Single-byte corruption in every covered field ---- */
    {
        /* a) flip one byte of the payload at several positions */
        int positions[] = { 0, MSG_PAYLOAD_MAX / 4, MSG_PAYLOAD_MAX / 2,
                            (int)MSG_PAYLOAD_MAX - 1 };
        int ok_all = 1;

        for (unsigned p = 0; p < sizeof(positions)/sizeof(positions[0]); p++)
        {
            Message_t m;
            uint8_t encrypted_copy[MSG_PAYLOAD_MAX];
            size_t plen;

            make_random(&m, 777u, NULL, &plen);
            m.length = (p == 3u) ? MSG_PAYLOAD_MAX : (uint16_t)(positions[p] + 1);
            Sec_Seal(&m);
            memcpy(encrypted_copy, m.payload, MSG_PAYLOAD_MAX);

            m.payload[positions[p]] ^= 0x01;         /* flip ONE bit */
            memcpy(encrypted_copy, m.payload, MSG_PAYLOAD_MAX);
            if (Sec_Open(&m) != SEC_BAD_CHECKSUM)    ok_all = 0;
            /* payload untouched after rejection (still the corrupted on-wire bytes) */
            if (memcmp(m.payload, encrypted_copy, MSG_PAYLOAD_MAX) != 0) ok_all = 0;
        }
        printf("[2a] Flip 1 payload byte:\n");
        CHECK(ok_all, "SEC_BAD_CHECKSUM returned, payload untouched");

        /* b) flip one byte of each checksummed header field */
        int ok_hdr = 1;
        {
            Message_t m; size_t plen;
            make_random(&m, 42u, NULL, &plen);
            Sec_Seal(&m);
            m.id ^= 0x1u;                       /* corrupt id      */
            if (Sec_Open(&m) != SEC_BAD_CHECKSUM) ok_hdr = 0;
        }
        {
            Message_t m; size_t plen;
            make_random(&m, 43u, NULL, &plen);
            Sec_Seal(&m);
            m.type = (m.type == MSG_TYPE_EMERGENCY) ? MSG_TYPE_NORMAL
                                                    : MSG_TYPE_EMERGENCY;
            if (Sec_Open(&m) != SEC_BAD_CHECKSUM) ok_hdr = 0;
        }
        {
            Message_t m; size_t plen;
            make_random(&m, 44u, NULL, &plen);
            m.length = MSG_PAYLOAD_MAX / 2;
            Sec_Seal(&m);
            m.length = MSG_PAYLOAD_MAX / 2 - 1; /* corrupt length  */
            if (Sec_Open(&m) != SEC_BAD_CHECKSUM) ok_hdr = 0;
        }
        printf("[2b] Flip 1 byte in id / type / length:\n");
        CHECK(ok_hdr, "all header corruptions detected");
    }

    /* ---- 3. retries / timestamp are NOT covered by the checksum ---- */
    {
        Message_t m; uint8_t plain[MSG_PAYLOAD_MAX]; size_t plen;
        Sec_Status_t st;

        make_random(&m, 99u, plain, &plen);
        Sec_Seal(&m);
        m.retries++;                            /* retry task bumps this  */
        m.timestamp += 1234u;                   /* logger may adjust this */
        st = Sec_Open(&m);
        printf("[3] Retry/timestamp not checksummed:\n");
        CHECK(st == SEC_OK && memcmp(m.payload, plain, plen) == 0,
              "message still opens after retry/timestamp updates");
    }

    /* ---- 4. Bad arguments ---- */
    {
        Message_t m; size_t plen;
        make_random(&m, 5u, NULL, &plen);
        m.length = MSG_PAYLOAD_MAX + 1;

        printf("[4] Bad arguments:\n");
        CHECK(Sec_Seal(NULL) == SEC_BAD_ARG, "Sec_Seal(NULL) rejected");
        CHECK(Sec_Open(NULL) == SEC_BAD_ARG, "Sec_Open(NULL) rejected");
        CHECK(Sec_Seal(&m) == SEC_BAD_ARG,   "oversize length rejected");
        CHECK(Sec_Open(&m) == SEC_BAD_ARG,   "oversize length opened->rejected");
    }

    /* ---- 5. XOR is a demo cipher: encrypt==decrypt, bytes really change ---- */
    {
        uint8_t buf[4] = { 0x5A, 0x00, 0xFF, 0xA5 };
        uint8_t orig[4];
        Message_t m; size_t plen;

        make_random(&m, 8u, NULL, &plen);
        memcpy(orig, buf, sizeof(buf));

        Xor_Encrypt(buf, sizeof(buf));
        int changed = memcmp(buf, orig, sizeof(buf)) != 0;
        Xor_Decrypt(buf, sizeof(buf));
        int restored = memcmp(buf, orig, sizeof(buf)) == 0;

        printf("[5] Cipher sanity:\n");
        CHECK(changed && restored, "encrypt changes bytes, decrypt restores them");
    }

    printf("\n%s (%lu failure(s))\n", failures == 0 ? "ALL TESTS PASSED"
                                                     : "TESTS FAILED", failures);
    return failures == 0 ? 0 : 1;
}
