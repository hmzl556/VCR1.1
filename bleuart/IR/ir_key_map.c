#include "app_heap.h"
/** @file ir_key_map.c
 * @brief Bounded task-context IR queue: Gehua RC6 STB, NEC TV/learned keys.
 * RC6 repeats resend the SAME frame/toggle. New accepted presses toggle once.
 */
#include "ir_key_map.h"
#include "ir_learn.h"
#include "irc.h"
#include "ir_rc6.h"
#include "ir_rc6_encode.h"
#include "gmem.h"
#include "ir_wave_store.h"
#include <stdlib.h>
#include "co_printf.h"
#include "udp_ota.h"
#include "upg_session.h"   /* upg_session_busy — 键值下载会话期间禁止红外发送 */
#include "ir_dl.h"         /* 下载层：APP 下发的 ETV 键值 */
#define TX_CAPACITY 4u
#define TX_NEC 0u
#define TX_RC6 1u
#define TX_RAW 2u
#define TX_DL  3u
#define TX_INTERVAL_MS 108u

typedef struct {
    uint8_t user, cmd, key, kind;
    uint32_t frame;
} tx_t;
static tx_t s_queue[TX_CAPACITY];
static uint8_t s_head, s_count, s_repeat_key, s_repeat_kind;
static uint32_t s_repeat_frame;
/* TX_DL 长按重发计数：0=首帧未重发过，每重发一次 +1。
 * ir_dl_send_repeat 用它区分 A/B（表 E.24 第 11 项的 repeat_mode）。 */
static uint8_t s_repeat_idx;
static bool s_toggle;
/* STB NEC address is retained for the explicit legacy NEC lookup API only.
 * It does not change the Gehua system address 0x26 or protocol. */
static uint8_t s_ir_user_stb = IRC_USER_STB;
static uint8_t s_ir_user_tv = IRC_USER_TV;
static uint32_t s_tx_ms;
static bool s_sent;
static uint32_t s_repeat_interval=108u;
static bool send_learned(uint8_t key,bool repeat,uint32_t frame)
{
    ir_raw_t *w=app_heap_alloc(sizeof(*w));bool ok=false;uint32_t us=0;unsigned i;
    if(!w)return false;
    if(ir_wave_store_get(key,w)){
        if(w->kind==IR_GEHUA_KIND)ok=ir_rc6_send(frame);
        else ok=ir_rc6_send_wave(w,repeat,0u);
        for(i=0;i<w->count;++i)us+=w->widths[i];
        s_repeat_interval=(us+999u)/1000u+20u;if(s_repeat_interval<108u)s_repeat_interval=108u;
    }app_heap_free(w);return ok;
}
bool ir_user_switch_stb(void)
{
    s_ir_user_stb = s_ir_user_stb == IRC_USER_STB ? IRC_USER_STB_ALT : IRC_USER_STB;
    return s_ir_user_stb == IRC_USER_STB;
}
bool ir_user_switch_tv(void)
{
    s_ir_user_tv = s_ir_user_tv == IRC_USER_TV ? IRC_USER_TV_ALT : IRC_USER_TV;
    return s_ir_user_tv == IRC_USER_TV;
}
void ir_user_reset(void)
{
    s_ir_user_stb = IRC_USER_STB; s_ir_user_tv = IRC_USER_TV;
    s_head = s_count = s_repeat_key = 0u;
    /* Do not reset toggle while an already-started frame finishes. */
}
uint8_t ir_user_for_key(uint8_t key)
{ return (key == IR_KEY_TV_BUSINESS || key == IR_KEY_TV_POWER) ? s_ir_user_tv : s_ir_user_stb; }

uint8_t ir_key_silk(uint8_t key)
{
    static const uint8_t map[IR_KEY_COUNT + 1u] = {
        0u,   /* [0]  未用 */
        2u,   /* KEY1  电视机电源   → K2  */
        12u,  /* KEY2  直播业务     → K12 */
        23u,  /* KEY3  电视机业务   → K23 */
        3u,   /* KEY4  确定         → K3  */
        8u,   /* KEY5  左           → K8  */
        9u,   /* KEY6  右           → K9  */
        6u,   /* KEY7  下           → K6  */
        13u,  /* KEY8  主页         → K13 */
        19u,  /* KEY9  返回         → K19 */
        18u,  /* KEY10 菜单         → K18 */
        17u,  /* KEY11 频道+        → K17 */
        10u,  /* KEY12 音量+        → K10 */
        4u,   /* KEY13 频道-        → K4  */
        7u,   /* KEY14 音量-        → K7  */
        16u,  /* KEY15 语音         → K16 */
        5u,   /* KEY16 上           → K5  */
        11u,  /* KEY17 回看         → K11 */
        1u,   /* KEY18 机顶盒电源   → K1  */
        14u,  /* KEY19 静音         → K14 */
        15u,  /* KEY20 数字1        → K15 */
        20u,  /* KEY21 数字2        → K20 */
        21u,  /* KEY22 数字3        → K21 */
        22u,  /* KEY23 数字4        → K22 */
        24u,  /* KEY24 数字5        → K24 */
        25u,  /* KEY25 数字6        → K25 */
        26u,  /* KEY26 数字7        → K26 */
        27u,  /* KEY27 数字8        → K27 */
        28u,  /* KEY28 数字9        → K28 */
        29u,  /* KEY29 数字0        → K29 */
    };

    return (key <= (uint8_t)IR_KEY_COUNT) ? map[key] : key;
}

