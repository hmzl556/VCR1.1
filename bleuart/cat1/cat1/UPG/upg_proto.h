/**
 * @file upg_proto.h
 * @brief 三模通用遥控器升级协议状态机（GY/T 407-2024 E.1.1 / E.3）
 *
 * P1 阶段实现：双向认证、读取硬件信息与版本信息、升级标志、写指令配置。
 * 键值写入（0x12/0x13 实际落盘）留待 P2。
 */
#ifndef _UPG_PROTO_H_
#define _UPG_PROTO_H_

#include <stdint.h>

/**
 * @brief  是否强制先认证再允许读取/写入
 * @note   P1 联调阶段置 0，便于用手机手工验证 GATT 与读取流程；
 *         接入正式 APP 并确认认证链路后应置 1。
 */
#ifndef UPG_REQUIRE_AUTH
#define UPG_REQUIRE_AUTH   0
#endif

/* 键值下载失败码：失败后用红灯（LED1）闪 N 下告知现场。
 * 客户现场接不到串口，这是唯一能让操作者看到原因的通道；
 * 每码对应一个明确的失败分支，与串口日志里的关键字一一对应。 */
#define UPG_ERR_NONE            0u
#define UPG_ERR_STORE_WRITE     3u   /**< Flash 写入后回读校验失败 */
#define UPG_ERR_PKT_SEQ         5u   /**< 下行包序错乱 */
#define UPG_ERR_CRC_MISMATCH    6u   /**< 终止读写时 CRC2 != CRC1 */
#define UPG_ERR_WRITE_START     8u   /**< 启动写失败（擦扇区/压实/空间不足） */
#define UPG_ERR_SESSION_LOST    9u   /**< 写盘途中链路断开 */

void upg_proto_init(void);

/** @brief 对端已订阅通知：进入会话并主动发起认证 */
void upg_proto_on_link_ready(void);

/** @brief 收到一帧 write_cmd 数据（拷贝已在服务层完成） */
void upg_proto_on_frame(const uint8_t *data, uint16_t len);

/** @brief 周期任务：推进读数据分包、检查会话超时与断连 */
void upg_proto_poll(void);

#endif /* _UPG_PROTO_H_ */
