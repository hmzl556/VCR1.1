#include "app_gatt_safe.h"
#include "blecomm.h"
#include "ble_gap.h"
#include <string.h>
#include "gmem.h"
#include "cs_core.h"
#include "co_printf.h"

#define VOICE_SBC_TS_STEP_MS  (8U)

/* 一条 DTSS 通知装 1～3 个完整 SBC 帧，按实际 ATT MTU 留出 3B 通知头。
 * 语音头是 SN(4B 大端：包序号 0,1,2…)+TS(4B 大端首帧相对毫秒 = 帧序号*8)。
 * TS 每帧 +8ms；接收端用 (载荷长度-8)/68 得帧数，用 TS 推算帧时间轴。
 * 接收端必须按包序号解析 SN，不能再用 SN 当帧序号展开包内各帧。 */
#define VOICE_SBC_FRAMES_PER_PACKET  (3U)
#define VOICE_SBC_FRAME_MAX          (68U)
#define VOICE_HEADER_BYTES           (8U)
#define VOICE_ATT_NOTIFY_BYTES       (3U)
#define VOICE_SBC_PACKET_BYTES       (VOICE_HEADER_BYTES + VOICE_SBC_FRAMES_PER_PACKET * VOICE_SBC_FRAME_MAX)

/* 语音一包 3 帧（212B 通知）在 SDK 里要占约 240B（入队 len+12 + 16B FSM 节点 + 块头），
 * 41.7 包/s ≈ 10KB/s（单帧/包时是 125 包/s × 112B ≈ 14KB/s），而 C 堆总共 8192B。
 * 2026-12-16 安卓实测：链路只出 48 帧/s，待发通知把堆吃光 → SDK 连打一串 "malloc fail"
 * （cs.lib host\portings\tmp_mem.c），语音丢 61%。所以提交前先留 1KB 余量给 CAT1
 * 组帧(608B)/AT/OTA —— 宁可语音丢帧，也不能把堆榨干（历史上 malloc fail 之后紧跟
 * HardFault 冷启动）。
 * 注意 ret 仍保留最后一次提交的返回码，不区分是不是堆保护挡下的。 */
#define VOICE_HEAP_RESERVE_BYTES  (1024U)

/* 令牌桶每毫秒攒 1ms，收进打包缓冲一帧扣 8ms，额度封顶 16ms。
 * 额度暂缺时最多暂存两帧，由语音任务轮询，补足额度后按到达顺序入包。
 * 两格已满且额度仍不足时，丢最早的暂存帧并留出 TS 缺口，避免积压扩大。 */
#define VOICE_SBC_CREDIT_MAX_MS   (16U)
#define VOICE_PENDING_FRAMES     (2U)

static uint32_t s_voice_frame_seq;
static uint32_t s_voice_packet_seq;
static uint8_t s_voice_sbc_packet[VOICE_SBC_PACKET_BYTES];
static uint8_t s_voice_pending_frame[VOICE_PENDING_FRAMES][VOICE_SBC_FRAME_MAX];
static uint8_t s_voice_pending_len[VOICE_PENDING_FRAMES];
static uint8_t s_voice_pending_head, s_voice_pending_count;
static uint8_t s_voice_pkt_frames;      /* 当前包里已攒的帧数 0~3 */
static uint8_t s_voice_pkt_frame_len;   /* 当前包的每帧字节数 */
static uint32_t s_voice_last_ms,s_voice_submitted,s_voice_dropped,s_voice_no_link;
/* drop 按来源分开计数。 */
static uint32_t s_voice_drop_gap;   /* 额度未补足且两帧暂存已满 */
static uint32_t s_voice_drop_heap;  /* 堆余量不足 VOICE_HEAP_RESERVE_BYTES */
static uint32_t s_voice_drop_err;   /* app_gatt_notify 返回非 GATT_OK */
static uint32_t s_voice_drop_mtu;   /* 当前 ATT MTU 装不下一帧 */
static uint32_t s_voice_credit_ms;  /* 令牌桶额度（ms），随真实时间累加、封顶 16 */
static uint8_t s_voice_sent;
static int s_voice_last_error;