static bool enqueue(uint8_t user, uint8_t cmd, uint8_t key, uint8_t kind)
{
    uint8_t i;
    if (s_count == TX_CAPACITY || ir_learn_is_active() || udp_ota_session_busy() ||
        upg_session_busy()) return false;
    i = (uint8_t)((s_head + s_count) % TX_CAPACITY);
    s_queue[i].user = user; s_queue[i].cmd = cmd;
    s_queue[i].key = key; s_queue[i].kind = kind;
    s_queue[i].frame = 0u;
    if(kind==TX_RAW){
        uint32_t frame;
        if(ir_wave_store_frame(key,&frame)){s_toggle=!s_toggle;s_queue[i].frame=(frame&~0x8000ul)^(s_toggle?0x8000ul:0u);}
    }
    if (kind == TX_RC6) {
        s_toggle = !s_toggle;
        s_queue[i].frame = ir_rc6_gehua_frame(cmd, s_toggle);
    }
    ++s_count;
    ir_tx_process();
    return true;
}

/**
 * @brief 入队一帧下载值发码
 * @param tv true = 查电视机 irtv，false = 查机顶盒 irstb
 * @note  TX_DL 不使用 user/cmd 字段，借 user 记录目标，避免给 tx_t 增加成员；
 *        发送路径（ir_tx_process / ir_tx_repeat）必须读同一个字段，
 *        否则会入队了却按另一份文件去发。
 */
static bool enqueue_dl(uint8_t key, bool tv)
{
    return enqueue(tv ? 1u : 0u, 0u, key, TX_DL);
}
/* 联调期发码结果日志（量产改 0）：每次按键实际走通的链路打一行，风格统一为
 *   [IR] <来源> key <键号> sent (<细节>)
 * 便于逐键核对"该发哪条链路、发了什么码"。 */
#include "log_level.h"
#define IR_TX_LOG LOG_ON(1)
#if IR_TX_LOG
#define IR_LOG(...) co_printf(__VA_ARGS__)
#else
#define IR_LOG(...) ((void)0)
#endif

bool ir_send_key(uint8_t key)
{
    uint8_t cmd;
    bool learn;

    s_repeat_key = 0u;
    /* Voice is never an IR/learning key, including stale stored data. */
    if (!key || key > IR_KEY_COUNT || key == IR_KEY_VOICE) return false;

    learn = ir_wave_store_has(key);
    /* 下载层查机顶盒那份：irtv/irstb 的选择由调用方（双控路由）决定，
     * 本函数只负责「机顶盒路径」。 */
    if (ir_dl_available(key, false) &&
        (!learn || (uint32_t)ir_dl_seq(false) > ir_wave_store_seq())) {
        return enqueue_dl(key, false);   /* ir_dl_send 内部打印 type=irstb */
    }
    if (learn) {
        if (!enqueue(0u, 0u, key, TX_RAW)) return false;
        IR_LOG("[IR] learn K%u sent (type=irstb)\r\n", (unsigned)ir_key_silk(key));
        return true;
    }
    /* No NEC fallback for unspecified Gehua keys: TV business/replay/voice
     * stay IR-silent unless explicitly learned. BLE is independent. */
    if (!ir_rc6_gehua_command(key, &cmd)) {
        IR_LOG("[IR] K%u silent (type=irstb, no rc6 code)\r\n", (unsigned)ir_key_silk(key));
        return false;
    }
    if (!enqueue(0u, cmd, key, TX_RC6)) return false;
    IR_LOG("[IR] rc6 K%u sent (type=irstb, cmd=0x%02X)\r\n",
           (unsigned)ir_key_silk(key), (unsigned)cmd);
    return true;
}

bool ir_send_low_battery(void)
{
    s_repeat_key = 0u;
    /* 复用 TX_RC6 通道：frame 由歌华 RC6（机顶盒用户码）生成，
     * key 传 0 表示不是物理按键，不参与长按重复。 */
    if (!enqueue(0u, 0xC3u, 0u, TX_RC6)) {
        IR_LOG("[IR] low-battery 0xC3 not queued\r\n");
        return false;
    }
    IR_LOG("[IR] low-battery rc6 cmd=0xC3 sent (type=irstb)\r\n");
    return true;
}

