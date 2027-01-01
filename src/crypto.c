#include "crypto.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonCryptor.h>
#include <CommonCrypto/CommonHMAC.h>
#include <Security/SecRandom.h>
#endif

bool cm_crypto_ct_equal(const uint8_t *a, const uint8_t *b, size_t len) {
    uint8_t diff = 0;
    for (size_t i = 0; i < len; i++) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0;
}

static void encode_be64(uint64_t v, uint8_t out[8]) {
    out[0] = (uint8_t)((v >> 56) & 0xFF);
    out[1] = (uint8_t)((v >> 48) & 0xFF);
    out[2] = (uint8_t)((v >> 40) & 0xFF);
    out[3] = (uint8_t)((v >> 32) & 0xFF);
    out[4] = (uint8_t)((v >> 24) & 0xFF);
    out[5] = (uint8_t)((v >> 16) & 0xFF);
    out[6] = (uint8_t)((v >> 8)  & 0xFF);
    out[7] = (uint8_t)(v & 0xFF);
}

#ifdef _WIN32

bool cm_crypto_random(uint8_t *buf, size_t len) {
    if (!buf || len == 0) return false;
    return BCryptGenRandom(NULL, buf, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

bool cm_crypto_hmac_sha256(const uint8_t *key, size_t key_len,
                           const uint8_t *data, size_t data_len,
                           uint8_t out[32]) {
    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_HASH_HANDLE hHash = NULL;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, NULL,
                                    BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0) {
        return false;
    }

    if (BCryptCreateHash(hAlg, &hHash, NULL, 0, (PUCHAR)key, (ULONG)key_len, 0) == 0) {
        if (BCryptHashData(hHash, (PUCHAR)data, (ULONG)data_len, 0) == 0 &&
            BCryptFinishHash(hHash, out, 32, 0) == 0) {
            ok = true;
        }
        BCryptDestroyHash(hHash);
    }
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return ok;
}

bool cm_crypto_aes256_ctr(const uint8_t key[CM_KEY_LEN],
                          uint64_t seq,
                          const uint8_t *in, uint8_t *out, size_t len) {
    if (len == 0) return true;
    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_KEY_HANDLE hKey = NULL;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, NULL, 0) != 0) {
        return false;
    }
    if (BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE,
                          (PUCHAR)BCRYPT_CHAIN_MODE_ECB,
                          (ULONG)sizeof(BCRYPT_CHAIN_MODE_ECB), 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return false;
    }
    if (BCryptGenerateSymmetricKey(hAlg, &hKey, NULL, 0, (PUCHAR)key, CM_KEY_LEN, 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return false;
    }

    ok = true;
    uint8_t ctr[16];
    uint8_t stream[16];
    uint64_t blk_idx = 0;
    size_t pos = 0;

    while (pos < len) {
        encode_be64(seq, ctr);
        encode_be64(blk_idx++, ctr + 8);
        ULONG out_len = 0;
        if (BCryptEncrypt(hKey, ctr, 16, NULL, NULL, 0, stream, 16, &out_len, 0) != 0 ||
            out_len != 16) {
            ok = false;
            break;
        }
        size_t chunk = len - pos;
        if (chunk > 16) chunk = 16;
        for (size_t i = 0; i < chunk; i++) {
            out[pos + i] = (uint8_t)(in[pos + i] ^ stream[i]);
        }
        pos += chunk;
    }

    BCryptDestroyKey(hKey);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return ok;
}

#elif defined(__APPLE__)

bool cm_crypto_random(uint8_t *buf, size_t len) {
    if (!buf || len == 0) return false;
    return SecRandomCopyBytes(kSecRandomDefault, len, buf) == errSecSuccess;
}

bool cm_crypto_hmac_sha256(const uint8_t *key, size_t key_len,
                           const uint8_t *data, size_t data_len,
                           uint8_t out[32]) {
    CCHmac(kCCHmacAlgSHA256, key, key_len, data, data_len, out);
    return true;
}

bool cm_crypto_aes256_ctr(const uint8_t key[CM_KEY_LEN],
                          uint64_t seq,
                          const uint8_t *in, uint8_t *out, size_t len) {
    if (len == 0) return true;
    uint8_t ctr[16];
    uint8_t stream[16];
    uint64_t blk_idx = 0;
    size_t pos = 0;

    while (pos < len) {
        encode_be64(seq, ctr);
        encode_be64(blk_idx++, ctr + 8);
        size_t out_len = 0;
        CCCryptorStatus st = CCCrypt(
            kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode,
            key, CM_KEY_LEN, NULL,
            ctr, 16, stream, 16, &out_len);
        if (st != kCCSuccess || out_len != 16) {
            return false;
        }
        size_t chunk = len - pos;
        if (chunk > 16) chunk = 16;
        for (size_t i = 0; i < chunk; i++) {
            out[pos + i] = (uint8_t)(in[pos + i] ^ stream[i]);
        }
        pos += chunk;
    }
    return true;
}

#endif

