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

/*===========================================================================
 * 一、常量定义
 *===========================================================================*/

/** @brief 物理按键数量（KEYSCAN_KEY1..29，索引 0 未用） */
#define IR_KEY_COUNT            29u
#define IR_KEY_TV_POWER         1u  /* right, original KEY1 position */
#define IR_KEY_STB_POWER        18u /* left, PA0-PA2 */

/** @brief 静音键号（v1.3 原理图丝印误写为"点播"，实物功能为静音；表 B.1 序号16） */
#define IR_KEY_MUTE             19u
/** @brief 数字键起始键号：KEY20=数字1 … KEY28=数字9，KEY29=数字0 */
#define IR_KEY_DIGIT1           20u
#define IR_KEY_DIGIT0           29u

/** @brief 电视机业务键号（无默认RC6码，未学习时仅保留BLE业务） */
#define IR_KEY_TV_BUSINESS      3u

/** @brief 语音键号：BLE 语音专用，任何红外路径都不发（含学习/下载残留） */
#define IR_KEY_VOICE            15u

/** @brief 默认用户码（机顶盒 STB 0x3A，GY/T 407-2024 §6.1.3） */
#define IR_DEFAULT_USER_CODE    0x3Au

/*===========================================================================
 * 二、兼容NEC键值表（GY/T 407-2024 表 B.1；不是当前机顶盒路由表）
 *
 *  按 KEYSCAN_KEY 索引（0 未用），与 app_keyscan.h 的物理键一一对应。
 *===========================================================================*/

static const uint8_t ir_default_cmd_table[IR_KEY_COUNT + 1u] =
{
    0x00u,  /* [0]  未用                          */
    0xDCu,  /* [1]  KEY1  电视机电源                     */
    0x3Du,  /* [2]  KEY2  直播业务（表 B.1 序号2；原静音 0x9C 已取消） */
    0x88u,  /* [3]  KEY3  电视机业务                     */
    0xCEu,  /* [4]  KEY4  确认                     */
    0x99u,  /* [5]  KEY5  左                       */
    0xC1u,  /* [6]  KEY6  右                       */
    0xD2u,  /* [7]  KEY7  下                       */
    0x88u,  /* [8]  KEY8  主页                     */
    0x95u,  /* [9]  KEY9  返回                     */
    0x82u,  /* [10] KEY10 菜单                     */
    0x85u,  /* [11] KEY11 频道+                    */
    0x80u,  /* [12] KEY12 音量+                    */
    0x86u,  /* [13] KEY13 频道-                    */
    0x81u,  /* [14] KEY14 音量-                    */
    0xE5u,  /* [15] KEY15 语音                     */
    0xCAu,  /* [16] KEY16 上                       */
    0x37u,  /* [17] KEY17 回看                       */
    0xDCu,  /* [18] KEY18 机顶盒电源                 */
    0x9Cu,  /* [19] KEY19 静音（原理图丝印误写为点播）  */
    0x92u,  /* [20] KEY20 数字1                      */
    0x93u,  /* [21] KEY21 数字2                      */
    0xCCu,  /* [22] KEY22 数字3                      */
    0x8Eu,  /* [23] KEY23 数字4                      */
    0x8Fu,  /* [24] KEY24 数字5                      */
    0xC8u,  /* [25] KEY25 数字6                      */
    0x8Au,  /* [26] KEY26 数字7                      */
    0x8Bu,  /* [27] KEY27 数字8                      */
    0xC4u,  /* [28] KEY28 数字9                      */
    0x87u,  /* [29] KEY29 数字0                      */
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

/**
 * @brief  固件逻辑键号 → v1.3 板原理图丝印编号（**仅用于日志**）
 * @param  key 逻辑键号 KEYSCAN_KEY1..29
 * @return 丝印编号（如逻辑 KEY9「返回」返回 19，即 K19）
 * @note   keyscan_map[] 每条注释里都标了丝印（`//KEY_n`），逻辑键号与丝印
 *         **不是恒等映射**，打日志用丝印号才能和板子上对得起来。
 *         表为 const，占 Flash 不占 RAM。
 */
uint8_t ir_key_silk(uint8_t key);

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
