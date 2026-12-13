#ifndef _TASK_BLE_H_
#define _TASK_BLE_H_

#include <stdint.h>

void task_ble_entry(void *pvParameters);

/** 初始化 BLE 栈/GATT/GAP，不启动广播；OTA 会话期间并行 HID 时使用 */
uint8_t ble_stack_init_only(void);

/** BLE 任务栈峰值占用（字节）与总容量（字节），用于判断 3KB 是否够用 */
uint32_t ble_task_stack_peak_used(void);
uint32_t ble_task_stack_bytes(void);

#endif /* _TASK_BLE_H_ */
