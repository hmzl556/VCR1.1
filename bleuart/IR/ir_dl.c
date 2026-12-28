/**
 * @file ir_dl.c
 * @brief 红外「下载层」：用 APP 下发的 ETV 键值发码
 *
 * 数据流：upg_store（Flash 覆盖层）→ etv 解析 → etv_encode 波形 → ir_rc6 发送
 * 全程按需读 Flash，ir_raw_t 从堆上临时申请（与学习值发送同一套路），零静态 RAM。
 */
#include "ir_dl.h"
#include "app_heap.h"       /* app_heap_alloc / app_heap_free */
#include "ir_raw.h"
#include "ir_rc6.h"
#include "ir_key_map.h"     /* IR_KEY_COUNT */
#include "irc.h"            /* irc_is_busy — 诊断用 */
#include "ir_learn.h"       /* ir_learn_is_active — 诊断用 */
#include "gmem.h"
#include "co_printf.h"
#include "etv.h"
#include "upg_store.h"
#include <string.h>

/**
 * @brief 物理键号 → 表 B.1 功能序号
 * @note  下标即原理图丝印号（与 app_keyscan.h 的 keyscan_map、task_keyscan.h
 *        的语义别名同一套编号）。文件里的映射表按表 B.1 序号组织，所以这里
 *        只做「丝印号 → 序号」的一次转换。
 */
static const uint8_t s_key_no[IR_KEY_COUNT + 1u] =
{
    0u,   /* [0]  未用          */
    1u,   /* [1]  K1  电视机电源 */
    1u,   /* [2]  K2  机顶盒电源 */
    5u,   /* [3]  K3  确定       */
    19u,  /* [4]  K4  频道-      */
    8u,   /* [5]  K5  上         */
    9u,   /* [6]  K6  下         */
    15u,  /* [7]  K7  音量-      */
    10u,  /* [8]  K8  左         */
    11u,  /* [9]  K9  右         */
    14u,  /* [10] K10 音量+      */
    20u,  /* [11] K11 回看       */
    3u,   /* [12] K12 电视机业务 */
    4u,   /* [13] K13 主页       */
    16u,  /* [14] K14 静音       */
    21u,  /* [15] K15 数字1      */
    13u,  /* [16] K16 语音       */
    18u,  /* [17] K17 频道+      */
    7u,   /* [18] K18 菜单       */
    6u,   /* [19] K19 返回       */
    22u,  /* [20] K20 数字2      */
    23u,  /* [21] K21 数字3      */
    24u,  /* [22] K22 数字4      */
    2u,   /* [23] K23 机顶盒业务（直播业务） */
    25u,  /* [24] K24 数字5      */
    26u,  /* [25] K25 数字6      */
    27u,  /* [26] K26 数字7      */
    28u,  /* [27] K27 数字8      */
    29u,  /* [28] K28 数字9      */
    30u,  /* [29] K29 数字0      */
};

/**
 * @brief 物理键 → 按键表条目
 * @note  真实链路：物理键 → 表 B.1 序号 → 文件映射表 → key_id → 按键表。
 *        文件未带映射表时，退回把表 B.1 序号直接当 key_id。
 */
static bool dl_find(const etv_file_t *f, uint8_t key, etv_key_t *k)
{
    uint16_t id;

    if (key == 0u || key > IR_KEY_COUNT) {
        return false;
    }
    if (etv_map_lookup(f, s_key_no[key], &id)) {
        return etv_find_key(f, id, k);
    }
    return etv_find_key(f, (uint16_t)s_key_no[key], k);
}

/** @brief 该按键查哪份文件：电视机键查 irtv，其余查 irstb */
static upg_store_type_t file_of(bool tv)
{
    return tv ? UPG_ST_IRTV : UPG_ST_IRSTB;
}

uint8_t ir_dl_key_no(uint8_t key)
{
    if (key == 0u || key > IR_KEY_COUNT) {
        return 0u;
    }
    return s_key_no[key];
}

bool ir_dl_file_available(bool tv)
{
    etv_file_t f;

    return etv_open(&f, file_of(tv));
}

bool ir_dl_available(uint8_t key, bool tv)
{
    etv_file_t f;
    etv_key_t k;

    if (key == 0u) {
        return false;
    }
    if (!etv_open(&f, file_of(tv))) {
        return false;
    }
    return dl_find(&f, key, &k);
}

uint16_t ir_dl_seq(bool tv)
{
    return upg_store_seq_of(file_of(tv));
}

/** @brief 重复码的 key id（表 E.24 第 11 项：固定 1002，所有按键共用同一条） */
#define DL_REPEAT_KEY_ID 1002u

/**
 * @brief 发一帧下载值
 * @param rep_idx 0 = 首帧（按键编码 A）；>0 = 第 N 次长按重发
 * @note  长按重发按文件头的 repeat_mode 决定发 A 还是 B（表 E.24 第 11 项）：
 *        0=AAAA 恒发 A、1=ABBB 首帧后全发 B、2=ABAB 交替。
 */
