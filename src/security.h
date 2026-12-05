/* ==========================================================================
 * PriorityLink - security.h (module M3: payload protection and integrity)
 * ==========================================================================
 * Responsibilities:
 *   - XOR encrypt/decrypt message payloads (demo cipher, single byte key).
 *   - CRC-32 checksum covering: id, type, length and the ENCRYPTED payload.
 *     Explicitly does NOT cover retries or timestamp.
 *   - Sec_Seal(): encrypt payload, then set the checksum.
 *   - Sec_Open(): verify checksum, then decrypt payload.
 *
 * Rules (team agreement #5):
 *   - Other modules MUST use Sec_Seal / Sec_Open only. Xor_Encrypt /
 *     Xor_Decrypt stay internal helpers (exposed for tests).
 *   - XOR is a demo cipher, NOT secure. Do not claim otherwise.
 *   - No RTOS calls: 100% testable on a plain PC.
 * ========================================================================== */
#ifndef PL_SECURITY_H
#define PL_SECURITY_H

#include <stdint.h>
#include <stddef.h>

#include "msg.h"

/* Status codes returned by Sec_Seal / Sec_Open. */
typedef enum
{
    SEC_OK            =  0,  /* payload sealed/opened successfully          */
    SEC_BAD_ARG       = -1,  /* NULL pointer or impossible length           */
    SEC_BAD_CHECKSUM  = -2   /* checksum mismatch: message is corrupted     */
} SecStatus_t;

/* XOR the first `len` bytes of `buf` with XOR_KEY (in place).
 * Encrypt and decrypt are the same operation. Returns buf, or NULL. */
uint8_t *Xor_Encrypt(uint8_t *buf, size_t len);
uint8_t *Xor_Decrypt(uint8_t *buf, size_t len);

/* CRC-32 (reflected, polynomial 0xEDB88320) over id, type, length and the
 * payload as currently stored. Independent of retries and timestamp. */
uint32_t Msg_Checksum(const Message_t *msg);

/* Encrypt the payload in place, then set msg->checksum.
 * Returns SEC_OK, or SEC_BAD_ARG on NULL msg / oversize length. */
SecStatus_t Sec_Seal(Message_t *msg);

/* Verify the checksum first. On mismatch returns SEC_BAD_CHECKSUM and
 * leaves the payload untouched (nothing is decrypted from untrusted
 * data). On match, decrypts the payload in place and returns SEC_OK. */
SecStatus_t Sec_Open(Message_t *msg);

#endif /* PL_SECURITY_H */
