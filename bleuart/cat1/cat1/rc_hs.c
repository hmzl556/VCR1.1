/**
 * @file rc_hs.c
 * @brief RC-HS1 绑定握手实现：XTEA-32cycles、nonce 派生、应答校验、KCV
 *
 * 资源：8 把密钥 128 B（const，进 Flash）、RNG/去重环约 100 B RAM、
 *       核心代码约 200 行，无查表、无动态内存。
 */
#include "rc_hs.h"
#include <string.h>

#define RC_HS_ROUNDS      32u
#define RC_HS_DELTA       0x9E3779B9u
#define RCHS_DUP_SLOTS    4u   /* 去重环槽位（32 位指纹，省 RAM） */
#define RCHS_NONCE_TRIES  16u

/* 8 把候选密钥：与模组侧 rchs_ref_with_keys.c 的 RC_HS_KEY_BYTES 逐字节一致 */
static const uint8_t k_rchs_keys[RCHS_KEY_ID_MAX][RCHS_KEY_LEN] = {
    { 0x4B, 0x51, 0x58, 0xD7, 0x66, 0x11, 0x05, 0x32,
      0xE0, 0x94, 0x7D, 0x57, 0xB8, 0xA7, 0xF3, 0x97 },
    { 0x29, 0x46, 0x80, 0xD6, 0xFA, 0x32, 0xF2, 0x14,
      0x4B, 0xE4, 0xBF, 0xD6, 0x75, 0xB5, 0x10, 0x91 },
    { 0xC7, 0xA9, 0xB3, 0x10, 0x7C, 0xE5, 0x37, 0x37,
      0x2C, 0x6F, 0xB0, 0xA8, 0x0F, 0xBF, 0xC2, 0xB4 },
    { 0x27, 0xD4, 0x96, 0x6F, 0xFB, 0x1D, 0x20, 0xC8,
      0x6F, 0x68, 0x7E, 0x86, 0xAE, 0x4A, 0x42, 0x73 },
    { 0x91, 0xD4, 0x8A, 0xCC, 0x14, 0x7A, 0xB6, 0xB7,
      0xF7, 0xAA, 0x12, 0x51, 0xC6, 0x01, 0xB2, 0x6F },
    { 0x50, 0xF9, 0x55, 0x9B, 0x73, 0x3F, 0x0E, 0x38,
      0xE3, 0x99, 0x9B, 0xDA, 0xD3, 0xC7, 0x81, 0x50 },
    { 0xA9, 0x6A, 0xA3, 0x0A, 0x8F, 0x14, 0x67, 0xDD,
      0x8E, 0x2D, 0xBF, 0x7C, 0xFE, 0xA0, 0x61, 0x9D },
    { 0xB6, 0x4B, 0x29, 0xC4, 0x17, 0xF7, 0x7F, 0xF5,
      0xB1, 0x1A, 0x1D, 0xA5, 0xD4, 0xB9, 0x37, 0xC9 },
};

/* 联调测试密钥：ASCII "RCHS-TEST-KEY-01"，仅 RCHS_ALLOW_TEST_KEY=1 时可用 */
static const uint8_t k_rchs_test_key[RCHS_KEY_LEN] = {
    0x52, 0x43, 0x48, 0x53, 0x2D, 0x54, 0x45, 0x53,
    0x54, 0x2D, 0x4B, 0x45, 0x59, 0x2D, 0x30, 0x31,
};

static uint32_t s_rng[4];
static uint32_t s_ctr;
static uint32_t s_last_hash[RCHS_DUP_SLOTS];   /* 只存 nonce 的 32 位指纹，省 RAM */
static uint8_t  s_last_pos;
static uint8_t  s_last_cnt;

/* ------------------------- 基础工具 ------------------------- */

static uint32_t rc_hs_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void rc_hs_put_be32(uint8_t *p, uint32_t w)
{
    p[0] = (uint8_t)(w >> 24);
    p[1] = (uint8_t)(w >> 16);
    p[2] = (uint8_t)(w >> 8);
    p[3] = (uint8_t)w;
}

static void rc_hs_xtea(uint32_t v[2], const uint32_t k[4])
{
    uint32_t v0 = v[0];
    uint32_t v1 = v[1];
    uint32_t sum = 0u;
    uint32_t i;

    for (i = 0u; i < RC_HS_ROUNDS; i++) {
        v0 += (((v1 << 4) ^ (v1 >> 5)) + v1) ^ (sum + k[sum & 3u]);
        sum += RC_HS_DELTA;
        v1 += (((v0 << 4) ^ (v0 >> 5)) + v0) ^ (sum + k[(sum >> 11) & 3u]);
    }
    v[0] = v0;
    v[1] = v1;
}

void rc_hs_encrypt_block(const uint8_t key[RCHS_KEY_LEN], uint8_t blk[RCHS_RESP_LEN])
{
    uint32_t k[4];
    uint32_t v[2];
    uint8_t i;

    if (key == NULL || blk == NULL) {
        return;
    }
    for (i = 0u; i < 4u; i++) {
        k[i] = rc_hs_be32(key + 4u * i);
    }
    v[0] = rc_hs_be32(blk);
    v[1] = rc_hs_be32(blk + 4);

    rc_hs_xtea(v, k);

    rc_hs_put_be32(blk, v[0]);
    rc_hs_put_be32(blk + 4, v[1]);
}

