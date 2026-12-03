/**
 * @file cat1_skt_udp.h
 * @brief 模组 UDP（NT26 方案 B）：`ECSOCL`→`ECSOCR`→`ECSONMI`→`ECSOST`（Hex），
 *        下行 `+ECSONMI` + `ECSORF` 主动读，协作式非阻塞。
 */
#ifndef BSP_CAT1_SKT_UDP_H
#define BSP_CAT1_SKT_UDP_H

#include "br1601x.h"
#include <stdint.h>

typedef enum {
	CAT1_MODEM_IDLE = 0,
	CAT1_MODEM_BUSY,
	CAT1_MODEM_OK,
	CAT1_MODEM_FAIL,
} cat1_modem_result_t;

/** setup_step：1=进行中，0=成功，-1=失败，-2=绑定握手鉴权失败（见 docs/RC-HS1绑定握手） */
#define CAT1_SETUP_BUSY  1
#define CAT1_SETUP_OK    0
#define CAT1_SETUP_FAIL  (-1)
#define CAT1_SETUP_AUTH_FAIL (-2)

/**
 * @brief 推进进行中的 AT 事务（仅消费 ring 已有字节，不阻塞）。
 */
cat1_modem_result_t cat1_modem_step(void);

/** @brief 是否有 AT 事务正在进行 */
uint8_t cat1_modem_is_busy(void);

/**
 * @brief  读取 SIM 卡号原文 (setup 阶段 AT+ECICCID 捕获, 可含字母)
 * @note   协议 V1.2: 上行按 BYTE[20] ASCII 原样上报 (无补位)
 * @return 0=成功; -1=尚未捕获
 */
int cat1_iccid_get_raw(uint8_t out[20], uint8_t *out_len);

/** @brief OTA 已收到代码片时提前结束 ECSOST 等待（不必等 AT 超时） */
void cat1_skt_udp_finish_active_ok(void);

/**
 * @brief  消费「ECSOST 已 OK」事件（业务上行成功，立刻打 send OK）
 * @return 1 有事件；0 无
 */
uint8_t cat1_skt_udp_take_uplink_ok_event(void);

/**
 * @brief  消费「上行已 OK、下行 ECSORF 放弃」事件（打 recv fail，勿打 send fail）
 * @return 1 有事件；0 无
 */
uint8_t cat1_skt_udp_take_downlink_fail_event(void);

/**
 * @brief  消费「上行已 OK、下行窗口空等无 URC/PDU」事件（打 idle timeout）
 * @return 1 有事件；0 无
 */
uint8_t cat1_skt_udp_take_downlink_idle_event(void);

/**
 * @brief  消费「套接字已失效」事件（如 CME 406 找不到套接字）
 * @note   bridge 应立即 UDP 软重建；本地 sock_id 已置 255 且已清 ECSONMI pending
 * @return 1 有事件；0 无
 */
uint8_t cat1_skt_udp_take_socket_gone_event(void);

/**
 * @brief 分步建立 UDP Socket（诊断 AT → CGATT/CGPADDR → ECSOCL→ECSOCR→ECSONMI）。
 * @return CAT1_SETUP_BUSY / CAT1_SETUP_OK / CAT1_SETUP_FAIL
 */
int cat1_skt_udp_setup_step(void);

/**
 * @brief 发起 ECSOST（非阻塞）；须先 cat1_modem_step 直至返回 OK/FAIL。
 * @note  wait_after_ok_ms：OK 后等待 +ECSONMI/ECSORF 毫秒数；OTA 0x41 上行应传 0（代码片异步到达）。
 */
cat1_modem_result_t cat1_skt_udp_send_begin(const uint8_t *payload, uint16_t len);

cat1_modem_result_t cat1_skt_udp_send_begin_wait(const uint8_t *payload, uint16_t len,
                                                 uint32_t wait_after_ok_ms);

cat1_modem_result_t cat1_skt_udp_send_begin_wait_ex(const uint8_t *payload, uint16_t len,
                                                    uint32_t wait_after_ok_ms,
                                                    uint8_t wait_downlink_chunk,
                                                    uint16_t remote_port);

/** @brief 将 USART1 已有字节喂入 +ECSONMI 解析（不取 PDU，OTA 期间可频繁调用） */
void cat1_skt_udp_pump_urc(void);

/** 尽量抽干 RX 环并解析 +ECSONMI（Flash 写后、发下一 req 前调用） */
void cat1_skt_udp_drain_urc(void);

/** @brief 是否已有未取走的 ECSORF PDU */
uint8_t cat1_skt_udp_recv_pending(void);

/**
 * @brief  发起一条独立 AT 命令并开始等待应答（复用内部行/应答缓冲）
 * @param  cmd               命令原文，不含 CR/LF
 * @param  allow_error       1 = ERROR 也按 OK 收尾（调用方需自查应答文本）
 * @param  wait_after_ok_ms  OK 后继续等 URC 的毫秒数；纯查询命令传 0
 * @param  total_wait_ms     本事务总超时（毫秒），覆盖默认 4 s / 3 s
 * @return 0 已发起；-1 参数非法或已有事务在进行
 * @note   由 cat1_modem_step() 推进；结果经 cat1_skt_udp_last_rsp() 读取
 */
int cat1_skt_udp_at_cmd(const char *cmd, uint8_t allow_error,
                        uint32_t wait_after_ok_ms, uint32_t total_wait_ms);

/**
 * @brief  上一次 AT 事务的应答原文（指向内部缓冲，调用方不得修改）
 * @note   仅在下一次 AT 事务发起前有效
 */
const char *cat1_skt_udp_last_rsp(void);

/** @brief 强制结束进行中的 AT 事务为 FAIL（OTA 看门狗用） */
void cat1_skt_udp_force_fail_active(void);

/**
 * @brief  非阻塞处理 RX 中 +ECSONMI，经 ECSORF 取出一条 UDP 下行 PDU
 * @return 1 收到一条；0 无数据；-1 参数/解析错误
 */
int cat1_skt_udp_poll_recv(uint8_t *pdu, uint16_t pdu_cap, uint16_t *pdu_len);

/**
 * @brief  绑定 UDP 下行 PDU 解析目标（与 rc_cat1_bridge.s_cat1_tlv 复用）
 */
void cat1_skt_udp_bind_recv_buf(uint8_t *buf, uint16_t cap);

/** @brief  0=丢弃 ECSORF 写入 bind 目标（入队/发送窗口保护） */
void cat1_skt_udp_set_recv_allow(uint8_t allow);


/* ---- RC-HS1 绑定握手：模组在电期间的抽查（独立 AT 事务） ---- */

/** @return 1 = 有握手探测事务正在进行（bridge 用 cat1_modem_step 推进） */
uint8_t cat1_skt_udp_rchs_probe_active(void);

/** 发起一次握手探测：1=已发起；0=当前不可用（忙/未就绪） */
int cat1_skt_udp_rchs_probe_start(void);

/** 探测事务结束：mr 为 cat1_modem_step 的结果；返回 1=握手通过 */
uint8_t cat1_skt_udp_rchs_probe_finish(cat1_modem_result_t mr);

/** @brief  setup 失败后重置，以便重试 */
void cat1_skt_udp_setup_reset(void);

/** OTA 等 downlink 片超时时打印 UART/+ECSONMI 诊断（定因 rx_drop / 拼行 / 无数据） */
void cat1_skt_udp_log_recv_diag(uint16_t req_seq);

#endif /* BSP_CAT1_SKT_UDP_H */
