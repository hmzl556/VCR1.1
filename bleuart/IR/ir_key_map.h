/**
 * @file    ir_key_map.h
 * @brief   红外按键路由：标准 GY/T 407 机顶盒/电视机 NEC、学习值及旧 RC6 兼容
 * @note    物理按键号 == 原理图丝印号 == 逻辑键号（K1..K29），
 *           唯一权威定义在 key_ids.h 的 TASK_KEYSCAN_*，此处不重复列表。
 *          注意：序号 ≠ 键号（例如「上」是 K5、序号 8），旧文档里的
 *          「KEY1..KEY18」是 2026-12-03 键位层重构前的编号，已废弃。
 *
 *          机顶盒和电视机默认都走 GY/T 407 §6.1 的 NEC 协议：
 *          机顶盒用户码 0x3A/0x3C，电视用户码 0x51/0x53；
 *          命令值取表 B.1（含静音 K14=0x9C、回看 K11=0x37）。
 *          学习值优先，电视电源/电视业务键仅走电视；语音为 BLE-only。
 *          旧歌华 RC6 仅保留给低电告警和已学习波形。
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
 * 二、标准 NEC 键值表（GY/T 407-2024 表 B.1，机顶盒/电视机默认共用）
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
 * @param  key 物理按键号（K1..K29）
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
 * @brief  切换机顶盒红外用户码（GY/T 407 §6.1.3：0x3A ↔ 0x3C）
 * @note   对应组合键 音量+ K10 + 主页 K13 长按 3s。
 * @return true = 切换后为默认码 0x3A，false = 切换后为备用码 0x3C
 */
bool ir_user_switch_stb(void);

/**
 * @brief  切换电视机用户码（0x51 ↔ 0x53）
 * @return true = 切换后为默认码 0x51，false = 切换后为备用码 0x53
 */
bool ir_user_switch_tv(void);

/**
 * @brief  按物理键向机顶盒发红外（下载 irstb 优先，否则标准 GY/T 407 表 B.1 NEC）
 * @param  key 物理按键号（K1..K29）
 * @note   机顶盒路径不查学习值；K1/K12（电视机专属键）和 K16（语音 BLE-only）静默；
 *         其余键使用当前机顶盒用户码 0x3A/0x3C 和表 B.1 命令码（含静音 K14 0x9C、
 *         回看 K11 0x37）。
 */
bool ir_send_key(uint8_t key);

/**
 * @brief  按物理键向**电视机**发红外（电视机业务键与电视模式下的普通键用）
 * @param  key 物理按键号
 * @note   查表顺序：下载值 irtv → 学习值 → ROM 标准 NEC 表（用户码 s_ir_user_tv）。
 *         与 ir_send_key() 的区别在下载层文件、学习值仅电视生效以及电视用户码 0x51/0x53。
 *         语音键不参与。
 */
bool ir_send_key_tv(uint8_t key);

/**
 * @brief  发送旧歌华低电告警红外码（RC6 命令 0xC3；非 GY/T 407 标准按键值）
 * @return true = 已入队；false = 队列满或 OTA/学习/下载占用
 * @note   保留为低电告警兼容路径，不参与长按重复；发完由调用方负责休眠。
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
 * @brief  发送机顶盒配对请求：标准 NEC 当前机顶盒用户码、命令 0x7D（GY/T 407 §7.2）
 */
void ir_send_pair_code(void);

#endif /* _IR_KEY_MAP_H_ */
