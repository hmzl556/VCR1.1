/**
 * @file    ir_key_map.h
 * @brief   红外按键路由：歌华RC6机顶盒、NEC电视机及学习值
 * @note    物理按键号沿用 KEYSCAN_KEY1..29（见 app_keyscan.h）：
 *            KEY1 电视机电源 / KEY2 静音 / KEY3 电视 / KEY4 确认 / KEY5 左 /
 *            KEY6 右 / KEY7 下 / KEY8 主页 / KEY9 返回 / KEY10 菜单 /
 *            KEY11 频道+ / KEY12 音量+ / KEY13 频道- / KEY14 音量- /
 *            KEY15 语音 / KEY16 上 / KEY17 回看 / KEY18 机顶盒电源
 *
 *          机顶盒默认使用歌华RC6；电视机电源及学习值支持原始波形、歌华RC6及NEC。
 *          学习值优先，歌华未定义键不发送；下方NEC表保留用于兼容查询。
 */
#ifndef _IR_KEY_MAP_H_
#define _IR_KEY_MAP_H_

#include <stdint.h>
#include <stdbool.h>
#include "ir_raw.h"     /* IR_KEY_COUNT：唯一权威定义，勿在此重复 */
#include "key_ids.h"    /* TASK_KEYSCAN_* 语义别名：全工程唯一键号来源 */

/*===========================================================================
 * 一、常量定义（全部转发到 task_keyscan.h，禁止重复写数字）
 *===========================================================================*/

#define IR_KEY_TV_POWER         TASK_KEYSCAN_TV_POWER     /* K1  电视机电源 */
#define IR_KEY_STB_POWER        TASK_KEYSCAN_STB_POWER    /* K2  机顶盒电源 */
#define IR_KEY_MUTE             TASK_KEYSCAN_MUTE         /* K14 静音（丝印误写点播） */
#define IR_KEY_DIGIT1           TASK_KEYSCAN_DIGIT1       /* K15 数字1 */
#define IR_KEY_DIGIT0           TASK_KEYSCAN_DIGIT0       /* K29 数字0 */
#define IR_KEY_TV_BUSINESS      TASK_KEYSCAN_TV_BUSINESS  /* K12 电视机业务（OTT） */
#define IR_KEY_VOICE            TASK_KEYSCAN_VOICE        /* K16 语音（BLE-only） */

/** @brief 默认用户码（机顶盒 STB 0x3A，GY/T 407-2024 §6.1.3） */
#define IR_DEFAULT_USER_CODE    0x3Au

/*===========================================================================
 * 二、兼容NEC键值表（GY/T 407-2024 表 B.1；不是当前机顶盒路由表）
 *
 *  按丝印号索引（下标即 Kn，0 未用），与 app_keyscan.h 的 keyscan_map 一致。
 *===========================================================================*/

static const uint8_t ir_default_cmd_table[IR_KEY_COUNT + 1u] =
{
    0x00u,  /* [0]  未用                                     */
    0xDCu,  /* [1]  K1  电视机电源                            */
    0xDCu,  /* [2]  K2  机顶盒电源                            */
    0xCEu,  /* [3]  K3  确定                                  */
    0x86u,  /* [4]  K4  频道-                                 */
    0xCAu,  /* [5]  K5  上                                    */
    0xD2u,  /* [6]  K6  下                                    */
    0x81u,  /* [7]  K7  音量-                                 */
    0x99u,  /* [8]  K8  左                                    */
    0xC1u,  /* [9]  K9  右                                    */
    0x80u,  /* [10] K10 音量+                                 */
    0x37u,  /* [11] K11 回看                                  */
    0x88u,  /* [12] K12 电视机业务（表 B.1 序号3）             */
    0x88u,  /* [13] K13 主页                                  */
    0x9Cu,  /* [14] K14 静音（原理图丝印误写为点播）            */
    0x92u,  /* [15] K15 数字1                                 */
    0xE5u,  /* [16] K16 语音                                  */
    0x85u,  /* [17] K17 频道+                                 */
    0x82u,  /* [18] K18 菜单                                  */
    0x95u,  /* [19] K19 返回                                  */
    0x93u,  /* [20] K20 数字2                                 */
    0xCCu,  /* [21] K21 数字3                                 */
    0x8Eu,  /* [22] K22 数字4                                 */
    0x3Du,  /* [23] K23 机顶盒业务（表 B.1 序号2，原静音码作废） */
    0x8Fu,  /* [24] K24 数字5                                 */
    0xC8u,  /* [25] K25 数字6                                 */
    0x8Au,  /* [26] K26 数字7                                 */
    0x8Bu,  /* [27] K27 数字8                                 */
    0xC4u,  /* [28] K28 数字9                                 */
    0x87u,  /* [29] K29 数字0                                 */
};

