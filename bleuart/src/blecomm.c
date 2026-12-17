#include "app_gatt_safe.h"
#include <string.h>
#include "gmem.h"
#include "cs_core.h"
#include "co_printf.h"

#define VOICE_SBC_TS_STEP_MS  (8U)

/* 一包多帧（GY/T 407 附录 D.2「语音数据包应包含完整的一帧或多帧语音数据」）。
 * 一次 notify 打 VOICE_SBC_FRAMES_PER_PACKET 帧 SBC，包率 125 → 41.7 包/s：2026-12-17
 * 实测链路只有 98~125 包/s（nRF Connect 手机端），单帧/包时正好卡在临界线，一抖就顶满
 * 队列丢帧；打包后链路有 2 倍以上余量。包头仍是 SN(4B)+TS(4B)，写的是**包内第 1 帧**
 * 的值，其后各帧 SN 顺序 +1、TS 每帧 +8 ms；接收端按 (总长-8)/帧长 得帧数（SBC 帧长由
 * 编码配置固定：16 块/8 子带/单声道/bitpool 30 = 68 B）。尾部不足一包的帧在
 * bleSendVoiceEndFrame() 里补发。*/
#define VOICE_SBC_FRAMES_PER_PACKET  (3U)
#define VOICE_SBC_FRAME_MAX          (68U)
#define VOICE_SBC_PACKET_BYTES       (8U + VOICE_SBC_FRAMES_PER_PACKET * VOICE_SBC_FRAME_MAX)

/* 语音一包 3 帧（212B 通知）在 SDK 里要占约 240B（入队 len+12 + 16B FSM 节点 + 块头），
 * 41.7 包/s ≈ 10KB/s（单帧/包时是 125 包/s × 112B ≈ 14KB/s），而 C 堆总共 8192B。
 * 2026-12-16 安卓实测：链路只出 48 帧/s，待发通知把堆吃光 → SDK 连打一串 "malloc fail"
 * （cs.lib host\portings\tmp_mem.c），语音丢 61%。所以提交前先留 1KB 余量给 CAT1
 * 组帧(608B)/AT/OTA —— 宁可语音丢帧，也不能把堆榨干（历史上 malloc fail 之后紧跟
 * HardFault 冷启动）。
 * 注意 ret 仍保留最后一次提交的返回码，不区分是不是堆保护挡下的。 */
#define VOICE_HEAP_RESERVE_BYTES  (1024U)

/* 限流从"硬 8ms"改成令牌桶：时间每过 1ms 攒 1ms 额度，每收一帧扣 8ms，额度封顶 16ms
 * （最多补发 2 帧）。2026-12-16 实测丢帧 21~25% 且手机侧缺口全是"缺 1 帧"：DMA 帧距是
 * 8.13ms，app_now_ms() 只有 1ms 粒度，处理时刻又随主循环抖动 0~2ms，于是"上一帧晚 1ms
 * + 这一帧准点"就量成 7ms 被旧判据丢掉。有了余额，7ms 的那帧用上次攒下的补上，不再丢；
 * 主循环真被卡住时额度最多只攒到 16ms，所以"防突发堆满 8KB 堆"的能力照旧保留；长期速率
 * 仍是 125 帧/s（每帧固定扣 8ms，即一包 3 帧 = 41.7 包/s）。 */
#define VOICE_SBC_CREDIT_MAX_MS   (16U)

static uint32_t g_voice_sbc_seq = 0;
static uint32_t g_voice_sbc_ts = 0;
static uint8_t s_voice_sbc_packet[VOICE_SBC_PACKET_BYTES];
static uint8_t s_voice_pkt_frames;      /* 当前包里已攒的帧数 0~3 */
static uint8_t s_voice_pkt_frame_len;   /* 当前包的每帧字节数 */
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

static void voice_pkt_reset(void)
{
	s_voice_pkt_frames = 0U;
	s_voice_pkt_frame_len = 0U;
}

/* 把攒好的这一包提交出去。堆余量不足就整包丢掉 —— 包内各帧的 seq/ts 早已按帧 +1/+8，
 * 缺口接收端自己补。submit/drop 一律按**帧**计数，和单帧/包时代的口径一致。 */
