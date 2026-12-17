/**
 * @file upg_meta.c
 * @brief 硬件信息 / 版本信息 / 认证密钥
 *
 * 密钥存放于 FLASH_AUTHKEY_START 扇区（产测写入优先）。扇区为空时使用固件内置的
 * 客户正式密钥表（4 组 key，见 docs/认证数据_20240909.xlsx）：
 *   idcode = "UCREMOTE202406060001240601"（26 字符 + 6 个 0x00，共 32 字节）
 *   keys[0..3] 按表格行序，各 16 个 ASCII 字符：
 *     5986886105823165 / 4896369745799370 / 6123911824786770 / 9180518818574041
 * 校验：MD5(key || rand || idcode) 与该表 4 行的 hash 逐行一致。
 * APP 第二步认证（F9 21）带的 key_index（0~3）按此顺序取 key。
 */
#include "upg_meta.h"
#include "flash_layout.h"
#include "qflash.h"
#include "rc_protocol.h"      /* RC_READ_VAL_DEVICE_SW_VERSION：与主版本号同源 */
#include <string.h>

#define UPG_META_APP_BUILD   RC_READ_VAL_DEVICE_SW_VERSION

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t key_count;
    uint8_t  idcode[UPG_IDCODE_LEN];
    uint8_t  keys[UPG_KEY_MAX][UPG_KEY_LEN];
    uint32_t crc;
} upg_authkey_t;

/** 固件内置正式密钥表：Flash 扇区未写入时使用（客户 2026-12-16 提供的 4 组） */
static void builtin_defaults(upg_authkey_t *k)
{
    memset(k, 0, sizeof(*k));
    k->magic = AUTHKEY_MAGIC;
    k->version = AUTHKEY_VER;
    k->key_count = UPG_KEY_MAX;

    /* idcode 32 字节定长，26 字符之后补 0x00（memset 已清零） */
    memcpy(k->idcode, "UCREMOTE202406060001240601", 26u);

    memcpy(k->keys[0], "5986886105823165", UPG_KEY_LEN);
    memcpy(k->keys[1], "4896369745799370", UPG_KEY_LEN);
    memcpy(k->keys[2], "6123911824786770", UPG_KEY_LEN);
    memcpy(k->keys[3], "9180518818574041", UPG_KEY_LEN);
}

/** @brief 从 Flash 读取密钥表；无效时填入内置密钥表。返回是否已产测写入 */
static bool meta_load(upg_authkey_t *k)
{
    if (Qflash_Read(FLASH_AUTHKEY_START, (uint8_t *)k, sizeof(*k)) == FlashOperationSuccess
        && k->magic == AUTHKEY_MAGIC
        && k->version == AUTHKEY_VER
        && k->key_count != 0u
        && k->key_count <= UPG_KEY_MAX) {
        return true;
    }
    builtin_defaults(k);
    return false;
}

bool upg_meta_idcode(uint8_t out[UPG_IDCODE_LEN])
{
    upg_authkey_t k;
    bool ok = meta_load(&k);

    memcpy(out, k.idcode, UPG_IDCODE_LEN);
    return ok;
}

bool upg_meta_key(uint8_t index, uint8_t out[UPG_KEY_LEN])
{
    upg_authkey_t k;
    bool ok = meta_load(&k);

    if (index >= k.key_count) {
        index = 0u;
    }
    memcpy(out, k.keys[index], UPG_KEY_LEN);
    return ok;
}

uint16_t upg_crc16(const uint8_t *buf, uint32_t len, uint16_t crc_last)
{
    uint16_t crc = crc_last;
    uint32_t j;
    uint8_t  i;

    for (j = len; j > 0u; --j) {
        uint8_t ds = *buf++;
        for (i = 0u; i < 8u; ++i) {
            crc = (uint16_t)((crc >> 1) ^ (((crc ^ ds) & 1u) ? 0xA001u : 0u));
            ds >>= 1;
        }
    }
    return crc;
}

uint16_t upg_meta_build_rel0(uint8_t *buf, uint16_t cap)
{
    static const char prefix[] = "idcode:";
    uint16_t n;
    uint8_t  idcode[UPG_IDCODE_LEN];
    uint16_t i;

    if (buf == NULL || cap < (uint16_t)(sizeof(prefix) - 1u + UPG_IDCODE_LEN + 1u)) {
        return 0u;
    }
    (void)upg_meta_idcode(idcode);
    memcpy(buf, prefix, sizeof(prefix) - 1u);
    n = (uint16_t)(sizeof(prefix) - 1u);
    for (i = 0u; i < UPG_IDCODE_LEN; ++i) {
        buf[n++] = idcode[i];
    }
    buf[n++] = '\n';
    return n;
}