static bool dl_send(uint8_t key, bool tv, uint8_t rep_idx)
{
    etv_file_t f;
    etv_table_t t;
    etv_key_t k;
    ir_raw_t *w;
    uint16_t period;
    bool rep_b = false;
    bool ok = false;

    if (key == 0u || !etv_open(&f, file_of(tv))) {
        return false;
    }
    if (!dl_find(&f, key, &k)) {
        co_printf("[IR] no entry for K%u (type=%s, map=%u)\r\n",
                  (unsigned)key, tv ? "irtv" : "irstb", (unsigned)f.map_num);
        return false;
    }
    if (rep_idx != 0u && f.repeat_mode != 0u) {
        rep_b = (f.repeat_mode == 1u)
             || (f.repeat_mode == 2u && (rep_idx & 1u) != 0u);
        if (rep_b) {
            etv_key_t rk;

            if (etv_find_key(&f, DL_REPEAT_KEY_ID, &rk)) {
                k = rk;
            } else {
                rep_b = false;   /* 文件没带重复码条目：只能退回重发按键编码 */
            }
        }
    }
    /* 只打前两次：长按每 108 ms 一次，全打会刷屏。AAAA 也打印，便于联调确认重发。 */
    if (rep_idx != 0u && rep_idx <= 2u) {
        co_printf("[IR] download K%u repeat #%u (type=%s, mode=%u %c)\r\n",
                  (unsigned)key, (unsigned)rep_idx, tv ? "irtv" : "irstb",
                  (unsigned)f.repeat_mode, rep_b ? 'B' : 'A');
    }
    if (!etv_read_table(&f, k.table_index, &t)) {
        return false;
    }
    period = etv_period_ticks(etv_carrier_hz(f.ratio_freq));
    if (period < 1067u || period > 3200u) {
        period = 1684u;              /* 载波未知/越界时按 38 kHz 兜底 */
    }

    w = app_heap_alloc(sizeof(*w));
    if (w == NULL) {
        return false;
    }
    memset(w, 0, sizeof(*w));
    if (etv_encode(&t, &k, f.scale, w->widths, IR_RAW_MAX, &w->count)) {
        w->period_ticks = period;
        w->kind = IR_RAW_KIND;
        w->frame = 0u;
        /* 占空比按文件头的 ratio_freq 低 4bit（1/2、1/3、1/4、1/5），
         * 未知时 ir_rc6 内部按 1/3 兜底 */
        ok = ir_rc6_send_wave_owned(w, false, etv_duty_percent(f.ratio_freq));
        if (!ok) {
            /* 逐项拆开 ir_raw_valid 的判据，定位到底是哪一条不满足 */
            uint32_t total = 0u;
            uint16_t mn = 0xFFFFu;
            uint16_t i;

            for (i = 0u; i < w->count && i < IR_RAW_MAX; ++i) {
                total += w->widths[i];
                if (w->widths[i] < mn) {
                    mn = w->widths[i];
                }
            }
            co_printf("[IR] diag c=%u p=%u k=%lu f=%08lX w0=%u mn=%u tot=%lu | fail c=%d p=%d k=%d mn=%d t=%d\r\n",
                      (unsigned)w->count, (unsigned)w->period_ticks,
                      (unsigned long)w->kind, (unsigned long)w->frame,
                      (unsigned)w->widths[0], (unsigned)mn, (unsigned long)total,
                      (w->count < 7u || w->count > IR_RAW_MAX || !(w->count & 1u)) ? 1 : 0,
                      (w->period_ticks < 1067u || w->period_ticks > 3200u) ? 1 : 0,
                      (w->kind > IR_NEC_KIND) ? 1 : 0,
                      (mn < 80u) ? 1 : 0,
                      (total > 250000u || w->widths[0] < 500u) ? 1 : 0);
        }
    } else {
        co_printf("[IR] encode fail: enc=%u bits=%u col=%u scale=%u\r\n",
                  (unsigned)t.enc, (unsigned)t.data_bit_num,
                  (unsigned)t.col_num, (unsigned)f.scale);
    }
    if (!ok) app_heap_free(w);   /* 成功后波形所有权已交给 ir_rc6，发送结束再释放 */
    if (ok && rep_idx == 0u) {
        co_printf("[IR] download K%u sent (type=%s)\r\n",
                  (unsigned)key, tv ? "irtv" : "irstb");
    }
    return ok;
}

bool ir_dl_send(uint8_t key, bool tv)
{
    return dl_send(key, tv, 0u);
}

bool ir_dl_send_repeat(uint8_t key, bool tv, uint8_t rep_idx)
{
    return dl_send(key, tv, rep_idx);
}