typedef struct {
	uint16_t acl_pending;
	uint16_t tx_octets;
} voice_link_sample_t;

static struct {
	uint32_t start_ms;
	uint32_t first_heap_ms;
	voice_link_sample_t start;
	voice_link_sample_t first;
} s_voice_diag;

static int voice_link_ready(void)
{
	return bleConnectOk == 0xa6 && bleSendEn && dtss_peer && dtss_chr;
}

/* SDK 返回当前连接待发的 HCI ACL 包数；该计数只覆盖蓝牙栈的一层。 */
static void voice_sample_link(voice_link_sample_t *sample)
{
	sample->acl_pending = UINT16_MAX;
	sample->tx_octets = 0U;
	if (voice_link_ready()) {
		sample->acl_pending = le_conn_get_sending_num(dtss_peer);
		sample->tx_octets = ble_gap_get_tx_octets();
	}
}

static uint32_t voice_frame_capacity(uint16_t frame_len)
{
	uint16_t mtu = ble_gap_get_mtu();
	uint32_t frames;
	if (mtu <= VOICE_ATT_NOTIFY_BYTES + VOICE_HEADER_BYTES) return 0U;
	frames = (mtu - VOICE_ATT_NOTIFY_BYTES - VOICE_HEADER_BYTES) / frame_len;
	return frames > VOICE_SBC_FRAMES_PER_PACKET ? VOICE_SBC_FRAMES_PER_PACKET : frames;
}

int bleVoiceMtuReady(void)
{
	if (!voice_link_ready()) return 0;
	if (voice_frame_capacity(VOICE_SBC_FRAME_MAX) != 0U) return 1;
	co_printf("[VOICE] start blocked: mtu=%u need=79\r\n", (unsigned)ble_gap_get_mtu());
	gatts_exchange_mtu(dtss_peer, 515U);
	return 0;
}

