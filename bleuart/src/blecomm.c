#include "app_gatt_safe.h"
#include <string.h>
#include "gmem.h"
#include "cs_core.h"
#include "co_printf.h"

#define VOICE_SBC_TS_STEP_MS  (8U)

/* 语音每帧 76B 通知在 SDK 里要占约 112B（入队 len+12 + 16B FSM 节点 + 块头），
 * 125 帧/s ≈ 14KB/s，而 C 堆总共 8192B。2026-12-16 安卓实测：链路只出 48 帧/s，
 * 待发通知把堆吃光 → SDK 连打一串 "malloc fail"（cs.lib host\portings\tmp_mem.c），
 * 语音丢 61%。所以提交前先留 1KB 余量给 CAT1 组帧(608B)/AT/OTA —— 宁可语音丢帧，
 * 也不能把堆榨干（历史上 malloc fail 之后紧跟 HardFault 冷启动）。
 * 注意 ret 仍保留最后一次提交的返回码，不区分是不是堆保护挡下的。 */
#define VOICE_HEAP_RESERVE_BYTES  (1024U)

/* 限流从"硬 8ms"改成令牌桶：时间每过 1ms 攒 1ms 额度，每提交一帧扣 8ms，额度封顶 16ms
 * （最多补发 2 帧）。2026-12-16 实测丢帧 21~25% 且手机侧缺口全是"缺 1 帧"：DMA 帧距是
 * 8.13ms，app_now_ms() 只有 1ms 粒度，处理时刻又随主循环抖动 0~2ms，于是"上一帧晚 1ms
 * + 这一帧准点"就量成 7ms 被旧判据丢掉。有了余额，7ms 的那帧用上次攒下的补上，不再丢；
 * 主循环真被卡住时额度最多只攒到 16ms，所以"防突发堆满 8KB 堆"的能力照旧保留；长期速率
 * 仍是 125 帧/s（每帧固定扣 8ms）。 */
#define VOICE_SBC_CREDIT_MAX_MS   (16U)

static uint32_t g_voice_sbc_seq = 0;
static uint32_t g_voice_sbc_ts = 0;
static uint8_t s_voice_sbc_packet[247];
static uint32_t s_voice_last_ms,s_voice_submitted,s_voice_dropped,s_voice_no_link;
/* drop 的三个来源分开计数，现场一眼就能分清是主循环抖动、堆不够还是链路拒绝 */
static uint32_t s_voice_drop_gap;   /* 令牌桶额度不足（主循环抖动/被卡住） */
static uint32_t s_voice_drop_heap;  /* 堆余量不足 VOICE_HEAP_RESERVE_BYTES */
static uint32_t s_voice_drop_err;   /* app_gatt_notify 返回非 GATT_OK */
static uint32_t s_voice_credit_ms;  /* 令牌桶额度（ms），随真实时间累加、封顶 16 */
static uint8_t s_voice_sent;
static int s_voice_last_error;

static void bleSendVoiceStateFrame(uint8_t cmd)
{
	const uint8_t *payload = NULL;
	uint8_t len = 0;

	if (bleConnectOk != 0xa6 || !bleSendEn) return;
	if (!dtss_peer || !dtss_chr) return;

	if (cmd == 0x01) {
		payload = (const uint8_t *)"START";
		len = 5;
	} else if (cmd == 0x02) {
		payload = (const uint8_t *)"AUDIOEND";
		len = 8;
	} else {
		return;
	}

	app_gatt_notify(dtss_peer, dtss_chr, (uint8_t *)payload, len);
}

