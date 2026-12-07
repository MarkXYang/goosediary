/*
 * goosediary - Pure C End-to-End Encryption (GDE1)
 * PBKDF2-HMAC-SHA256 + AES-256-CTR + Encrypt-then-MAC HMAC-SHA256 + Base64
 * Zero external crypto library dependencies.
 */

#define _POSIX_C_SOURCE 200809L
#include "diary_crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* ---- SHA-256 (FIPS 180-4) ---- */
typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} c_sha256_t;

static const uint32_t C_SHA256_K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static inline uint32_t c_rotr32(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

static void c_sha256_transform(c_sha256_t *ctx, const uint8_t d[64]) {
    uint32_t m[64];
    for (int i = 0, j = 0; i < 16; ++i, j += 4)
        m[i] = ((uint32_t)d[j] << 24) | ((uint32_t)d[j+1] << 16) | ((uint32_t)d[j+2] << 8) | d[j+3];
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = c_rotr32(m[i-15], 7) ^ c_rotr32(m[i-15], 18) ^ (m[i-15] >> 3);
        uint32_t s1 = c_rotr32(m[i-2], 17) ^ c_rotr32(m[i-2], 19) ^ (m[i-2] >> 10);
        m[i] = m[i-16] + s0 + m[i-7] + s1;
    }
    uint32_t a=ctx->state[0], b=ctx->state[1], c=ctx->state[2], d0=ctx->state[3];
    uint32_t e=ctx->state[4], f=ctx->state[5], g=ctx->state[6], h=ctx->state[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = c_rotr32(e, 6) ^ c_rotr32(e, 11) ^ c_rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + C_SHA256_K[i] + m[i];
        uint32_t S0 = c_rotr32(a, 2) ^ c_rotr32(a, 13) ^ c_rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h=g; g=f; f=e; e=d0+t1; d0=c; c=b; b=a; a=t1+t2;
    }
    ctx->state[0]+=a; ctx->state[1]+=b; ctx->state[2]+=c; ctx->state[3]+=d0;
    ctx->state[4]+=e; ctx->state[5]+=f; ctx->state[6]+=g; ctx->state[7]+=h;
}

static void c_sha256_init(c_sha256_t *ctx) {
    ctx->datalen = 0; ctx->bitlen = 0;
    ctx->state[0]=0x6a09e667; ctx->state[1]=0xbb67ae85; ctx->state[2]=0x3c6ef372; ctx->state[3]=0xa54ff53a;
    ctx->state[4]=0x510e527f; ctx->state[5]=0x9b05688c; ctx->state[6]=0x1f83d9ab; ctx->state[7]=0x5be0cd19;
}

static void c_sha256_update(c_sha256_t *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            c_sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void c_sha256_final(c_sha256_t *ctx, uint8_t out[32]) {
    size_t i = ctx->datalen;
    ctx->bitlen += ctx->datalen * 8;
    ctx->data[i++] = 0x80;
    if (i > 56) {
        while (i < 64) ctx->data[i++] = 0;
        c_sha256_transform(ctx, ctx->data);
        i = 0;
    }
    while (i < 56) ctx->data[i++] = 0;
    for (int j = 7; j >= 0; --j) ctx->data[56 + (7 - j)] = (uint8_t)((ctx->bitlen >> (j * 8)) & 0xff);
    c_sha256_transform(ctx, ctx->data);
    for (int k = 0; k < 8; ++k) {
        out[k*4]   = (uint8_t)((ctx->state[k] >> 24) & 0xff);
        out[k*4+1] = (uint8_t)((ctx->state[k] >> 16) & 0xff);
        out[k*4+2] = (uint8_t)((ctx->state[k] >> 8)  & 0xff);
        out[k*4+3] = (uint8_t)(ctx->state[k] & 0xff);
    }
}

/* ---- HMAC-SHA256 ---- */
static void hmac_sha256(const uint8_t *key, size_t key_len, const uint8_t *msg, size_t msg_len, uint8_t out[32]) {
    uint8_t k_pad[64];
    memset(k_pad, 0, 64);
    if (key_len > 64) {
        c_sha256_t s; c_sha256_init(&s); c_sha256_update(&s, key, key_len); c_sha256_final(&s, k_pad);
    } else {
        memcpy(k_pad, key, key_len);
    }
    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; ++i) { ipad[i] = k_pad[i] ^ 0x36; opad[i] = k_pad[i] ^ 0x5c; }
    uint8_t inner[32];
    c_sha256_t s;
    c_sha256_init(&s); c_sha256_update(&s, ipad, 64); c_sha256_update(&s, msg, msg_len); c_sha256_final(&s, inner);
    c_sha256_init(&s); c_sha256_update(&s, opad, 64); c_sha256_update(&s, inner, 32); c_sha256_final(&s, out);
}

