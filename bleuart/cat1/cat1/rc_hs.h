/**
 * @file rc_hs.h
 * @brief RC-HS1 绑定握手（蓝牙芯片侧）：XTEA 运算、nonce 生成、应答校验、KCV
 *
 * 约定：**与握手相关的宏、密钥、参数全部只在本模块**，不改 cat1_udp_config.h 等公共配置头。
 * 协议：docs/RC-HS1绑定握手/RC-HS1绑定握手_技术需求书_v1.md
 *   AT+RCHS=<idx>,<nonce16hex>  ->  +RCHS: <resp16hex> + OK
 *   AT+RCHS?                    ->  +RCHS: <ver>,<kcv8> + OK
 */
#ifndef RC_HS_H
#define RC_HS_H

#include <stdint.h>

/* ===================== 编译开关（默认值即量产值） ===================== */

/** 握手总开关：1 = 启用；0 = 整套机制旁路（代码保留），行为与加功能前一致。*/
#ifndef RCHS_ENFORCE
#define RCHS_ENFORCE                0u
#endif

/** 模组在电期间按间隔抽查：0 = 只保留每次上电握一次 */
#ifndef RCHS_PERIODIC_ENABLE
#define RCHS_PERIODIC_ENABLE        1u
#endif

/** 是否接受 idx=0 联调测试密钥：量产必须为 0 */
#ifndef RCHS_ALLOW_TEST_KEY
#define RCHS_ALLOW_TEST_KEY         0u
#endif

/** 本机使用第几号密钥（须与模组侧 RC_HS_KEY_ID 同号） */
#ifndef RCHS_KEY_ID
#define RCHS_KEY_ID                 5u
#endif

#define RCHS_TIMEOUT_MS             300u   /**< 单次应答超时 */
#define RCHS_RETRY_MAX              3u     /**< 一次握手事件的最大尝试次数 */
#define RCHS_ONLINE_PERIOD_S        120u   /**< 模组连续在电时的抽查间隔 */
#define RCHS_LOCK_RETRY_BACKOFF_S   300u   /**< 锁定态按键触发重试的最小间隔 */

/* ===================== 长度定义 ===================== */

#define RCHS_KEY_LEN                16u
#define RCHS_NONCE_LEN              8u
#define RCHS_RESP_LEN               8u
#define RCHS_KCV_LEN                4u
#define RCHS_NONCE_HEX_LEN          (RCHS_NONCE_LEN * 2u)   /**< 16 */
#define RCHS_RESP_HEX_LEN           (RCHS_RESP_LEN * 2u)    /**< 16 */
#define RCHS_KCV_HEX_LEN            (RCHS_KCV_LEN * 2u)     /**< 8 */
#define RCHS_KEY_ID_MAX             8u
#define RCHS_TEST_KEY_ID            0u   /**< 联调测试密钥编号 */
#define RCHS_KEY_ID_NONE            0xFFu

/** 协议版本号，AT+RCHS? 应答中的 <ver> */
#define RCHS_PROTO_VER              1u

/* ===================== 初始化 / 种子 ===================== */

/** 复位内部状态（RNG 置初始值、nonce 去重环清空） */
void rc_hs_init(void);

/**
 * @brief 注入随机种子（芯片唯一号 / 开机毫秒 / ADC 噪声 等混合而成）
 * @note  平台层在 rc_hs_init() 之后调用；不调用也能工作（用编译期初值）
 */
void rc_hs_seed(uint32_t seed);

/* ===================== 运算与校验 ===================== */

/**
 * @brief XTEA 单块加密（64-bit 块 / 128-bit 密钥 / 32 cycles / 全大端）
 * @note  主要给单元测试与协议对照用
 */
void rc_hs_encrypt_block(const uint8_t key[RCHS_KEY_LEN], uint8_t blk[RCHS_RESP_LEN]);

/**
 * @brief  该 idx 在当前固件中是否可用
 * @return 1=可用（1~8 且等于 RCHS_KEY_ID；或 0 且允许测试密钥）；0=不可用
 */
uint8_t rc_hs_key_active(uint8_t idx);

/**
 * @brief 生成一个挑战随机数（内部用密钥派生，保证不可预测、不重复）
 * @param out 输出 8 字节 nonce（大端，直接作为 <nonce16hex> 发送）
 */
void rc_hs_nonce(uint8_t out[RCHS_NONCE_LEN]);

/**
 * @brief  计算应答（与模组侧 rc_hs_response 等价）
 * @return 1=成功；0=idx 不可用（调用方应视为握手失败）
 */
uint8_t rc_hs_response(uint8_t idx, const uint8_t nonce[RCHS_NONCE_LEN],
                       uint8_t out[RCHS_RESP_LEN]);

/**
 * @brief  校验模组返回的应答
 * @return 1=通过（并自动回灌 RNG）；0=不通过
 */
uint8_t rc_hs_verify(uint8_t idx, const uint8_t nonce[RCHS_NONCE_LEN],
                     const uint8_t resp[RCHS_RESP_LEN]);

/**
 * @brief 计算密钥校验值 KCV = XTEA(K[idx], 全 0)[0..3]
 * @return 1=成功；0=idx 不可用
 */
uint8_t rc_hs_kcv(uint8_t idx, uint8_t out[RCHS_KCV_LEN]);

/** 握手成功回灌：把应答与当前状态混合进 RNG，使后续 nonce 不可预测 */
void rc_hs_fold(const uint8_t resp[RCHS_RESP_LEN]);

/* ===================== 复位原因与失败处置 ===================== */

/** rc_hs_auth_fail_action() 返回值 */
#define RC_HS_ACTION_RESET   0u   /**< 复位系统（第 1 次） */
#define RC_HS_ACTION_LOCK    1u   /**< 进入锁定态（第 2 次及以后） */

/**
 * @brief 记录本次启动的复位原因（main.c 在清除 RCC->CTRLSTS 之前调用）
 * @param sw_auth_reset 1 = 上一次复位是握手失败触发的软件复位
 */
void rc_hs_note_reset(uint8_t sw_auth_reset);

/**
 * @brief 握手失败时该怎么做
 * @return RC_HS_ACTION_RESET / RC_HS_ACTION_LOCK
 */
uint8_t rc_hs_auth_fail_action(void);

/** 进入锁定态（停广播/按键上报/红外，保留按键扫描与长按重试） */
void rc_hs_lock(void);

/** 解除锁定（握手成功 / 硬件复位后） */
void rc_hs_unlock(void);

/** @return 1 = 当前处于锁定态 */
uint8_t rc_hs_is_locked(void);

/**
 * @brief 锁定态请求一次重试（长按任意键触发），内部按 RCHS_LOCK_RETRY_BACKOFF_S 退避
 * @param now_ms 当前毫秒（app_now_ms）
 * @return 1=已受理（可上电试一次握手）；0=未锁定或未到退避时间
 */
uint8_t rc_hs_request_lock_retry(uint32_t now_ms);

/** 消费重试请求：1=本次应上电试一次握手 */
uint8_t rc_hs_take_lock_retry(void);

/* ===================== hex 编解码 ===================== */

/**
 * @brief 解析十六进制字符串（大小写均接受）
 * @return 解出的字节数；-1 = 字符非法或超出 out_cap
 */
int rc_hs_hex_decode(const char *hex, uint8_t *out, uint16_t out_cap);

/** 输出大写十六进制字符串（自动补 '\0'），out 至少 len*2+1 字节 */
void rc_hs_hex_encode(const uint8_t *in, uint16_t len, char *out);

#endif /* RC_HS_H */
