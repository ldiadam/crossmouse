#ifndef CROSSMOUSE_CRYPTO_H
#define CROSSMOUSE_CRYPTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CM_NONCE_LEN 16
#define CM_KEY_LEN   32
#define CM_MAC_LEN   16 /* 128-bit truncated HMAC-SHA256 */

typedef struct {
    bool enabled;
    uint8_t tx_enc_key[CM_KEY_LEN];
    uint8_t tx_mac_key[CM_KEY_LEN];
    uint8_t rx_enc_key[CM_KEY_LEN];
    uint8_t rx_mac_key[CM_KEY_LEN];
    uint64_t tx_seq;
    uint64_t rx_seq;
} cm_crypto_ctx_t;

/* OS-native primitives (Windows CNG BCrypt / macOS CommonCrypto + Security) */
bool cm_crypto_random(uint8_t *buf, size_t len);
bool cm_crypto_hmac_sha256(const uint8_t *key, size_t key_len,
                           const uint8_t *data, size_t data_len,
                           uint8_t out[32]);
bool cm_crypto_aes256_ctr(const uint8_t key[CM_KEY_LEN],
                          uint64_t seq,
                          const uint8_t *in, uint8_t *out, size_t len);

/* Constant-time byte comparison */
bool cm_crypto_ct_equal(const uint8_t *a, const uint8_t *b, size_t len);

/* Derive directional session keys from PSK + both nonces */
bool cm_crypto_derive_session(cm_crypto_ctx_t *ctx,
                              const char *secret,
                              const uint8_t client_nonce[CM_NONCE_LEN],
                              const uint8_t master_nonce[CM_NONCE_LEN],
                              bool is_master);

/* Encrypt-then-MAC (AES-256-CTR + 128-bit HMAC-SHA256 over seq||ciphertext) */
bool cm_crypto_seal(cm_crypto_ctx_t *ctx,
                    const uint8_t *plain, size_t len,
                    uint8_t *cipher, uint8_t mac[CM_MAC_LEN]);

bool cm_crypto_open(cm_crypto_ctx_t *ctx,
                    const uint8_t *cipher, size_t len,
                    const uint8_t mac[CM_MAC_LEN],
                    uint8_t *plain);

#endif /* CROSSMOUSE_CRYPTO_H */