/* ---- PBKDF2-HMAC-SHA256 (64 bytes -> 32B K_enc + 32B K_mac) ---- */
static void pbkdf2_hmac_sha256_64(const char *pass, size_t pass_len, uint8_t dk[64]) {
    static const char SALT[] = "goosediary-e2ee-v1";
    const size_t salt_len = sizeof(SALT) - 1;
    const uint32_t iters = 100000;

    for (uint32_t block = 1; block <= 2; ++block) {
        uint8_t salt_blk[64];
        memcpy(salt_blk, SALT, salt_len);
        salt_blk[salt_len]     = (uint8_t)((block >> 24) & 0xff);
        salt_blk[salt_len + 1] = (uint8_t)((block >> 16) & 0xff);
        salt_blk[salt_len + 2] = (uint8_t)((block >> 8)  & 0xff);
        salt_blk[salt_len + 3] = (uint8_t)(block & 0xff);

        uint8_t u[32], t[32];
        hmac_sha256((const uint8_t *)pass, pass_len, salt_blk, salt_len + 4, u);
        memcpy(t, u, 32);
        for (uint32_t i = 1; i < iters; ++i) {
            hmac_sha256((const uint8_t *)pass, pass_len, u, 32, u);
            for (int j = 0; j < 32; ++j) t[j] ^= u[j];
        }
        memcpy(dk + (block - 1) * 32, t, 32);
    }
}

/* Cache derived key for repeated calls within one CLI/GUI sync run */
static char g_cached_pass[256] = {0};
static size_t g_cached_pass_len = 0;
static uint8_t g_cached_dk[64];
static int g_has_cached_dk = 0;

static void derive_keys(const char *pass, size_t pass_len, uint8_t k_enc[32], uint8_t k_mac[32]) {
    if (g_has_cached_dk && pass_len == g_cached_pass_len &&
        pass_len < sizeof(g_cached_pass) && memcmp(pass, g_cached_pass, pass_len) == 0) {
        memcpy(k_enc, g_cached_dk, 32);
        memcpy(k_mac, g_cached_dk + 32, 32);
        return;
    }
    uint8_t dk[64];
    pbkdf2_hmac_sha256_64(pass, pass_len, dk);
    memcpy(k_enc, dk, 32);
    memcpy(k_mac, dk + 32, 32);
    if (pass_len < sizeof(g_cached_pass)) {
        memcpy(g_cached_pass, pass, pass_len);
        g_cached_pass_len = pass_len;
        memcpy(g_cached_dk, dk, 64);
        g_has_cached_dk = 1;
    }
}

/* ---- AES-256 (FIPS 197) + CTR Mode ---- */
static const uint8_t AES_SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static const uint8_t AES_RCON[8] = { 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40 };

static inline uint8_t xtime(uint8_t x) { return (uint8_t)((x << 1) ^ (((x >> 7) & 1) * 0x1b)); }

static void aes256_expand_key(const uint8_t key[32], uint8_t rk[240]) {
    memcpy(rk, key, 32);
    for (int i = 8; i < 60; ++i) {
        uint8_t t[4];
        memcpy(t, rk + (i - 1) * 4, 4);
        if (i % 8 == 0) {
            uint8_t tmp = t[0];
            t[0] = AES_SBOX[t[1]] ^ AES_RCON[i / 8];
            t[1] = AES_SBOX[t[2]];
            t[2] = AES_SBOX[t[3]];
            t[3] = AES_SBOX[tmp];
        } else if (i % 8 == 4) {
            for (int j = 0; j < 4; ++j) t[j] = AES_SBOX[t[j]];
        }
        for (int j = 0; j < 4; ++j) rk[i * 4 + j] = rk[(i - 8) * 4 + j] ^ t[j];
    }
}

static void aes256_encrypt_block(const uint8_t rk[240], const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16];
    for (int i = 0; i < 16; ++i) s[i] = in[i] ^ rk[i];
    for (int r = 1; r <= 14; ++r) {
        for (int i = 0; i < 16; ++i) s[i] = AES_SBOX[s[i]];
        /* ShiftRows */
        uint8_t t;
        t = s[1];  s[1]  = s[5];  s[5]  = s[9];  s[9]  = s[13]; s[13] = t;
        t = s[2];  s[2]  = s[10]; s[10] = t;     t = s[6]; s[6] = s[14]; s[14] = t;
        t = s[15]; s[15] = s[11]; s[11] = s[7];  s[7]  = s[3];  s[3]  = t;
        if (r < 14) {
            /* MixColumns */
            for (int c = 0; c < 4; ++c) {
                int idx = c * 4;
                uint8_t a = s[idx], b = s[idx+1], c0 = s[idx+2], d = s[idx+3];
                uint8_t u = a ^ b ^ c0 ^ d;
                s[idx]   ^= u ^ xtime(a ^ b);
                s[idx+1] ^= u ^ xtime(b ^ c0);
                s[idx+2] ^= u ^ xtime(c0 ^ d);
                s[idx+3] ^= u ^ xtime(d ^ a);
            }
        }
        const uint8_t *k = rk + r * 16;
        for (int i = 0; i < 16; ++i) s[i] ^= k[i];
    }
    memcpy(out, s, 16);
}