/* ------------------------- 密钥选择 ------------------------- */

static const uint8_t *rc_hs_key(uint8_t idx)
{
    if (idx == RCHS_TEST_KEY_ID) {
        return (RCHS_ALLOW_TEST_KEY != 0u) ? k_rchs_test_key : NULL;
    }
    if (idx < 1u || idx > RCHS_KEY_ID_MAX) {
        return NULL;
    }
    if (idx != (uint8_t)RCHS_KEY_ID) {
        return NULL;            /* 只认本机编译进去的那一把 */
    }
    return k_rchs_keys[idx - 1u];
}

/** nonce 派生用的密钥：优先本机生产密钥，退化到测试密钥（保证总能出一个数） */
static const uint8_t *rc_hs_nonce_key(void)
{
    const uint8_t *k = rc_hs_key((uint8_t)RCHS_KEY_ID);

    return (k != NULL) ? k : k_rchs_test_key;
}

uint8_t rc_hs_key_active(uint8_t idx)
{
    return (rc_hs_key(idx) != NULL) ? 1u : 0u;
}

/* ------------------------- RNG / nonce ------------------------- */

void rc_hs_init(void)
{
    s_rng[0] = 0x12345678u;
    s_rng[1] = 0x9E3779B9u;
    s_rng[2] = 0x0BADF00Du;
    s_rng[3] = 0x5A5A5A5Au;
    s_ctr = 0u;
    s_last_pos = 0u;
    s_last_cnt = 0u;
    memset(s_last_hash, 0, sizeof(s_last_hash));
}

void rc_hs_seed(uint32_t seed)
{
    uint32_t i;

    for (i = 0u; i < 4u; i++) {
        seed = seed * 1664525u + 1013904223u;   /* 线性同余先散开 */
        s_rng[i] ^= seed;
    }
    if ((s_rng[0] | s_rng[1] | s_rng[2] | s_rng[3]) == 0u) {
        s_rng[0] = 0x12345678u;
    }
}

static void rc_hs_rng_step(void)
{
    uint32_t t = s_rng[0] ^ (s_rng[0] << 11);

    s_rng[0] = s_rng[1];
    s_rng[1] = s_rng[2];
    s_rng[2] = s_rng[3];
    s_rng[3] = (s_rng[3] ^ (s_rng[3] >> 19)) ^ (t ^ (t >> 8));
}

/** nonce 的 32 位指纹（FNV-1a）：只用于"最近 N 个不重复"判断 */
static uint32_t rc_hs_nonce_hash(const uint8_t n[RCHS_NONCE_LEN])
{
    uint32_t h = 2166136261u;
    uint8_t i;

    for (i = 0u; i < RCHS_NONCE_LEN; i++) {
        h ^= (uint32_t)n[i];
        h *= 16777619u;
    }
    return h;
}

static uint8_t rc_hs_nonce_seen(const uint8_t n[RCHS_NONCE_LEN])
{
    uint32_t h = rc_hs_nonce_hash(n);
    uint8_t i;

    for (i = 0u; i < s_last_cnt; i++) {
        if (s_last_hash[i] == h) {
            return 1u;
        }
    }
    return 0u;
}

static void rc_hs_nonce_remember(const uint8_t n[RCHS_NONCE_LEN])
{
    s_last_hash[s_last_pos] = rc_hs_nonce_hash(n);
    s_last_pos = (uint8_t)((s_last_pos + 1u) % RCHS_DUP_SLOTS);
    if (s_last_cnt < RCHS_DUP_SLOTS) {
        s_last_cnt++;
    }
}

static uint8_t rc_hs_is_zero(const uint8_t *p, uint8_t len)
{
    uint8_t acc = 0u;
    uint8_t i;

    for (i = 0u; i < len; i++) {
        acc |= p[i];
    }
    return (acc == 0u) ? 1u : 0u;
}

void rc_hs_nonce(uint8_t out[RCHS_NONCE_LEN])
{
    uint8_t blk[RCHS_NONCE_LEN];
    uint8_t tries;

    if (out == NULL) {
        return;
    }
    for (tries = 0u; tries < RCHS_NONCE_TRIES; tries++) {
        rc_hs_rng_step();
        rc_hs_put_be32(blk, s_ctr);
        s_ctr++;
        rc_hs_put_be32(blk + 4, s_rng[0]);

        rc_hs_encrypt_block(rc_hs_nonce_key(), blk);

        if (rc_hs_is_zero(blk, RCHS_NONCE_LEN) || rc_hs_nonce_seen(blk)) {
            continue;
        }
        rc_hs_nonce_remember(blk);
        memcpy(out, blk, RCHS_NONCE_LEN);
        return;
    }
    /* 理论不可达：去重环满且连续撞车时，仍给出一个非零值 */
    if (rc_hs_is_zero(blk, RCHS_NONCE_LEN)) {
        blk[0] = 1u;
    }
    memcpy(out, blk, RCHS_NONCE_LEN);
}