static void bleSendVoiceStateFrame(uint8_t cmd)
{
	const uint8_t *payload = NULL;
	uint8_t len = 0;

	if (!voice_link_ready()) return;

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

/* 按当前 MTU 提交完整帧。SN 是包序号，每提交一包 +1；TS 取包内首帧的相对时间。
 * 堆保护或 SDK 拒绝丢整包时 SN/帧时间仍照常前进，后续包自然留下跳号。 */
static void voice_pkt_submit(void)
{
	uint32_t cap;
	uint32_t total, sent = 0U, first_seq;

	if (s_voice_pkt_frames == 0U) return;
	if (!voice_link_ready()) {
		s_voice_no_link += s_voice_pkt_frames;
		voice_pkt_reset();
		return;
	}

	cap = voice_frame_capacity(s_voice_pkt_frame_len);
	if (cap == 0U) {
		s_voice_dropped += s_voice_pkt_frames;
		s_voice_drop_mtu += s_voice_pkt_frames;
		voice_pkt_reset();
		return;
	}

	total = s_voice_pkt_frames;
	first_seq = s_voice_frame_seq - total;

	/* 通常只发一包；组包期间 MTU 下降时，将已攒好的帧拆成多包，每包各占一个 SN，TS 仍按首帧。 */
	while (s_voice_pkt_frames != 0U) {
		uint32_t n = s_voice_pkt_frames > cap ? cap : s_voice_pkt_frames;
		uint32_t bytes = n * s_voice_pkt_frame_len;
		uint32_t sn = s_voice_packet_seq++;
		uint32_t ts = (first_seq + sent) * VOICE_SBC_TS_STEP_MS;

		if (heap_can_alloc(VOICE_HEAP_RESERVE_BYTES) == 0U) {
			if (s_voice_drop_heap == 0U) {
				s_voice_diag.first_heap_ms = app_now_ms() - s_voice_diag.start_ms;
				voice_sample_link(&s_voice_diag.first);
			}
			s_voice_dropped += n;
			s_voice_drop_heap += n;
		} else {
			s_voice_sbc_packet[0] = (uint8_t)(sn >> 24);
			s_voice_sbc_packet[1] = (uint8_t)(sn >> 16);
			s_voice_sbc_packet[2] = (uint8_t)(sn >> 8);
			s_voice_sbc_packet[3] = (uint8_t)sn;
			s_voice_sbc_packet[4] = (uint8_t)(ts >> 24);
			s_voice_sbc_packet[5] = (uint8_t)(ts >> 16);
			s_voice_sbc_packet[6] = (uint8_t)(ts >> 8);
			s_voice_sbc_packet[7] = (uint8_t)ts;
			s_voice_last_error = app_gatt_notify(dtss_peer, dtss_chr, s_voice_sbc_packet,
			                                    (uint16_t)(VOICE_HEADER_BYTES + bytes));
			if (s_voice_last_error == GATT_OK) {
				s_voice_submitted += n;
			} else {
				s_voice_dropped += n;
				s_voice_drop_err += n;
			}
		}
		sent += n;
		s_voice_pkt_frames -= (uint8_t)n;
		if (s_voice_pkt_frames != 0U) {
			memmove(s_voice_sbc_packet + VOICE_HEADER_BYTES,
			        s_voice_sbc_packet + VOICE_HEADER_BYTES + bytes,
			        s_voice_pkt_frames * s_voice_pkt_frame_len);
		}
	}
	voice_pkt_reset();
}

static void voice_refill_credit(uint32_t now)
{
	if (s_voice_sent != 0U) {
		uint32_t elapsed = now - s_voice_last_ms;
		if (elapsed >= VOICE_SBC_CREDIT_MAX_MS - s_voice_credit_ms) {
			s_voice_credit_ms = VOICE_SBC_CREDIT_MAX_MS;
		} else {
			s_voice_credit_ms += elapsed;
		}
	}
	s_voice_last_ms = now;
	s_voice_sent = 1U;
}

static void voice_pkt_append(const uint8_t *buf, uint16_t len)
{
	uint16_t off;
	uint32_t cap = voice_frame_capacity(len);

	/* 帧长变了先把半包发掉（SBC 帧长固定 68B，正常走不到） */
	if (s_voice_pkt_frames != 0U && len != (uint16_t)s_voice_pkt_frame_len) voice_pkt_submit();
	if (cap == 0U) {
		voice_pkt_submit();
		++s_voice_frame_seq;
		++s_voice_dropped;
		++s_voice_drop_mtu;
		return;
	}

	if (s_voice_pkt_frames == 0U) s_voice_pkt_frame_len = (uint8_t)len;
	off = (uint16_t)(VOICE_HEADER_BYTES + (uint32_t)s_voice_pkt_frames * s_voice_pkt_frame_len);
	memcpy(&s_voice_sbc_packet[off], buf, len);
	++s_voice_frame_seq;
	++s_voice_pkt_frames;
    if (s_voice_pkt_frames >= cap) voice_pkt_submit();
}

static void voice_pop_pending(void)
{
	s_voice_pending_head = (s_voice_pending_head + 1U) % VOICE_PENDING_FRAMES;
	--s_voice_pending_count;
}

static void voice_append_pending(void)
{
	voice_pkt_append(s_voice_pending_frame[s_voice_pending_head], s_voice_pending_len[s_voice_pending_head]);
	voice_pop_pending();
}

static void voice_send_pending(void)
{
	while (s_voice_pending_count != 0U && s_voice_credit_ms >= VOICE_SBC_TS_STEP_MS) {
		s_voice_credit_ms -= VOICE_SBC_TS_STEP_MS;
		voice_append_pending();
	}
}

void bleVoiceTxPoll(void)
{
	if (s_voice_pending_count == 0U) return;
	if (!voice_link_ready()) {
		s_voice_no_link += s_voice_pending_count;
		s_voice_pending_count = 0U;
		return;
	}
	voice_refill_credit(app_now_ms());
	voice_send_pending();
}

void bleSendVoiceSbcFrame(const uint8_t *buf, uint16_t len)
{
	uint8_t tail;
	if (!buf || len == 0U) return;
	if (!voice_link_ready()) {
		++s_voice_no_link;
		return;
	}
	if (len > VOICE_SBC_FRAME_MAX) len = VOICE_SBC_FRAME_MAX;

	voice_refill_credit(app_now_ms());
	voice_send_pending();
	if (s_voice_credit_ms >= VOICE_SBC_TS_STEP_MS) {
		s_voice_credit_ms -= VOICE_SBC_TS_STEP_MS;
		voice_pkt_append(buf, len);
		return;
	}

	if (s_voice_pending_count == VOICE_PENDING_FRAMES) {
		/* 先提交连续的半包，再为丢弃的最早暂存帧留出 TS 缺口。 */
		voice_pkt_submit();
		voice_pop_pending();
		++s_voice_frame_seq;
		++s_voice_dropped;
		++s_voice_drop_gap;
	}
	tail = (s_voice_pending_head + s_voice_pending_count) % VOICE_PENDING_FRAMES;
	memcpy(s_voice_pending_frame[tail], buf, len);
	s_voice_pending_len[tail] = (uint8_t)len;
	++s_voice_pending_count;
}

void bleResetVoiceSbcSeq(void)
{
	s_voice_frame_seq = 0U;
	s_voice_packet_seq = 0U;
	voice_pkt_reset();
	s_voice_pending_head = 0U;
	s_voice_pending_count = 0U;
	memset(&s_voice_diag, 0, sizeof(s_voice_diag));
    s_voice_last_ms=s_voice_submitted=s_voice_dropped=s_voice_no_link=0;
    s_voice_drop_gap=s_voice_drop_heap=s_voice_drop_err=s_voice_drop_mtu=0;
    s_voice_credit_ms=VOICE_SBC_TS_STEP_MS;   /* 起手一帧的额度 */
    s_voice_sent=0;s_voice_last_error=0;
}

void bleSendVoiceStartFrame(void)
{
	s_voice_diag.start_ms = app_now_ms();
	/* 新会话从包序号 0 开始；通常由 Audio_Pcm_Start 先调用 bleResetVoiceSbcSeq。 */
	s_voice_packet_seq = 0U;
	voice_sample_link(&s_voice_diag.start);
	co_printf("[VOICE] start subscribed=%u mtu=%u\r\n",(unsigned)voice_link_ready(),
	          (unsigned)(voice_link_ready() ? ble_gap_get_mtu() : 0U));
	bleSendVoiceStateFrame(0x01);
}

void bleSendVoiceEndFrame(void)
{
	voice_link_sample_t end;

	/* 停采时最多补入两帧暂存；所有尾帧在 AUDIOEND 之前提交，各包仍经过堆保护。 */
	if (voice_link_ready()) {
		while (s_voice_pending_count != 0U) voice_append_pending();
	} else {
		s_voice_no_link += s_voice_pending_count;
		s_voice_pending_count = 0U;
	}
	voice_pkt_submit();
	voice_sample_link(&end);
	bleSendVoiceStateFrame(0x02);
    /* gap=额度不足且暂存已满 / heap=堆余量不足被保护挡下 / err=notify 被拒；
     * maxblk=结束时最大可分配档位，用来判断堆到底还剩多少。
     * submit/drop 按帧计（一包 3 帧，被保护挡下时整包 3 帧一起记 drop）。 */
    co_printf("[VOICE] end submit=%u drop=%u gap=%u heap=%u err=%u maxblk=%u blocked=%u ret=%d mtu_drop=%u\r\n",
              (unsigned)s_voice_submitted,(unsigned)s_voice_dropped,
              (unsigned)s_voice_drop_gap,(unsigned)s_voice_drop_heap,(unsigned)s_voice_drop_err,
              (unsigned)heap_largest_block(),(unsigned)s_voice_no_link,s_voice_last_error,(unsigned)s_voice_drop_mtu);
	/* 无堆丢帧时 first_heap_ms=-1；acl=65535 表示没有可查询的连接，tx=0 表示未收到 DLE 事件。 */
	co_printf("[VOICE] diag first_heap_ms=%ld acl=%u/%u/%u tx=%u/%u/%u\r\n",
	          s_voice_drop_heap ? (long)s_voice_diag.first_heap_ms : -1L,
	          (unsigned)s_voice_diag.start.acl_pending, (unsigned)s_voice_diag.first.acl_pending,
	          (unsigned)end.acl_pending, (unsigned)s_voice_diag.start.tx_octets,
	          (unsigned)s_voice_diag.first.tx_octets, (unsigned)end.tx_octets);
}