static void aes256_ctr_xor(const uint8_t key[32], const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len) {
    uint8_t rk[240];
    aes256_expand_key(key, rk);
    uint8_t ctr[16], ks[16];
    memcpy(ctr, iv, 16);
    size_t off = 0;
    while (off < len) {
        aes256_encrypt_block(rk, ctr, ks);
        size_t chunk = (len - off < 16) ? (len - off) : 16;
        for (size_t i = 0; i < chunk; ++i) out[off + i] = in[off + i] ^ ks[i];
        off += chunk;
        /* Big-endian increment 128-bit counter (matches Java AES/CTR/NoPadding) */
        for (int i = 15; i >= 0; --i) {
            if (++ctr[i] != 0) break;
        }
    }
}

/* ---- CSPRNG ---- */
static void fill_random(uint8_t *buf, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb");
    if (f && fread(buf, 1, n, f) == n) {
        fclose(f);
        return;
    }
    if (f) fclose(f);
    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    for (size_t i = 0; i < n; ++i) buf[i] = (uint8_t)(rand() & 0xff);
}

/* ---- Constant-time compare ---- */
static int ct_equal(const uint8_t *a, const uint8_t *b, size_t n) {
    uint8_t diff = 0;
    for (size_t i = 0; i < n; ++i) diff |= a[i] ^ b[i];
    return diff == 0;
}

/* ---- Binary Encrypt / Decrypt ---- */
uint8_t *gd_e2ee_encrypt_bytes(
    const uint8_t *plain, size_t plain_len,
    const char *passphrase, size_t pass_len,
    size_t *out_len
) {
    size_t total = 4 + 16 + plain_len + 32;
    uint8_t *buf = (uint8_t *)malloc(total);
    if (!buf) return NULL;

    uint8_t k_enc[32], k_mac[32];
    derive_keys(passphrase, pass_len, k_enc, k_mac);

    memcpy(buf, "GDE1", 4);
    fill_random(buf + 4, 16);
    if (plain_len > 0) {
        aes256_ctr_xor(k_enc, buf + 4, plain, buf + 20, plain_len);
    }
    hmac_sha256(k_mac, 32, buf, 20 + plain_len, buf + 20 + plain_len);
    *out_len = total;
    return buf;
}

uint8_t *gd_e2ee_decrypt_bytes(
    const uint8_t *blob, size_t blob_len,
    const char *passphrase, size_t pass_len,
    size_t *out_len
) {
    if (!blob || blob_len < 52 || memcmp(blob, "GDE1", 4) != 0) return NULL;
    size_t cipher_len = blob_len - 52;

    uint8_t k_enc[32], k_mac[32], expected_tag[32];
    derive_keys(passphrase, pass_len, k_enc, k_mac);
    hmac_sha256(k_mac, 32, blob, 20 + cipher_len, expected_tag);
    if (!ct_equal(expected_tag, blob + 20 + cipher_len, 32)) return NULL;

    uint8_t *plain = (uint8_t *)malloc(cipher_len + 1);
    if (!plain) return NULL;
    if (cipher_len > 0) {
        aes256_ctr_xor(k_enc, blob + 4, blob + 20, plain, cipher_len);
    }
    plain[cipher_len] = '\0';
    *out_len = cipher_len;
    return plain;
}

/* ---- Base64 ---- */
static const char B64_ENC[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *b64_encode(const uint8_t *in, size_t len) {
    size_t olen = 4 * ((len + 2) / 3);
    char *out = (char *)malloc(olen + 1);
    if (!out) return NULL;
    size_t j = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = ((uint32_t)in[i] << 16)
                   | (i + 1 < len ? ((uint32_t)in[i + 1] << 8) : 0)
                   | (i + 2 < len ? (uint32_t)in[i + 2] : 0);
        out[j++] = B64_ENC[(v >> 18) & 63];
        out[j++] = B64_ENC[(v >> 12) & 63];
        out[j++] = (i + 1 < len) ? B64_ENC[(v >> 6) & 63] : '=';
        out[j++] = (i + 2 < len) ? B64_ENC[v & 63] : '=';
    }
    out[j] = '\0';
    return out;
}