void bleSendVoiceSbcFrame(const uint8_t *buf, uint16_t len)
{
	uint32_t seq;
	uint32_t timestamp;
	uint16_t total_len;
	uint32_t now;

	if (!buf || len == 0) return;
	if (bleConnectOk != 0xa6 || !bleSendEn || !dtss_peer || !dtss_chr) {++s_voice_no_link;return;}

	/* 令牌桶：把这次与上次的间隔折成额度（封顶 16ms），一帧扣 8ms（见文件头说明） */
	now = app_now_ms();
	if (s_voice_sent != 0U) {
		s_voice_credit_ms += now - s_voice_last_ms;
		if (s_voice_credit_ms > VOICE_SBC_CREDIT_MAX_MS) {
			s_voice_credit_ms = VOICE_SBC_CREDIT_MAX_MS;
		}
	}
	s_voice_last_ms = now;
	s_voice_sent = 1U;
    if(s_voice_credit_ms<VOICE_SBC_TS_STEP_MS){++g_voice_sbc_seq;g_voice_sbc_ts+=VOICE_SBC_TS_STEP_MS;++s_voice_dropped;++s_voice_drop_gap;return;}
	s_voice_credit_ms -= VOICE_SBC_TS_STEP_MS;
    /* 堆余量不足就先丢这一帧（seq/ts 照常 +1/+8，接收端靠自己补），别把 SDK 逼到 malloc fail */
    if(heap_can_alloc(VOICE_HEAP_RESERVE_BYTES)==0U){++g_voice_sbc_seq;g_voice_sbc_ts+=VOICE_SBC_TS_STEP_MS;++s_voice_dropped;++s_voice_drop_heap;return;}

	if (len > (uint16_t)(sizeof(s_voice_sbc_packet) - 8U)) {
		len = (uint16_t)(sizeof(s_voice_sbc_packet) - 8U);
	}

	seq = g_voice_sbc_seq++;
	timestamp = g_voice_sbc_ts;
	g_voice_sbc_ts += VOICE_SBC_TS_STEP_MS;
	total_len = (uint16_t)(8U + len);

	s_voice_sbc_packet[0] = (uint8_t)(seq >> 24);
	s_voice_sbc_packet[1] = (uint8_t)(seq >> 16);
	s_voice_sbc_packet[2] = (uint8_t)(seq >> 8);
	s_voice_sbc_packet[3] = (uint8_t)(seq);
	s_voice_sbc_packet[4] = (uint8_t)(timestamp >> 24);
	s_voice_sbc_packet[5] = (uint8_t)(timestamp >> 16);
	s_voice_sbc_packet[6] = (uint8_t)(timestamp >> 8);
	s_voice_sbc_packet[7] = (uint8_t)(timestamp);
	memcpy(&s_voice_sbc_packet[8], buf, len);
    s_voice_last_error=app_gatt_notify(dtss_peer,dtss_chr,s_voice_sbc_packet,(uint8_t)total_len);
    if(s_voice_last_error==GATT_OK)++s_voice_submitted;else {++s_voice_dropped;++s_voice_drop_err;}
}

void bleResetVoiceSbcSeq(void)
{
	g_voice_sbc_seq = 0;
	g_voice_sbc_ts = 0;
    s_voice_last_ms=s_voice_submitted=s_voice_dropped=s_voice_no_link=0;
    s_voice_drop_gap=s_voice_drop_heap=s_voice_drop_err=0;
    s_voice_credit_ms=VOICE_SBC_TS_STEP_MS;   /* 起手一帧的额度 */
    s_voice_sent=0;s_voice_last_error=0;
}

void bleSendVoiceStartFrame(void)
{
	co_printf("[VOICE] start subscribed=%u\r\n",(unsigned)(bleSendEn && dtss_peer && dtss_chr));
	bleSendVoiceStateFrame(0x01);
}

void bleSendVoiceEndFrame(void)
{
	bleSendVoiceStateFrame(0x02);
    /* gap=令牌桶额度不足（主循环抖动或被卡住）/ heap=堆余量不足被保护挡下 / err=notify 被拒；
     * maxblk=结束时最大可分配档位，用来判断堆到底还剩多少。 */
    co_printf("[VOICE] end submit=%u drop=%u gap=%u heap=%u err=%u maxblk=%u blocked=%u ret=%d\r\n",
              (unsigned)s_voice_submitted,(unsigned)s_voice_dropped,
              (unsigned)s_voice_drop_gap,(unsigned)s_voice_drop_heap,(unsigned)s_voice_drop_err,
              (unsigned)heap_largest_block(),(unsigned)s_voice_no_link,s_voice_last_error);
}