/*===========================================================================
 * 三、查询接口
 *===========================================================================*/

/**
 * @brief  查询物理按键的默认红外数据码
 * @param  key 物理按键号（KEYSCAN_KEY1..29）
 * @return 默认数据码；按键号越界返回 0
 */
static inline uint8_t ir_default_cmd(uint8_t key)
{
    if (key == 0u || key > IR_KEY_COUNT) {
        return 0x00u;
    }
    return ir_default_cmd_table[key];
}

/**
 * @brief  查询默认红外用户码
 * @return 默认用户码（STB 0x3A）
 */
static inline uint8_t ir_default_user(void)
{
    return IR_DEFAULT_USER_CODE;
}

/*===========================================================================
 * 四、用户码管理与发送封装（实现见 ir_key_map.c）
 *===========================================================================*/

/**
 * @brief  兼容接口：切换旧NEC机顶盒用户码（0x3A ↔ 0x3C）
 * @note   UI组合键已停用；此接口不影响固定歌华RC6系统码0x26。
 * @return true = 切换后为默认码 0x3A，false = 切换后为备用码 0x3C
 */
bool ir_user_switch_stb(void);

/**
 * @brief  切换电视机用户码（0x51 ↔ 0x53）
 * @return true = 切换后为默认码 0x51，false = 切换后为备用码 0x53
 */
bool ir_user_switch_tv(void);

/**
 * @brief  按物理键发送红外（学习波形优先，电视电源NEC，其余已定义键歌华RC6）
 * @param  key 物理按键号（KEYSCAN_KEY1..29）
 * @note   歌华未定义键不发送；已学习的NEC命令0x00仍有效；只有KEY1/2/3/17允许学习。
 */
bool ir_send_key(uint8_t key);

/**
 * @brief  按物理键向**电视机**发红外（电视机业务键与电视模式下的普通键用）
 * @param  key 物理按键号
 * @note   查表顺序：下载值 irtv → 学习值 → ROM NEC 表（用户码 s_ir_user_tv）。
 *         与 ir_send_key() 的区别只在「下载层查哪份文件」和「ROM 回落走 NEC 还是歌华 RC6」。
 *         语音键不参与。
 */
bool ir_send_key_tv(uint8_t key);

/**
 * @brief  发送低电告警红外码（歌华 RC6 命令 0xC3，机顶盒用户码）
 * @return true = 已入队；false = 队列满或 OTA/学习/下载占用
 * @note   载荷与普通按键无关，不参与长按重复；发完由调用方负责休眠。
 */
bool ir_send_low_battery(void);
/** Service pending frames in BLE task; repeat only a successfully sent held key. */
void ir_tx_process(void);
void ir_tx_repeat(uint8_t key);
void ir_tx_release(void);
/* OTA owns Flash timing: stop current IR, discard queued frames. */
void ir_tx_cancel(void);
bool ir_tx_pending(void);
uint8_t ir_user_for_key(uint8_t key);
void ir_user_reset(void);
void ir_send_pair_code_target(bool television);

/**
 * @brief  发送机顶盒配对请求：歌华RC6系统码0x26、命令0xAD
 */
void ir_send_pair_code(void);

#endif /* _IR_KEY_MAP_H_ */
