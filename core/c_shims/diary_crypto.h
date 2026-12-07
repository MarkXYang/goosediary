/*
 * goosediary - Pure C End-to-End Encryption (GDE1)
 *
 * Interoperable with Android's E2eeCrypto.kt:
 *   - KDF: PBKDF2-HMAC-SHA256(passphrase, "goosediary-e2ee-v1", 100000, 64 bytes)
 *          -> K_enc = dk[0..31], K_mac = dk[32..63]
 *   - Cipher: AES-256-CTR (16-byte random IV)
 *   - Auth:   Encrypt-then-MAC with HMAC-SHA256(K_mac, "GDE1" || iv || ciphertext)
 *   - Binary wire format: "GDE1" (4B) || iv (16B) || ciphertext (NB) || tag (32B)
 *   - String wire format: "GDE1:" + Base64(binary wire format)
 */

#ifndef GOOSEDIARY_CRYPTO_H
#define GOOSEDIARY_CRYPTO_H

#include <stdint.h>
#include <stddef.h>

/* Returns malloc'd buffer of encrypted bytes (caller frees), or NULL on error. */
uint8_t *gd_e2ee_encrypt_bytes(
    const uint8_t *plain, size_t plain_len,
    const char *passphrase, size_t pass_len,
    size_t *out_len
);

/* Returns malloc'd buffer of decrypted bytes (caller frees), or NULL on bad magic/HMAC. */
uint8_t *gd_e2ee_decrypt_bytes(
    const uint8_t *blob, size_t blob_len,
    const char *passphrase, size_t pass_len,
    size_t *out_len
);

/* String form: "GDE1:<base64>". Returns malloc'd NUL-terminated string, or NULL. */
char *gd_e2ee_encrypt_text(
    const char *plain, size_t plain_len,
    const char *passphrase, size_t pass_len
);

/* Decrypts "GDE1:<base64>". Returns malloc'd NUL-terminated string, or NULL on error. */
char *gd_e2ee_decrypt_text(
    const char *enc_str, size_t enc_len,
    const char *passphrase, size_t pass_len,
    size_t *out_len
);

/* File helpers: encrypts src_path -> dst_path, or decrypts src_path -> dst_path. Returns 1 on success. */
int gd_e2ee_encrypt_file(const char *src_path, const char *dst_path, const char *pass, size_t pass_len);
int gd_e2ee_decrypt_file_if_encrypted(const char *path, const char *pass, size_t pass_len);

#endif /* GOOSEDIARY_CRYPTO_H */