/** @brief 追加字符串，返回新的写入位置 */
static uint16_t append_str(uint8_t *buf, uint16_t cap, uint16_t pos, const char *s)
{
    while (*s != '\0' && pos < cap) {
        buf[pos++] = (uint8_t)(*s++);
    }
    return pos;
}

/**
 * @brief  把 usr1 里的 fw: 行改成编译期版本号，**只换版本号，行尾原样保留**
 * @note   APP 写进来时每行以 "\0\n" 结尾（实测 hex：`... 30 30 00 0A`）。
 *         旧实现按 "fw:<ver>\n" 重写整行，会丢掉末尾那个 0x00，
 *         导致「写入 145 字节、回读 144 字节」的字节不一致，APP 可能因此判数据无效。
 *         这里只替换 fw: 与行尾之间的版本号字段，行尾字节原样搬移。
 */
uint16_t upg_meta_usr1_sync_fw(uint8_t *buf, uint16_t total, uint16_t cap)
{
    const char k_ver[] = UPG_META_APP_BUILD;
    const uint16_t new_ver_len = (uint16_t)(sizeof(k_ver) - 1u);
    uint16_t i;
    uint16_t end;
    uint16_t nl;
    uint16_t term;
    uint16_t old_ver_len;
    uint16_t body;
    uint16_t crc;

    if (buf == NULL || total < 5u || total > cap) {
        return total;
    }
    for (i = 4u; (uint16_t)(i + 3u) <= total; ++i) {
        if (buf[i] != 'f' || buf[i + 1u] != 'w' || buf[i + 2u] != ':') {
            continue;
        }
        if (i != 4u && buf[i - 1u] != '\n') {
            continue;                  /* 必须是行首，避免命中 xxfw:yy */
        }
        end = i;
        while (end < total && buf[end] != '\n') {
            ++end;
        }
        if (end >= total) {
            return total;              /* 没有换行，格式不认识，不动 */
        }
        nl = end;                      /* '\n' 的位置 */
        /* 行尾 = '\n' 之前连续的 0x00 / 0x0D（APP 用 "\0\n" 分隔） */
        term = nl;
        while (term > (uint16_t)(i + 3u)
               && (buf[term - 1u] == 0x00u || buf[term - 1u] == 0x0Du)) {
            --term;
        }
        old_ver_len = (uint16_t)(term - (uint16_t)(i + 3u));

        if (old_ver_len == new_ver_len) {
            if (memcmp(buf + i + 3u, k_ver, new_ver_len) == 0) {
                return total;          /* 版本号已经一致，一个字节都不动 */
            }
            memcpy(buf + i + 3u, k_ver, new_ver_len);   /* 原地换，行尾保持原样 */
        } else {
            uint16_t old_tail = (uint16_t)(total - term);
            uint16_t moved = (uint16_t)(total - old_ver_len + new_ver_len);

            if (moved > cap) {
                return total;          /* 放不下就不改，宁可保持原样 */
            }
            memmove(buf + i + 3u + new_ver_len, buf + term, (size_t)old_tail);
            memcpy(buf + i + 3u, k_ver, new_ver_len);
            total = moved;
        }

        body = (uint16_t)(total - 4u);
        crc = upg_crc16(buf + 4u, body, 0u);
        buf[0] = (uint8_t)(crc >> 8);
        buf[1] = (uint8_t)(crc & 0xFFu);
        buf[2] = (uint8_t)(body >> 8);
        buf[3] = (uint8_t)(body & 0xFFu);
        return total;
    }
    return total;                      /* 没有 fw: 行，原样返回 */
}

uint16_t upg_meta_build_usr1(uint8_t *buf, uint16_t cap)
{
    uint16_t body, pos;
    uint16_t crc;

    if (buf == NULL || cap < 8u) {
        return 0u;
    }
    /* 先占位 CRC16(2) + 长度(2)，数据体从偏移 4 开始 */
    pos = 4u;
    pos = append_str(buf, cap, pos, "fw:" UPG_META_APP_BUILD "\n");
    pos = append_str(buf, cap, pos, "tbi:0\n");
    pos = append_str(buf, cap, pos, "tmi:0\n");
    pos = append_str(buf, cap, pos, "sbi:0\n");
    pos = append_str(buf, cap, pos, "smi:0\n");
    pos = append_str(buf, cap, pos, "irtv:0\n");
    pos = append_str(buf, cap, pos, "irstb:0\n");
    pos = append_str(buf, cap, pos, "bletv:0\n");
    pos = append_str(buf, cap, pos, "blestb:0\n");

    body = (uint16_t)(pos - 4u);
    crc = upg_crc16(buf + 4u, body, 0u);

    buf[0] = (uint8_t)(crc >> 8);          /* 高字节在前 */
    buf[1] = (uint8_t)(crc & 0xFFu);
    buf[2] = (uint8_t)(body >> 8);
    buf[3] = (uint8_t)(body & 0xFFu);
    return pos;
}