/* ------------------------- 应答 / 校验 ------------------------- */

uint8_t rc_hs_response(uint8_t idx, const uint8_t nonce[RCHS_NONCE_LEN],
                       uint8_t out[RCHS_RESP_LEN])
{
    const uint8_t *key = rc_hs_key(idx);

    if (key == NULL || nonce == NULL || out == NULL) {
        return 0u;
    }
    memcpy(out, nonce, RCHS_RESP_LEN);
    rc_hs_encrypt_block(key, out);
    return 1u;
}

void rc_hs_fold(const uint8_t resp[RCHS_RESP_LEN])
{
    if (resp == NULL) {
        return;
    }
    s_rng[0] ^= rc_hs_be32(resp);
    s_rng[1] ^= rc_hs_be32(resp + 4);
    s_rng[2] ^= s_ctr;
    s_rng[3] ^= (uint32_t)(resp[0] ^ resp[7]) * 0x9E3779B9u;
    rc_hs_rng_step();
}

uint8_t rc_hs_verify(uint8_t idx, const uint8_t nonce[RCHS_NONCE_LEN],
                     const uint8_t resp[RCHS_RESP_LEN])
{
    uint8_t calc[RCHS_RESP_LEN];
    uint8_t diff = 0u;
    uint8_t i;

    if (resp == NULL || rc_hs_response(idx, nonce, calc) == 0u) {
        return 0u;
    }
    for (i = 0u; i < RCHS_RESP_LEN; i++) {
        diff |= (uint8_t)(calc[i] ^ resp[i]);
    }
    if (diff != 0u) {
        return 0u;
    }
    rc_hs_fold(resp);
    return 1u;
}

uint8_t rc_hs_kcv(uint8_t idx, uint8_t out[RCHS_KCV_LEN])
{
    uint8_t blk[RCHS_RESP_LEN];

    if (out == NULL) {
        return 0u;
    }
    memset(blk, 0, sizeof(blk));
    if (rc_hs_response(idx, blk, blk) == 0u) {
        return 0u;
    }
    memcpy(out, blk, RCHS_KCV_LEN);
    return 1u;
}

/* ------------------------- 复位原因与锁定 ------------------------- */

static uint8_t  s_prev_auth_reset;
static uint8_t  s_retry_req;
static uint32_t s_lock_retry_ms;
static uint8_t s_locked;

void rc_hs_note_reset(uint8_t sw_auth_reset)
{
    s_prev_auth_reset = (sw_auth_reset != 0u) ? 1u : 0u;
    s_locked = 0u;
}

uint8_t rc_hs_auth_fail_action(void)
{
    return (s_prev_auth_reset != 0u) ? RC_HS_ACTION_LOCK : RC_HS_ACTION_RESET;
}

void rc_hs_lock(void)
{
    s_locked = 1u;
}

void rc_hs_unlock(void)
{
    s_locked = 0u;
}

uint8_t rc_hs_is_locked(void)
{
    return s_locked;
}

uint8_t rc_hs_request_lock_retry(uint32_t now_ms)
{
    if (s_locked == 0u) {
        return 0u;
    }
    if (s_lock_retry_ms != 0u &&
        (uint32_t)(now_ms - s_lock_retry_ms) < (RCHS_LOCK_RETRY_BACKOFF_S * 1000u)) {
        return 0u;
    }
    s_lock_retry_ms = (now_ms != 0u) ? now_ms : 1u;
    s_retry_req = 1u;
    return 1u;
}

uint8_t rc_hs_take_lock_retry(void)
{
    uint8_t r = s_retry_req;

    s_retry_req = 0u;
    return r;
}

/* ------------------------- hex ------------------------- */

static int rc_hs_hex_val(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

int rc_hs_hex_decode(const char *hex, uint8_t *out, uint16_t out_cap)
{
    uint16_t n = 0u;

    if (hex == NULL || out == NULL) {
        return -1;
    }
    while (hex[0] != '\0' && hex[1] != '\0') {
        int hi = rc_hs_hex_val(hex[0]);
        int lo = rc_hs_hex_val(hex[1]);

        if (hi < 0 || lo < 0 || n >= out_cap) {
            return -1;
        }
        out[n++] = (uint8_t)((hi << 4) | lo);
        hex += 2;
    }
    if (hex[0] != '\0') {
        return -1;              /* 奇数个字符 */
    }
    return (int)n;
}

void rc_hs_hex_encode(const uint8_t *in, uint16_t len, char *out)
{
    static const char tab[] = "0123456789ABCDEF";
    uint16_t i;

    if (in == NULL || out == NULL) {
        return;
    }
    for (i = 0u; i < len; i++) {
        out[2u * i] = tab[in[i] >> 4];
        out[2u * i + 1u] = tab[in[i] & 0x0Fu];
    }
    out[2u * len] = '\0';
}
