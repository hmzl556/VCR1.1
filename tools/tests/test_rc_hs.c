/*
 * test_rc_hs.c -- RC-HS1 握手算法层单元测试
 *
 * 覆盖：XTEA 官方向量、协议向量（测试密钥）、8 把生产密钥的 KCV 与应答、
 *       hex 编解码、nonce 非零/不重复、应答校验、idx 门禁、回灌
 *
 * 编译见 tools/test_rc_hs.py（gcc -std=c99 -Wall -Wextra -Werror）
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "rc_hs.h"

static void hex_to_block(const char *hex, uint8_t *out, uint16_t cap)
{
    int n = rc_hs_hex_decode(hex, out, cap);

    assert(n > 0);
    assert((uint16_t)n == cap);
}

static void expect_resp(uint8_t idx, const char *nonce_hex, const char *resp_hex)
{
    uint8_t nonce[RCHS_NONCE_LEN];
    uint8_t want[RCHS_RESP_LEN];
    uint8_t got[RCHS_RESP_LEN];
    char    got_hex[RCHS_RESP_HEX_LEN + 1u];

    hex_to_block(nonce_hex, nonce, sizeof(nonce));
    hex_to_block(resp_hex, want, sizeof(want));

    assert(rc_hs_response(idx, nonce, got) == 1u);
    rc_hs_hex_encode(got, RCHS_RESP_LEN, got_hex);
    if (memcmp(want, got, sizeof(got)) != 0) {
        printf("FAIL idx=%u nonce=%s got=%s want=%s\n", (unsigned)idx, nonce_hex, got_hex, resp_hex);
        assert(0);
    }
    assert(rc_hs_verify(idx, nonce, want) == 1u);
}

static void expect_kcv(uint8_t idx, const char *kcv_hex)
{
    uint8_t kcv[RCHS_KCV_LEN];
    uint8_t want[RCHS_KCV_LEN];
    char    got_hex[RCHS_KCV_HEX_LEN + 1u];

    hex_to_block(kcv_hex, want, sizeof(want));
    assert(rc_hs_kcv(idx, kcv) == 1u);
    rc_hs_hex_encode(kcv, RCHS_KCV_LEN, got_hex);
    if (memcmp(kcv, want, sizeof(kcv)) != 0) {
        printf("FAIL KCV idx=%u got=%s want=%s\n", (unsigned)idx, got_hex, kcv_hex);
        assert(0);
    }
}

int main(void)
{
    unsigned i;

    rc_hs_init();
    rc_hs_seed(0x01234567u);

    /* ---------- 1. XTEA 官方向量（算法本身） ---------- */
    {
        uint8_t key[RCHS_KEY_LEN];
        uint8_t blk[RCHS_RESP_LEN];
        uint8_t want[RCHS_RESP_LEN];

        hex_to_block("00000000000000000000000000000000", key, sizeof(key));
        hex_to_block("0000000000000000", blk, sizeof(blk));
        hex_to_block("DEE9D4D8F7131ED9", want, sizeof(want));
        rc_hs_encrypt_block(key, blk);
        assert(memcmp(blk, want, sizeof(blk)) == 0);

        hex_to_block("0123456789ABCDEF0123456789ABCDEF", key, sizeof(key));
        hex_to_block("0123456789ABCDEF", blk, sizeof(blk));
        hex_to_block("27E795E076B2B537", want, sizeof(want));
        rc_hs_encrypt_block(key, blk);
        assert(memcmp(blk, want, sizeof(blk)) == 0);
    }

    /* ---------- 2. 协议向量（idx=0 测试密钥 RCHS-TEST-KEY-01） ---------- */
    assert(rc_hs_key_active(RCHS_TEST_KEY_ID) == 1u);   /* 本测试以 RCHS_ALLOW_TEST_KEY=1 编译 */
    expect_resp(RCHS_TEST_KEY_ID, "0000000000000000", "50D38D93C8049961");
    expect_resp(RCHS_TEST_KEY_ID, "0102030405060708", "61AA3ADB1E6E9224");
    expect_resp(RCHS_TEST_KEY_ID, "FFFFFFFFFFFFFFFF", "BA809F9A860D83C7");
    expect_resp(RCHS_TEST_KEY_ID, "0011223344556677", "815A333B1F39EA7E");
    expect_resp(RCHS_TEST_KEY_ID, "A5A5A5A5A5A5A5A5", "ED3121A623B7DA73");
    expect_kcv(RCHS_TEST_KEY_ID, "50D38D93");

    /* ---------- 3. 8 把生产密钥：KCV 与两组应答（须与需求书 §7.3 一致） ---------- */
    {
        static const char *const kcv[8] = {
            "933EB2CC", "1E5C82DB", "F9E1B529", "202D5F38",
            "7F529EE3", "6E6193B6", "DD401252", "EFAB13D3"
        };
        static const char *const r0[8] = {
            "933EB2CC3E8A29A2", "1E5C82DB582C973E", "F9E1B529AE5D7187", "202D5F38996F99D8",
            "7F529EE32DC8F64E", "6E6193B6AF433640", "DD401252D50559E5", "EFAB13D3C82941FE"
        };
        static const char *const r1[8] = {
            "C2ABEE8BE41DA267", "4D7F52AC6C0B46A3", "137E9B7A3312A679", "4D55B44DD60B23D8",
            "3C00DD6403308214", "8FC48AD013508084", "1F040D6EA77DC602", "5D8A3C1B8DB70EE9"
        };

        /* 直接验证 8 张表的正确性：用 rc_hs_encrypt_block + 内部表不可见，
         * 因此走"只有当 idx == RCHS_KEY_ID 才可用"的路径无法覆盖全部 8 把。
         * 这里用 response 的通用入口不可行，改为：验证当前选中的那把；其余 7 把
         * 由 tools/test_rc_hs.py 用不同 RCHS_KEY_ID 重新编译本测试覆盖。 */
        if ((uint8_t)RCHS_KEY_ID >= 1u && (uint8_t)RCHS_KEY_ID <= 8u) {
            uint8_t id = (uint8_t)RCHS_KEY_ID;

            expect_kcv(id, kcv[id - 1u]);
            expect_resp(id, "0000000000000000", r0[id - 1u]);
            expect_resp(id, "0102030405060708", r1[id - 1u]);
        }
    }

    /* ---------- 4. idx 门禁：非本机密钥号一律不可用 ---------- */
    {
        uint8_t other = (uint8_t)(((uint8_t)RCHS_KEY_ID % RCHS_KEY_ID_MAX) + 1u);
        uint8_t nonce[RCHS_NONCE_LEN];
        uint8_t out[RCHS_RESP_LEN];

        assert(rc_hs_key_active(other) == 0u);
        memset(nonce, 0x5A, sizeof(nonce));
        assert(rc_hs_response(other, nonce, out) == 0u);
        assert(rc_hs_verify(other, nonce, out) == 0u);
        assert(rc_hs_key_active(9u) == 0u);
        assert(rc_hs_key_active(RCHS_KEY_ID) == 1u);
    }

    /* ---------- 5. hex 编解码 ---------- */
    {
        uint8_t buf[16];
        char    text[33];

        assert(rc_hs_hex_decode("00ffA5a5", buf, sizeof(buf)) == 4);
        assert(buf[0] == 0x00u && buf[1] == 0xFFu && buf[2] == 0xA5u && buf[3] == 0xA5u);
        rc_hs_hex_encode(buf, 4u, text);
        assert(strcmp(text, "00FFA5A5") == 0);
        assert(rc_hs_hex_decode("0", buf, sizeof(buf)) < 0);      /* 奇数长度 */
        assert(rc_hs_hex_decode("0G", buf, sizeof(buf)) < 0);     /* 非法字符 */
        assert(rc_hs_hex_decode("112233", buf, 2u) < 0);          /* 缓冲不足 */
    }

    /* ---------- 6. nonce：非零、不重复 ---------- */
    {
        static uint8_t seen[64][RCHS_NONCE_LEN];
        uint8_t n[RCHS_NONCE_LEN];
        unsigned j;
        unsigned k;

        for (i = 0u; i < 64u; i++) {
            rc_hs_nonce(n);
            for (j = 0u; j < RCHS_NONCE_LEN; j++) {
                if (n[j] != 0u) {
                    break;
                }
            }
            assert(j < RCHS_NONCE_LEN);                     /* 非全 0 */
            for (k = 0u; k < i; k++) {
                assert(memcmp(seen[k], n, sizeof(n)) != 0);  /* 与前 63 个均不同 */
            }
            memcpy(seen[i], n, sizeof(n));
        }
    }

    /* ---------- 7. 校验：错应答 / 错 nonce 必须拒绝 ---------- */
    {
        uint8_t nonce[RCHS_NONCE_LEN];
        uint8_t nonce2[RCHS_NONCE_LEN];
        uint8_t resp[RCHS_RESP_LEN];
        uint8_t id = (uint8_t)RCHS_KEY_ID;

        rc_hs_nonce(nonce);
        rc_hs_nonce(nonce2);
        assert(rc_hs_response(id, nonce, resp) == 1u);

        assert(rc_hs_verify(id, nonce, resp) == 1u);          /* 正确 */
        resp[0] ^= 0x01u;
        assert(rc_hs_verify(id, nonce, resp) == 0u);          /* 应答被改 */
        resp[0] ^= 0x01u;
        assert(rc_hs_verify(id, nonce2, resp) == 0u);         /* nonce 不匹配 */
    }

    printf("RC-HS1 algorithm layer: XTEA official x2, test-key vectors x5, "
           "key#%u KCV+resp x2, idx gate, hex, nonce(64), verify PASS\n",
           (unsigned)RCHS_KEY_ID);
    return 0;
}
