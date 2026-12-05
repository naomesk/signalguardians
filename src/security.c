/* ==========================================================================
 * PriorityLink - security.c (module M3)
 * XOR demo cipher + CRC-32 integrity + Seal/Open API.
 *
 * Portable C99, no OS calls: runs on a PC and on an RTOS target alike.
 * NOTE: XOR is a DEMO cipher. It is not secure. This module demonstrates
 * payload protection and integrity checking for the OS PBL project.
 * ========================================================================== */
#include "security.h"

#include "config.h"

/* --------------------------------------------------------------------------
 * CRC-32 (reflected, polynomial 0xEDB88320, init 0xFFFFFFFF, final XOR with
 * 0xFFFFFFFF). Bit-by-bit implementation: no 256-entry lookup table, which
 * keeps code size and RAM footprint small for an embedded/RTOS build.
 * -------------------------------------------------------------------------- */

#define CRC32_INIT       0xFFFFFFFFu
#define CRC32_FINAL_XOR  0xFFFFFFFFu

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    size_t i;
    int bit;

    for (i = 0; i < len; i++)
    {
        crc ^= (uint32_t)data[i];
        for (bit = 0; bit < 8; bit++)
        {
            if (crc & 1u)
                crc = (crc >> 1) ^ 0xEDB88320u;
            else
                crc >>= 1;
        }
    }
    return crc;
}

/* --------------------------------------------------------------------------
 * Xor_Encrypt / Xor_Decrypt
 * The XOR cipher is its own inverse: applying it twice restores the original
 * bytes, so encrypt and decrypt share one implementation.
 * -------------------------------------------------------------------------- */

static uint8_t *xor_buf(uint8_t *buf, size_t len)
{
    size_t i;

    if (buf == NULL)
        return NULL;

    for (i = 0; i < len; i++)
        buf[i] ^= (uint8_t)XOR_KEY;

    return buf;
}

uint8_t *Xor_Encrypt(uint8_t *buf, size_t len)
{
    return xor_buf(buf, len);
}

uint8_t *Xor_Decrypt(uint8_t *buf, size_t len)
{
    return xor_buf(buf, len);
}

/* --------------------------------------------------------------------------
 * Msg_Checksum
 * Covers id, type, length and the payload AS STORED IN THE STRUCT. Because
 * Sec_Seal encrypts the payload BEFORE computing the checksum, and the
 * message travels encrypted, the checksum protects the on-the-wire bytes -
 * which is what corruption and tampering actually hit. It deliberately does
 * NOT include retries or timestamp, so the retry task and the logger can
 * update those fields without breaking checksum verification.
 * -------------------------------------------------------------------------- */

uint32_t Msg_Checksum(const Message_t *msg)
{
    uint32_t crc;

    if (msg == NULL)
        return 0u;

    crc = CRC32_INIT;
    crc = crc32_update(crc, (const uint8_t *)&msg->id,     sizeof(msg->id));
    crc = crc32_update(crc, (const uint8_t *)&msg->type,   sizeof(msg->type));
    crc = crc32_update(crc, (const uint8_t *)&msg->length, sizeof(msg->length));
    if (msg->length > 0)
        crc = crc32_update(crc, msg->payload, (size_t)msg->length);

    return crc ^ CRC32_FINAL_XOR;
}

/* --------------------------------------------------------------------------
 * Sec_Seal: encrypt payload, then stamp the checksum.
 * -------------------------------------------------------------------------- */

SecStatus_t Sec_Seal(Message_t *msg)
{
    if (msg == NULL)
        return SEC_BAD_ARG;
    if (msg->length > MSG_PAYLOAD_MAX)
        return SEC_BAD_ARG;

    (void)Xor_Encrypt(msg->payload, (size_t)msg->length);
    msg->checksum = Msg_Checksum(msg);
    return SEC_OK;
}

/* --------------------------------------------------------------------------
 * Sec_Open: verify the checksum, then decrypt.
 * On a bad checksum the payload is left EXACTLY as received - we never
 * decrypt data we cannot trust.
 * -------------------------------------------------------------------------- */

SecStatus_t Sec_Open(Message_t *msg)
{
    uint32_t received, computed;

    if (msg == NULL)
        return SEC_BAD_ARG;
    if (msg->length > MSG_PAYLOAD_MAX)
        return SEC_BAD_ARG;

    received = msg->checksum;
    computed = Msg_Checksum(msg);

    if (received != computed)
        return SEC_BAD_CHECKSUM;

    (void)Xor_Decrypt(msg->payload, (size_t)msg->length);
    return SEC_OK;
}
