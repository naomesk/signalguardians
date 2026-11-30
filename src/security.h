/* ==========================================================================
 * PriorityLink - security.h
 * Module M3: payload protection and integrity (Denis Mathis Ghislain)
 * ==========================================================================
 * Responsibilities:
 *   - XOR encrypt/decrypt message payloads (demo cipher, single byte key).
 *   - Compute a CRC-32 checksum covering: id, type, length and the
 *     ENCRYPTED payload. Explicitly does NOT cover retries or timestamp.
 *   - Sec_Seal(): encrypt payload, then set the checksum.
 *   - Sec_Open(): verify checksum, then decrypt payload.
 *
 * Rules enforced by this module:
 *   - Other modules MUST use Sec_Seal / Sec_Open. Do not call
 *     Xor_Encrypt / Xor_Decrypt directly from outside security.c.
 *   - XOR is a demo cipher, NOT secure. Do not claim otherwise.
 *   - No FreeRTOS calls: testable on a normal PC (see test/test_security.c).
 * ========================================================================== */
#ifndef SECURITY_H
#define SECURITY_H

#include <stdint.h>
#include <stddef.h>

#include "msg.h"

/* Status codes returned by Sec_Open / Sec_Seal. */
typedef enum
{
    SEC_OK = 0,             /* payload sealed/opened successfully        */
    SEC_BAD_ARG = -1,       /* NULL pointer or impossible length         */
    SEC_BAD_CHECKSUM = -2   /* checksum mismatch: message is corrupted   */
} Sec_Status_t;

/* ----------------------------------------------------------------------- *
 * XOR cipher (internal helpers - outside modules use Sec_Seal/Sec_Open)
 * ----------------------------------------------------------------------- */

/* XOR the first `len` bytes of `buf` with XOR_KEY (in place).
 * Encrypt and decrypt are the same operation. Returns buf, or NULL. */
uint8_t *Xor_Encrypt(uint8_t *buf, size_t len);
uint8_t *Xor_Decrypt(uint8_t *buf, size_t len);

/* ----------------------------------------------------------------------- *
 * Integrity
 * ----------------------------------------------------------------------- */

/* CRC-32 (reflected, poly 0xEDB88320) computed over the fields
 * id, type, length and the (as-is) payload. Independent of
 * retries and timestamp, so retrying a message never invalidates it. */
uint32_t Msg_Checksum(const Message_t *msg);

/* ----------------------------------------------------------------------- *
 * Seal / Open - the ONLY functions other modules should call
 * ----------------------------------------------------------------------- */

/* Encrypt the payload in place, then set msg->checksum.
 * Returns SEC_OK, or SEC_BAD_ARG on NULL msg. */
Sec_Status_t Sec_Seal(Message_t *msg);

/* Verify the checksum first. On mismatch returns SEC_BAD_CHECKSUM and
 * leaves the payload untouched (nothing is decrypted). On match,
 * decrypts the payload in place and returns SEC_OK. */
Sec_Status_t Sec_Open(Message_t *msg);

#endif /* SECURITY_H */
