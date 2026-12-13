/**
 * @file aes_transport.c
 * @brief UDP data field AES-128-ECB + PKCS5Padding（tiny-AES-c，静态 RAM）。
 */
#include "aes_transport.h"
#include "cat1_udp_config.h"

#include <string.h>

#if RC_UDP_AES_ENABLE
#include "tiny-aes/aes.h"

#define RC_UDP_AES_BLOCK  16u

static struct AES_ctx s_aes_ctx;
static const uint8_t s_aes_key[16] = RC_UDP_AES_KEY_BYTES;

/**
 * @brief  对 buf 中 len 字节按块 ECB 加/解密（原地）
 */
static void rc_udp_aes_ecb_crypt_blocks(uint8_t *buf, uint16_t len, uint8_t encrypt)
{
    uint16_t i;
    for (i = 0u; i < len; i = (uint16_t)(i + RC_UDP_AES_BLOCK))
    {
        if (encrypt != 0u)
        {
            AES_ECB_encrypt(&s_aes_ctx, buf + i);
        }
        else
        {
            AES_ECB_decrypt(&s_aes_ctx, buf + i);
        }
    }
}
#endif /* RC_UDP_AES_ENABLE */

int rc_udp_aes_init(void)
{
#if RC_UDP_AES_ENABLE
    AES_init_ctx(&s_aes_ctx, s_aes_key);
#endif
    return 0;
}

int rc_udp_aes_encrypt_data_field(const uint8_t *plain, uint16_t plain_len,
                                  uint8_t *cipher, uint16_t cipher_cap, uint16_t *cipher_len)
{
#if RC_UDP_AES_ENABLE
    uint16_t pad;
    uint16_t total;
    uint16_t i;
    if (plain == NULL || cipher == NULL || cipher_len == NULL
        || plain_len == 0u || plain_len > RC_UDP_AES_PLAIN_DATA_MAX)
    {
        return -1;
    }
    pad = (uint16_t)(RC_UDP_AES_BLOCK - (plain_len % RC_UDP_AES_BLOCK));
    if (pad == 0u)
    {
        pad = RC_UDP_AES_BLOCK;
    }
    total = (uint16_t)(plain_len + pad);
    if (total > cipher_cap || total > (uint16_t)CAT1_UDP_MAX_UDP_PDU)
    {
        return -1;
    }
    /* 直接加密到调用方缓冲：先搬明文（memmove 允许 plain/cipher 重叠），
     * 再补 PKCS5 填充，最后原地按块做 ECB，省掉一份 608B 的工作副本。 */
    memmove(cipher, plain, (size_t)plain_len);
    for (i = plain_len; i < total; i++)
    {
        cipher[i] = (uint8_t)pad;
    }
    rc_udp_aes_ecb_crypt_blocks(cipher, total, 1u);
    *cipher_len = total;
    return 0;
#else
    (void)plain;
    (void)plain_len;
    (void)cipher;
    (void)cipher_cap;
    (void)cipher_len;
    return -1;
#endif
}

int rc_udp_aes_decrypt_data_field(const uint8_t *cipher, uint16_t cipher_len,
                                  uint8_t *plain, uint16_t plain_cap, uint16_t *plain_len)
{
#if RC_UDP_AES_ENABLE
    uint8_t tail[RC_UDP_AES_BLOCK];
    uint8_t pad;
    uint16_t body;
    uint16_t total_plain;
    uint16_t i;
    if (cipher == NULL || plain == NULL || plain_len == NULL
        || cipher_len == 0u || (cipher_len % RC_UDP_AES_BLOCK) != 0u
        || cipher_len > (uint16_t)CAT1_UDP_MAX_UDP_PDU)
    {
        return -1;
    }
    /* 只把密文末块解到栈上 16B 临时区取填充字节：PKCS5 的 pad 恒 ≤ 16，
     * 全部落在末块内，因此 plain_cap 只需容纳去填充后的长度，
     * 不必等于密文长度（密文最长 576B，而明文缓冲只有 560B）。 */
    memcpy(tail, cipher + (uint16_t)(cipher_len - RC_UDP_AES_BLOCK), RC_UDP_AES_BLOCK);
    AES_ECB_decrypt(&s_aes_ctx, tail);
    pad = tail[RC_UDP_AES_BLOCK - 1u];
    if (pad == 0u || pad > RC_UDP_AES_BLOCK)
    {
        return -1;
    }
    for (i = 0u; i < pad; i++)
    {
        if (tail[RC_UDP_AES_BLOCK - 1u - i] != pad)
        {
            return -1;
        }
    }
    total_plain = (uint16_t)(cipher_len - pad);
    if (total_plain > plain_cap)
    {
        return -1;
    }
    /* 前面的完整块逐块解密到调用方缓冲；调用方保证 plain 与 cipher 不重叠。
     * 末块之前一定还有 >=1 个块（cipher_len >= 16 且 total_plain <= body 时整体落在末块）。 */
    body = (uint16_t)(cipher_len - RC_UDP_AES_BLOCK);
    for (i = 0u; i < body; i = (uint16_t)(i + RC_UDP_AES_BLOCK))
    {
        memcpy(plain + i, cipher + i, RC_UDP_AES_BLOCK);
        AES_ECB_decrypt(&s_aes_ctx, plain + i);
    }
    if (total_plain > body)
    {
        memcpy(plain + body, tail, (size_t)(total_plain - body));
    }
    *plain_len = total_plain;
    return 0;
#else
    (void)cipher;
    (void)cipher_len;
    (void)plain;
    (void)plain_cap;
    (void)plain_len;
    return -1;
#endif
}
