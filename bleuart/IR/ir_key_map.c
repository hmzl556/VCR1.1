#include "app_heap.h"
/** @file ir_key_map.c
 * @brief Bounded task-context IR queue: standard GY/T 407 NEC STB/TV and learned/RC6 waveforms.
 * NEC repeats use the hardware repeat frame; RC6 repeats resend the SAME frame/toggle.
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
/* Default/alternate STB user codes (GY/T 407 §6.1.3: 0x3A / 0x3C). */
static uint8_t s_ir_user_stb = IRC_USER_STB;
static uint8_t s_ir_user_tv = IRC_USER_TV;
static uint32_t s_tx_ms;
static bool s_sent;
static uint32_t s_repeat_interval=108u;
static bool send_learned(uint8_t key,bool repeat,uint32_t toggle)
{
    ir_raw_t *w=app_heap_alloc(sizeof(*w));bool ok=false,owned=false;uint32_t us=0;unsigned i;
    if(!w)return false;
    if(ir_wave_store_get(key,w)){
        for(i=0;i<w->count;++i)us+=w->widths[i];
        /* toggle 只带 0x8000 位标记：帧内容在 w->frame 里，读槽时已一并取到，
         * 不再为每个按键缓存一份 4 字节帧（RAM 余量不足 32 字节）。 */
        if(w->kind==IR_GEHUA_KIND)ok=ir_rc6_send((w->frame&~0x8000ul)^(toggle&0x8000ul));
        else { ok=ir_rc6_send_wave_owned(w,repeat,0u); owned=ok; }
        s_repeat_interval=(us+999u)/1000u+20u;if(s_repeat_interval<108u)s_repeat_interval=108u;
    }if(!owned)app_heap_free(w);return ok;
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
        /* 只记 toggle 相位；帧内容在发送时从波形记录里取（见 send_learned）。 */
        s_toggle=!s_toggle;
        s_queue[i].frame = s_toggle ? 0x8000u : 0u;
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

    s_repeat_key = 0u;
    /* Voice is never an IR/learning key, including stale stored data. */
    if (!key || key > IR_KEY_COUNT || key == IR_KEY_VOICE) return false;

    /* 机顶盒路径不参与红外学习值（客户确认：学习值只在电视模式生效，
     * 机顶盒键值不得被学习值覆盖）。顺序：下载 irstb → 标准 GY/T 407 表 B.1 NEC → 静默。
     * 学习值只在 ir_send_key_tv() 里查。 */
    if (ir_dl_available(key, false)) {
        return enqueue_dl(key, false);   /* ir_dl_send 内部打印 type=irstb */
    }
    /* K1 电视机电源、K12 电视机业务只走电视机；K16 语音为 BLE-only。 */
    if (key == IR_KEY_TV_POWER || key == IR_KEY_TV_BUSINESS) {
        IR_LOG("[IR] K%u silent (type=irstb, tv-only key)\r\n", (unsigned)key);
        return false;
    }
    cmd = ir_default_cmd(key);
    if (cmd == 0u) {
        IR_LOG("[IR] K%u silent (type=irstb, no standard code)\r\n", (unsigned)key);
        return false;
    }
    if (!enqueue(s_ir_user_stb, cmd, key, TX_NEC)) return false;
    IR_LOG("[IR] nec K%u sent (type=irstb, user=0x%02X, cmd=0x%02X)\r\n",
           (unsigned)key, (unsigned)s_ir_user_stb, (unsigned)cmd);
    return true;
}

bool ir_send_low_battery(void)
{
    s_repeat_key = 0u;
    /* 歌华 V2.5 第 12 章低电告警（非 GY/T 407 标准按键）：保留 RC6 0xC3，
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
        IR_LOG("[IR] learn K%u sent (type=irtv)\r\n", (unsigned)key);
        return true;
    }
    /* ROM 回落：电视机走 NEC 表 + 电视用户码 */
    cmd = ir_default_cmd(key);
    if (cmd == 0u) {
        IR_LOG("[IR] K%u silent (type=irtv, no nec code)\r\n", (unsigned)key);
        return false;
    }
    if (!enqueue(s_ir_user_tv, cmd, key, TX_NEC)) return false;
    IR_LOG("[IR] nec K%u sent (type=irtv, user=0x%02X, cmd=0x%02X)\r\n",
           (unsigned)key, (unsigned)s_ir_user_tv, (unsigned)cmd);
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
    if (s_repeat_idx < 0xFFu) ++s_repeat_idx;
    if(s_repeat_kind==TX_RAW){
        if(!send_learned(key,true,s_repeat_frame))return;
        /* 学习链路的重发同样只打前两次：一次长按每 108 ms 一发，全打会刷屏 */
        if(s_repeat_idx<=2u)IR_LOG("[IR] learn K%u repeat #%u\r\n",(unsigned)key,(unsigned)s_repeat_idx);
    }
    else if (s_repeat_kind == TX_DL) {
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
    else (void)enqueue(s_ir_user_stb, IRC_CMD_PAIR, 0u, TX_NEC);
}
void ir_send_pair_code(void) { ir_send_pair_code_target(false); }

void ir_tx_cancel(void)
{
    s_head = s_count = s_repeat_key = 0u;
    ir_rc6_stop();
    irc_stop();
    (void)ir_rc6_is_busy(); /* Free any stopped raw buffer in task context. */
}