static int b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static uint8_t *b64_decode(const char *in, size_t len, size_t *out_len) {
    if (len % 4 != 0) return NULL;
    size_t max_out = (len / 4) * 3;
    uint8_t *out = (uint8_t *)malloc(max_out + 1);
    if (!out) return NULL;
    size_t j = 0;
    for (size_t i = 0; i < len; i += 4) {
        int a = b64_val((unsigned char)in[i]);
        int b = b64_val((unsigned char)in[i + 1]);
        int c = (in[i + 2] == '=') ? 0 : b64_val((unsigned char)in[i + 2]);
        int d = (in[i + 3] == '=') ? 0 : b64_val((unsigned char)in[i + 3]);
        if (a < 0 || b < 0 || c < 0 || d < 0) { free(out); return NULL; }
        uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12) | ((uint32_t)c << 6) | (uint32_t)d;
        out[j++] = (uint8_t)((v >> 16) & 0xff);
        if (in[i + 2] != '=') out[j++] = (uint8_t)((v >> 8) & 0xff);
        if (in[i + 3] != '=') out[j++] = (uint8_t)(v & 0xff);
    }
    *out_len = j;
    return out;
}

/* ---- String Encrypt / Decrypt ("GDE1:<base64>") ---- */
char *gd_e2ee_encrypt_text(const char *plain, size_t plain_len, const char *passphrase, size_t pass_len) {
    size_t blen = 0;
    uint8_t *blob = gd_e2ee_encrypt_bytes((const uint8_t *)plain, plain_len, passphrase, pass_len, &blen);
    if (!blob) return NULL;
    char *b64 = b64_encode(blob, blen);
    free(blob);
    if (!b64) return NULL;
    size_t b64_len = strlen(b64);
    char *res = (char *)malloc(5 + b64_len + 1);
    if (!res) { free(b64); return NULL; }
    memcpy(res, "GDE1:", 5);
    memcpy(res + 5, b64, b64_len + 1);
    free(b64);
    return res;
}

char *gd_e2ee_decrypt_text(const char *enc_str, size_t enc_len, const char *passphrase, size_t pass_len, size_t *out_len) {
    if (!enc_str || enc_len < 5 || memcmp(enc_str, "GDE1:", 5) != 0) return NULL;
    size_t blen = 0;
    uint8_t *blob = b64_decode(enc_str + 5, enc_len - 5, &blen);
    if (!blob) return NULL;
    uint8_t *plain = gd_e2ee_decrypt_bytes(blob, blen, passphrase, pass_len, out_len);
    free(blob);
    return (char *)plain;
}

/* ---- File Encrypt / Decrypt ---- */
static uint8_t *read_all_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return NULL; }
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = (sz > 0) ? fread(buf, 1, (size_t)sz, f) : 0;
    fclose(f);
    *out_len = n;
    return buf;
}

int gd_e2ee_encrypt_file(const char *src_path, const char *dst_path, const char *pass, size_t pass_len) {
    size_t plen = 0;
    uint8_t *plain = read_all_file(src_path, &plen);
    if (!plain) return 0;
    size_t elen = 0;
    uint8_t *enc = gd_e2ee_encrypt_bytes(plain, plen, pass, pass_len, &elen);
    free(plain);
    if (!enc) return 0;
    FILE *out = fopen(dst_path, "wb");
    if (!out) { free(enc); return 0; }
    int ok = (fwrite(enc, 1, elen, out) == elen);
    fclose(out);
    free(enc);
    return ok;
}

int gd_e2ee_decrypt_file_if_encrypted(const char *path, const char *pass, size_t pass_len) {
    size_t blen = 0;
    uint8_t *blob = read_all_file(path, &blen);
    if (!blob) return 0;
    if (blen < 4 || memcmp(blob, "GDE1", 4) != 0) {
        free(blob);
        return 1; /* Plaintext file, leave as-is */
    }
    if (!pass || pass_len == 0) {
        free(blob);
        return 0; /* Encrypted file but no passphrase configured */
    }
    size_t plen = 0;
    uint8_t *plain = gd_e2ee_decrypt_bytes(blob, blen, pass, pass_len, &plen);
    free(blob);
    if (!plain) return 0; /* Wrong key or corrupted */
    FILE *out = fopen(path, "wb");
    if (!out) { free(plain); return 0; }
    int ok = (plen == 0 || fwrite(plain, 1, plen, out) == plen);
    fclose(out);
    free(plain);
    return ok;
}