static bool derive_key(const uint8_t *psk, size_t psk_len,
                       const char *label,
                       const uint8_t c_nonce[CM_NONCE_LEN],
                       const uint8_t m_nonce[CM_NONCE_LEN],
                       uint8_t out[CM_KEY_LEN]) {
    uint8_t msg[64];
    size_t llen = strlen(label);
    if (llen + 2 * CM_NONCE_LEN > sizeof(msg)) return false;
    memcpy(msg, label, llen);
    memcpy(msg + llen, c_nonce, CM_NONCE_LEN);
    memcpy(msg + llen + CM_NONCE_LEN, m_nonce, CM_NONCE_LEN);
    return cm_crypto_hmac_sha256(psk, psk_len, msg, llen + 2 * CM_NONCE_LEN, out);
}

bool cm_crypto_derive_session(cm_crypto_ctx_t *ctx,
                              const char *secret,
                              const uint8_t client_nonce[CM_NONCE_LEN],
                              const uint8_t master_nonce[CM_NONCE_LEN],
                              bool is_master) {
    if (!ctx || !secret) return false;
    memset(ctx, 0, sizeof(*ctx));

    const uint8_t *psk = (const uint8_t *)secret;
    size_t psk_len = strlen(secret);
    if (psk_len == 0) {
        psk = (const uint8_t *)"crossmouse";
        psk_len = 10;
    }

    uint8_t c2m_enc[CM_KEY_LEN], c2m_mac[CM_KEY_LEN];
    uint8_t m2c_enc[CM_KEY_LEN], m2c_mac[CM_KEY_LEN];

    if (!derive_key(psk, psk_len, "CM2-ENC-C2M", client_nonce, master_nonce, c2m_enc) ||
        !derive_key(psk, psk_len, "CM2-MAC-C2M", client_nonce, master_nonce, c2m_mac) ||
        !derive_key(psk, psk_len, "CM2-ENC-M2C", client_nonce, master_nonce, m2c_enc) ||
        !derive_key(psk, psk_len, "CM2-MAC-M2C", client_nonce, master_nonce, m2c_mac)) {
        return false;
    }

    if (is_master) {
        memcpy(ctx->tx_enc_key, m2c_enc, CM_KEY_LEN);
        memcpy(ctx->tx_mac_key, m2c_mac, CM_KEY_LEN);
        memcpy(ctx->rx_enc_key, c2m_enc, CM_KEY_LEN);
        memcpy(ctx->rx_mac_key, c2m_mac, CM_KEY_LEN);
    } else {
        memcpy(ctx->tx_enc_key, c2m_enc, CM_KEY_LEN);
        memcpy(ctx->tx_mac_key, c2m_mac, CM_KEY_LEN);
        memcpy(ctx->rx_enc_key, m2c_enc, CM_KEY_LEN);
        memcpy(ctx->rx_mac_key, m2c_mac, CM_KEY_LEN);
    }

    ctx->tx_seq = 1;
    ctx->rx_seq = 1;
    ctx->enabled = true;
    return true;
}

static bool compute_record_mac(const uint8_t mac_key[CM_KEY_LEN],
                               uint64_t seq,
                               const uint8_t *cipher, size_t len,
                               uint8_t out_mac[CM_MAC_LEN]) {
    uint8_t stack_buf[256];
    uint8_t *buf = stack_buf;
    size_t total = 8 + len;
    if (total > sizeof(stack_buf)) {
        buf = (uint8_t *)malloc(total);
        if (!buf) return false;
    }
    encode_be64(seq, buf);
    if (len > 0) memcpy(buf + 8, cipher, len);

    uint8_t full_mac[32];
    bool ok = cm_crypto_hmac_sha256(mac_key, CM_KEY_LEN, buf, total, full_mac);
    if (buf != stack_buf) free(buf);
    if (!ok) return false;
    memcpy(out_mac, full_mac, CM_MAC_LEN);
    return true;
}

bool cm_crypto_seal(cm_crypto_ctx_t *ctx,
                    const uint8_t *plain, size_t len,
                    uint8_t *cipher, uint8_t mac[CM_MAC_LEN]) {
    if (!ctx || !ctx->enabled) return false;
    uint64_t seq = ctx->tx_seq++;
    if (!cm_crypto_aes256_ctr(ctx->tx_enc_key, seq, plain, cipher, len)) {
        return false;
    }
    return compute_record_mac(ctx->tx_mac_key, seq, cipher, len, mac);
}

bool cm_crypto_open(cm_crypto_ctx_t *ctx,
                    const uint8_t *cipher, size_t len,
                    const uint8_t mac[CM_MAC_LEN],
                    uint8_t *plain) {
    if (!ctx || !ctx->enabled) return false;
    uint64_t seq = ctx->rx_seq++;
    uint8_t expected[CM_MAC_LEN];
    if (!compute_record_mac(ctx->rx_mac_key, seq, cipher, len, expected)) {
        return false;
    }
    if (!cm_crypto_ct_equal(expected, mac, CM_MAC_LEN)) {
        return false;
    }
    return cm_crypto_aes256_ctr(ctx->rx_enc_key, seq, cipher, plain, len);
}