static void voice_pkt_submit(void)
{
	uint32_t n;
	uint32_t seq;
	uint32_t ts;
	uint16_t total_len;

	n = (uint32_t)s_voice_pkt_frames;
	if (n == 0U) return;

	total_len = (uint16_t)(8U + n * (uint32_t)s_voice_pkt_frame_len);
	if (heap_can_alloc(VOICE_HEAP_RESERVE_BYTES) == 0U) {
		s_voice_dropped += n;
		s_voice_drop_heap += n;
		voice_pkt_reset();
		return;
	}

	/* 包头 SN/TS 取包内第 1 帧：g_voice_sbc_seq/ts 每收一帧（含被 gap 丢的）都 +1/+8，
	 * 所以包内 n 帧就是最后 n 次自增。 */
	seq = g_voice_sbc_seq - n;
	ts = g_voice_sbc_ts - n * VOICE_SBC_TS_STEP_MS;
	s_voice_sbc_packet[0] = (uint8_t)(seq >> 24);
	s_voice_sbc_packet[1] = (uint8_t)(seq >> 16);
	s_voice_sbc_packet[2] = (uint8_t)(seq >> 8);
	s_voice_sbc_packet[3] = (uint8_t)(seq);
	s_voice_sbc_packet[4] = (uint8_t)(ts >> 24);
	s_voice_sbc_packet[5] = (uint8_t)(ts >> 16);
	s_voice_sbc_packet[6] = (uint8_t)(ts >> 8);
	s_voice_sbc_packet[7] = (uint8_t)(ts);

	s_voice_last_error = app_gatt_notify(dtss_peer, dtss_chr, s_voice_sbc_packet, (uint8_t)total_len);
	if (s_voice_last_error == GATT_OK) {
		s_voice_submitted += n;
	} else {
		s_voice_dropped += n;
		s_voice_drop_err += n;
	}
	voice_pkt_reset();
}

void bleSendVoiceSbcFrame(const uint8_t *buf, uint16_t len)
{
	uint32_t now;
	uint16_t off;

	if (!buf || len == 0) return;
	if (bleConnectOk != 0xa6 || !bleSendEn || !dtss_peer || !dtss_chr) {++s_voice_no_link;return;}
	if (len > VOICE_SBC_FRAME_MAX) len = VOICE_SBC_FRAME_MAX;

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
    if(s_voice_credit_ms<VOICE_SBC_TS_STEP_MS){
        /* 半包先发掉：包内各帧的 SN 必须连续（包头 SN 是第一帧，其余靠 +1 推），
         * 这里不先冲掉，被 gap 丢掉的这一帧就会在包里留下空号。 */
        voice_pkt_submit();
        ++g_voice_sbc_seq;g_voice_sbc_ts+=VOICE_SBC_TS_STEP_MS;++s_voice_dropped;++s_voice_drop_gap;return;
    }
	s_voice_credit_ms -= VOICE_SBC_TS_STEP_MS;

	/* 帧长变了先把半包发掉（SBC 帧长固定 68B，正常走不到） */
	if (s_voice_pkt_frames != 0U && len != (uint16_t)s_voice_pkt_frame_len) voice_pkt_submit();

	if (s_voice_pkt_frames == 0U) s_voice_pkt_frame_len = (uint8_t)len;
	off = (uint16_t)(8U + (uint32_t)s_voice_pkt_frames * (uint32_t)s_voice_pkt_frame_len);
	memcpy(&s_voice_sbc_packet[off], buf, len);
	++g_voice_sbc_seq;
	g_voice_sbc_ts += VOICE_SBC_TS_STEP_MS;
	++s_voice_pkt_frames;
	if (s_voice_pkt_frames >= VOICE_SBC_FRAMES_PER_PACKET) voice_pkt_submit();
}

void bleResetVoiceSbcSeq(void)
{
	g_voice_sbc_seq = 0;
	g_voice_sbc_ts = 0;
	voice_pkt_reset();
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
	voice_pkt_submit();   /* 尾部不足一包的 1~2 帧先发掉，保证排在 AUDIOEND 之前 */
	bleSendVoiceStateFrame(0x02);
    /* gap=令牌桶额度不足（主循环抖动或被卡住）/ heap=堆余量不足被保护挡下 / err=notify 被拒；
     * maxblk=结束时最大可分配档位，用来判断堆到底还剩多少。
     * submit/drop 按帧计（一包 3 帧，被保护挡下时整包 3 帧一起记 drop）。 */
    co_printf("[VOICE] end submit=%u drop=%u gap=%u heap=%u err=%u maxblk=%u blocked=%u ret=%d\r\n",
              (unsigned)s_voice_submitted,(unsigned)s_voice_dropped,
              (unsigned)s_voice_drop_gap,(unsigned)s_voice_drop_heap,(unsigned)s_voice_drop_err,
              (unsigned)heap_largest_block(),(unsigned)s_voice_no_link,s_voice_last_error);
}
