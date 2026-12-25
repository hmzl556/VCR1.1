/**
 * @file    pm_standby.h
 * @brief   待机态管理 API — 进入/退出待机态
 */

#ifndef _PM_STANDBY_H_
#define _PM_STANDBY_H_

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  进入待机态
 * @note   切换 BLE 连接参数（50ms/lat100）、关闭非必要外设（CAT1 TX、LED）
 */
void pm_standby_enter(void);

/**
 * @brief  退出待机态
 * @note   请求 BLE 工作态连接参数（10~11.25ms/lat40）、恢复外设
 */
void pm_standby_exit(void);

/**
 * @brief  退出待机态（休眠路径）
 * @note   与 pm_standby_exit() 相同地恢复外设/时钟/SDK 定时器，但不恢复
 *         工作态连接参数——休眠若保持连接会继续用待机参数
 */
void pm_standby_exit_for_sleep(void);

/**
 * @brief  应用待机态 BLE 连接参数（50ms/lat100）
 * @note   已连接时调用；休眠保持连接时也复用该参数
 */
void pm_conn_params_set_standby(void);

/**
 * @brief  应用工作态 BLE 连接参数（10~11.25ms/lat40）
 * @note   语音启动或待机退出时调用
 */
void pm_conn_params_set_working(void);

#ifdef __cplusplus
}
#endif

#endif /* _PM_STANDBY_H_ */
