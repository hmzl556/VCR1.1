/**
 * @file cat1_cellinfo.h
 * @brief 基站定位信息采集（AT+ECBCINFO）：供 Tag0x01 / Tag0x0A 追加位置字段。
 *
 * 流程：request() → poll() 发起 AT → cat1_modem_step() 推进
 *       → on_result(mr) 判定 → append() 组帧 → consume() 清状态
 *
 * 采集结果不落地常驻缓存：append() 直接解析 cat1_skt_udp_last_rsp() 原文入帧，
 * 因此零新增静态 RAM、零堆申请。
 */
#ifndef BSP_CAT1_CELLINFO_H
#define BSP_CAT1_CELLINFO_H

#include <stdint.h>
#include "cat1_skt_udp.h"

typedef enum {
	CAT1_CELLINFO_IDLE = 0,   /**< 无请求 */
	CAT1_CELLINFO_REQUESTED,  /**< 已请求，等待发起 AT */
	CAT1_CELLINFO_RUNNING,    /**< AT 事务进行中 */
	CAT1_CELLINFO_DONE_OK,    /**< 采集成功，append() 输出真实值 */
	CAT1_CELLINFO_DONE_FAIL   /**< 采集失败，append() 输出全 0 */
} cat1_cellinfo_state_t;

/** 位置字段个数：mcc/mnc/tac/cellid/earfcn/pci/rsrp/rsrq */
#define CAT1_CELLINFO_FIELD_COUNT   8u

/** 位置字段数据值总长度（3+2+4+8+3+2+2+1） */
#define CAT1_CELLINFO_VALUE_LEN     25u

/** 含 8 个 DataID 的总长度（与 TLV Length 同口径） */
#define CAT1_CELLINFO_TOTAL_LEN     33u

/**
 * @brief 请求一次采集（发 Tag0x01 / Tag0x0A 之前调用）
 * @note  幂等：已有请求/正在进行时不重复；刚采到的样本在复用窗口内直接复用，
 *        因此同一轮的两帧共用一次采集。超过窗口视为陈旧，重新采集。
 */
void cat1_cellinfo_request(void);

/**
 * @brief 推进采集：REQUESTED 且模组空闲时发起 AT；超时自动置 DONE_FAIL
 * @note  必须在 cat1_modem_step() 之前调用；本函数不推进 AT 事务
 */
void cat1_cellinfo_poll(void);

/**
 * @brief 回收 cat1_modem_step() 的结果
 * @param mr 本轮 cat1_modem_step() 的返回值
 * @note 必须在 cat1_modem_step() 之后同轮调用
 */
void cat1_cellinfo_on_result(cat1_modem_result_t mr);

/** @brief 当前状态 */
cat1_cellinfo_state_t cat1_cellinfo_state(void);

/**
 * @brief 是否仍需要等待（REQUESTED 或 RUNNING）
 * @return 1 = 尚不可组帧；0 = 可组帧
 */
uint8_t cat1_cellinfo_busy(void);

/**
 * @brief 解析并追加 8 个位置 DataID 到 TLV 的 Value 区
 * @param value         目标缓冲
 * @param len           入参为当前已写长度，出参为追加后的长度
 * @param max_len       Value 区上限（与 remote_value_append 的 max_len 同义）
 * @param first_data_id 首个数据ID（Tag0x01 传 9，Tag0x0A 传 3）
 * @return 0 成功；-1 缓冲不足
 * @note  状态非 DONE_OK 时按规范填 0，保证 Length 恒定
 */
int cat1_cellinfo_append(uint8_t *value, uint16_t *len, uint16_t max_len,
                         uint8_t first_data_id);

/** @brief 强制放弃当前采集并清状态（UDP 重建 / 断电时调用） */
void cat1_cellinfo_reset(void);

#endif /* BSP_CAT1_CELLINFO_H */
