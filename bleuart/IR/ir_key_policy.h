#ifndef IR_KEY_POLICY_H
#define IR_KEY_POLICY_H

#include "key_ids.h"     /* TASK_KEYSCAN_* 语义别名 */

/*
 * 可学习键白名单（16 键）。不可学习的键：
 *   数字键 K15、K20..K29 —— 红外无意义，且省 Flash
 *   语音   K16           —— BLE-only，没有红外波形
 *   业务键 K12、K23       —— 承载「切控制对象」语义，学习值会盖掉它
 *
 * 槽位号 = Flash 波形区内的记录序号。顺序一旦发布不得再改动，
 * 否则已学习的数据会错位（改序等于要求用户重新学习）。
 *   slot 0..15 ↔ K1 K2 K3 K4 K5 K6 K7 K8 K9 K10 K11 K13 K14 K17 K18 K19
 */
#define IR_LEARN_SLOT_NONE   0xFFu
#define IR_LEARN_SLOT_COUNT  16u

/** @brief 键号 → 波形槽位；不可学习返回 IR_LEARN_SLOT_NONE */
static unsigned ir_key_slot(unsigned key)
{
    switch (key) {
    case TASK_KEYSCAN_TV_POWER:  return 0u;
    case TASK_KEYSCAN_STB_POWER: return 1u;
    case TASK_KEYSCAN_OK:        return 2u;
    case TASK_KEYSCAN_CH_DOWN:   return 3u;
    case TASK_KEYSCAN_UP:        return 4u;
    case TASK_KEYSCAN_DOWN:      return 5u;
    case TASK_KEYSCAN_VOL_DOWN:  return 6u;
    case TASK_KEYSCAN_LEFT:      return 7u;
    case TASK_KEYSCAN_RIGHT:     return 8u;
    case TASK_KEYSCAN_VOL_UP:    return 9u;
    case TASK_KEYSCAN_REPLAY:    return 10u;
    case TASK_KEYSCAN_HOME:      return 11u;
    case TASK_KEYSCAN_MUTE:      return 12u;
    case TASK_KEYSCAN_CH_UP:     return 13u;
    case TASK_KEYSCAN_MENU:      return 14u;
    case TASK_KEYSCAN_BACK:      return 15u;
    default:                     return IR_LEARN_SLOT_NONE;
    }
}

/** @brief 波形槽位 → 键号；越界返回 0 */
static unsigned ir_key_from_slot(unsigned slot)
{
    switch (slot) {
    case 0u:  return TASK_KEYSCAN_TV_POWER;
    case 1u:  return TASK_KEYSCAN_STB_POWER;
    case 2u:  return TASK_KEYSCAN_OK;
    case 3u:  return TASK_KEYSCAN_CH_DOWN;
    case 4u:  return TASK_KEYSCAN_UP;
    case 5u:  return TASK_KEYSCAN_DOWN;
    case 6u:  return TASK_KEYSCAN_VOL_DOWN;
    case 7u:  return TASK_KEYSCAN_LEFT;
    case 8u:  return TASK_KEYSCAN_RIGHT;
    case 9u:  return TASK_KEYSCAN_VOL_UP;
    case 10u: return TASK_KEYSCAN_REPLAY;
    case 11u: return TASK_KEYSCAN_HOME;
    case 12u: return TASK_KEYSCAN_MUTE;
    case 13u: return TASK_KEYSCAN_CH_UP;
    case 14u: return TASK_KEYSCAN_MENU;
    case 15u: return TASK_KEYSCAN_BACK;
    default:  return 0u;
    }
}

/** @brief 该键是否允许红外学习 */
static unsigned ir_key_learnable(unsigned key)
{
    return (ir_key_slot(key) != IR_LEARN_SLOT_NONE) ? 1u : 0u;
}

#endif