bool ir_send_key_tv(uint8_t key)
{
    uint8_t cmd;
    bool learn;

    s_repeat_key = 0u;
    if (!key || key > IR_KEY_COUNT || key == IR_KEY_VOICE) return false;

    learn = ir_wave_store_has(key);
    /* 下载层查电视机那份 irtv */
    if (ir_dl_available(key, true) &&
        (!learn || (uint32_t)ir_dl_seq(true) > ir_wave_store_seq())) {
        return enqueue_dl(key, true);    /* ir_dl_send 内部打印 type=irtv */
    }
    if (learn) {
        if (!enqueue(0u, 0u, key, TX_RAW)) return false;
        IR_LOG("[IR] learn K%u sent (type=irtv)\r\n", (unsigned)ir_key_silk(key));
        return true;
    }
    /* ROM 回落：电视机走 NEC 表 + 电视用户码 */
    cmd = ir_default_cmd(key);
    if (cmd == 0u) {
        IR_LOG("[IR] K%u silent (type=irtv, no nec code)\r\n", (unsigned)ir_key_silk(key));
        return false;
    }
    if (!enqueue(s_ir_user_tv, cmd, key, TX_NEC)) return false;
    IR_LOG("[IR] nec K%u sent (type=irtv, user=0x%02X, cmd=0x%02X)\r\n",
           (unsigned)ir_key_silk(key), (unsigned)s_ir_user_tv, (unsigned)cmd);
    return true;
}
void ir_tx_process(void)
{
    uint32_t now = app_now_ms();
    bool nec_busy = irc_is_busy();
    bool rc6_busy = ir_rc6_is_busy();
    tx_t *item;
    bool started;
    if (udp_ota_session_busy() || upg_session_busy()) { ir_tx_cancel(); return; }
    if (!s_count || nec_busy || rc6_busy || ir_learn_is_active() ||
        (s_sent && now - s_tx_ms < s_repeat_interval)) return;
    item = &s_queue[s_head];
    started = item->kind == TX_RAW ? send_learned(item->key,false,item->frame) :
        (item->kind == TX_DL ? ir_dl_send(item->key, item->user != 0u) :
        (item->kind == TX_RC6 ? ir_rc6_send(item->frame) : irc_send(item->user, item->cmd)));
    if(item->kind!=TX_RAW)s_repeat_interval=108u;
    if (started) {
        s_repeat_key = item->key; s_repeat_kind = item->kind;
        /* TX_DL 借 user 记目标（0=irstb 1=irtv）；重复发送需要同一目标，
         * 复用 s_repeat_frame 保存，避免为队列再加字段。 */
        s_repeat_frame = (item->kind == TX_DL) ? (uint32_t)item->user : item->frame;
        s_repeat_idx = 0u;      /* 新一轮按键：长按重发计数从首帧开始 */
        s_head = (uint8_t)((s_head + 1u) % TX_CAPACITY);
        --s_count;
        s_tx_ms = now; s_sent = true;
    } else {
        /* Idle start failure means invalid storage/allocation/configuration,
         * not a live transmitter. Drop it so sleep/learning cannot be wedged
         * forever behind a frame that can never start. */
        s_head=(uint8_t)((s_head+1u)%TX_CAPACITY);--s_count;s_repeat_key=0;
        co_printf("[IR] TX start failed; frame dropped\r\n");
    }
}
void ir_tx_repeat(uint8_t key)
{
    uint32_t now = app_now_ms();
    if (!key || key != s_repeat_key || s_count || ir_learn_is_active() ||
        udp_ota_session_busy() || upg_session_busy() ||
        now - s_tx_ms < s_repeat_interval || irc_is_busy() || ir_rc6_is_busy()) return;
    if(s_repeat_kind==TX_RAW){if(!send_learned(key,true,s_repeat_frame))return;}
    else if (s_repeat_kind == TX_DL) {
        if (s_repeat_idx < 0xFFu) ++s_repeat_idx;
        if (!ir_dl_send_repeat(key, s_repeat_frame != 0u, s_repeat_idx)) return;
    }
    else if (s_repeat_kind == TX_RC6) {
        if (!ir_rc6_send(s_repeat_frame)) return;
    } else irc_send_repeat();
    s_tx_ms = now;
}
void ir_tx_release(void) { s_repeat_key = 0u; }
bool ir_tx_pending(void)
{
    bool nec_busy = irc_is_busy();
    bool rc6_busy = ir_rc6_is_busy();
    return s_count != 0u || nec_busy || rc6_busy;
}
void ir_send_pair_code_target(bool television)
{
    s_count = 0u; s_head = 0u; s_repeat_key = 0u;
    if (television) (void)enqueue(s_ir_user_tv, IRC_CMD_PAIR, 0u, TX_NEC);
    else (void)enqueue(0u, 0xADu, 0u, TX_RC6);
}
void ir_send_pair_code(void) { ir_send_pair_code_target(false); }

void ir_tx_cancel(void)
{
    s_head = s_count = s_repeat_key = 0u;
    ir_rc6_stop();
    irc_stop();
    (void)ir_rc6_is_busy(); /* Free any stopped raw buffer in task context. */
}
