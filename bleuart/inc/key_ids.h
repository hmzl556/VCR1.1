#ifndef _KEY_IDS_H_
#define _KEY_IDS_H_

/*
 * 按键语义别名（GY/T 407-2024 附录 B）—— 全工程唯一的键号定义。
 *
 * 键号 == 原理图丝印号（见 app_keyscan.h 的 keyscan_map）：Kn 即丝印 Kn。
 * 业务代码一律使用下列别名，禁止直接写数字，换键位时只改本表。
 *
 * 本文件刻意不 include 任何其它头文件，以便被 task_keyscan.h、
 * ir_key_map.h、ir_key_policy.h 等各处安全包含，不会形成循环依赖。
 */

#define TASK_KEYSCAN_TV_POWER       1U   /* K1  电视机电源（右红，固定控电视） */
#define TASK_KEYSCAN_STB_POWER      2U   /* K2  机顶盒电源（左黑，固定控机顶盒） */
#define TASK_KEYSCAN_OK             3U   /* K3  确定     序号5  */
#define TASK_KEYSCAN_CH_DOWN        4U   /* K4  频道-    序号19 */
#define TASK_KEYSCAN_UP             5U   /* K5  上       序号8  */
#define TASK_KEYSCAN_DOWN           6U   /* K6  下       序号9  */
#define TASK_KEYSCAN_VOL_DOWN       7U   /* K7  音量-    序号15 */
#define TASK_KEYSCAN_LEFT           8U   /* K8  左       序号10 */
#define TASK_KEYSCAN_RIGHT          9U   /* K9  右       序号11 */
#define TASK_KEYSCAN_VOL_UP         10U  /* K10 音量+    序号14 */
#define TASK_KEYSCAN_REPLAY         11U  /* K11 回看     序号20 */
#define TASK_KEYSCAN_TV_BUSINESS    12U  /* K12 电视机业务（OTT 黑）序号3 */
#define TASK_KEYSCAN_HOME           13U  /* K13 主页     序号4  */
#define TASK_KEYSCAN_MUTE           14U  /* K14 静音     序号16 */
#define TASK_KEYSCAN_DIGIT1         15U  /* K15 数字1    序号21 */
#define TASK_KEYSCAN_VOICE          16U  /* K16 语音     序号13（BLE-only） */
#define TASK_KEYSCAN_CH_UP          17U  /* K17 频道+    序号18 */
#define TASK_KEYSCAN_MENU           18U  /* K18 菜单     序号7  */
#define TASK_KEYSCAN_BACK           19U  /* K19 返回     序号6  */
#define TASK_KEYSCAN_DIGIT2         20U  /* K20 数字2    序号22 */
#define TASK_KEYSCAN_DIGIT3         21U  /* K21 数字3    序号23 */
#define TASK_KEYSCAN_DIGIT4         22U  /* K22 数字4    序号24 */
#define TASK_KEYSCAN_LIVE           23U  /* K23 机顶盒业务（绿/看电视）序号2 */
#define TASK_KEYSCAN_DIGIT5         24U  /* K24 数字5    序号25 */
#define TASK_KEYSCAN_DIGIT6         25U  /* K25 数字6    序号26 */
#define TASK_KEYSCAN_DIGIT7         26U  /* K26 数字7    序号27 */
#define TASK_KEYSCAN_DIGIT8         27U  /* K27 数字8    序号28 */
#define TASK_KEYSCAN_DIGIT9         28U  /* K28 数字9    序号29 */
#define TASK_KEYSCAN_DIGIT0         29U  /* K29 数字0    序号30 */

#endif /* _KEY_IDS_H_ */
