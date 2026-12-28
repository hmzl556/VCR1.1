#include "mock_hw.h"
#include "ir_rc6_encode.c"
#include "ir_key_map.c"
static bool nec_busy,rc6_busy,learning;
static bool start_failure;
static unsigned raw_duration=600u,store_reads;
static unsigned nec_sent,nec_repeats,rc6_sent,raw_sent;static bool raw_repeat;static unsigned learned_kind;
static uint8_t user,command,learned_key,learned_user,learned_cmd;
static uint32_t frame;
bool irc_is_busy(void){return nec_busy;}
void irc_stop(void){nec_busy=false;}
void ir_rc6_stop(void){rc6_busy=false;}
bool ir_rc6_is_busy(void){return rc6_busy;}
bool irc_send(uint8_t u,uint8_t c){if(nec_busy||rc6_busy)return false;user=u;command=c;++nec_sent;nec_busy=true;return true;}
bool ir_rc6_send(uint32_t f){if(nec_busy||rc6_busy)return false;frame=f;++rc6_sent;rc6_busy=true;return true;}
void irc_send_repeat(void){assert(!nec_busy&&!rc6_busy);++nec_repeats;nec_busy=true;}
bool ir_learn_is_active(void){return learning;}

bool ir_wave_store_has(unsigned k){return learned_key && k==learned_key;}
bool ir_wave_store_get(unsigned k,ir_raw_t *w){assert(!rc6_busy&&!nec_busy);++store_reads;if(!ir_wave_store_has(k))return false;memset(w,0,sizeof(*w));w->count=7;w->period_ticks=1684;w->widths[0]=(uint16_t)raw_duration;w->kind=learned_kind;w->frame=0x80102658u;return true;}
bool ir_rc6_send_wave(const ir_raw_t *w,bool repeat,uint8_t duty){(void)duty;if(start_failure)return false;(void)w;++raw_sent;raw_repeat=repeat;rc6_busy=true;return true;}
bool ir_rc6_send_wave_owned(ir_raw_t *w,bool repeat,uint8_t duty){bool ok=ir_rc6_send_wave(w,repeat,duty);if(ok)free(w);return ok;}
static void advance(unsigned ms){now_ms+=ms;nec_busy=rc6_busy=false;ir_tx_process();}
int main(void)
{
    /* GY/T 407-2024 Table B.1 standard IR command codes, indexed by K1..K29. */
    static const uint8_t expect[IR_KEY_COUNT + 1u] = {
        0x00u, 0xDCu, 0xDCu, 0xCEu, 0x86u, 0xCAu, 0xD2u, 0x81u, 0x99u, 0xC1u,
        0x80u, 0x37u, 0x88u, 0x88u, 0x9Cu, 0x92u, 0xE5u, 0x85u, 0x82u, 0x95u,
        0x93u, 0xCCu, 0x8Eu, 0x3Du, 0x8Fu, 0xC8u, 0x8Au, 0x8Bu, 0xC4u, 0x87u
    };
    uint32_t first;
    unsigned n, key;

    assert(ir_default_cmd(14u) == 0x9Cu && ir_default_cmd(11u) == 0x37u); /* mute/replay */
    assert(ir_default_cmd(30u) == 0x00u);
    assert(!ir_send_key(0) && !ir_send_key(1) && !ir_send_key(12) && !ir_send_key(16));
    assert(nec_sent == 0u && rc6_sent == 0u);

    /* Mute K14 now uses standard NEC 0x3A / 0x9C, and NEC repeats use hardware repeat. */
    assert(ir_send_key(14));
    assert(nec_sent == 1u && user == 0x3Au && command == 0x9Cu && rc6_sent == 0u);
    ir_tx_repeat(14); assert(nec_sent == 1u);
    advance(107); ir_tx_repeat(14); assert(nec_sent == 1u && nec_repeats == 0u);
    advance(1); ir_tx_repeat(14); assert(nec_sent == 1u && nec_repeats == 1u);
    ir_tx_release(); advance(108); ir_tx_repeat(14); assert(nec_repeats == 1u);

    /* Replay K11 is included in the default STB table (0x37). */
    assert(ir_send_key(11));
    assert(nec_sent == 2u && user == 0x3Au && command == 0x37u && rc6_sent == 0u);
    advance(108); ir_tx_release();

    /* Every non-TV-only/non-voice key has a standard table value and uses user 0x3A. */
    ir_user_reset();
    for (key = 1u; key <= IR_KEY_COUNT; ++key) {
        unsigned ne = nec_sent, rc = rc6_sent, raw = raw_sent;
        bool ok;
        advance(108); ir_tx_release();
        ok = ir_send_key((uint8_t)key);
        if (key == 1u || key == 12u || key == 16u) {
            assert(!ok && nec_sent == ne && rc6_sent == rc && raw_sent == raw);
        } else {
            assert(ok && nec_sent == ne + 1u && user == 0x3Au && command == expect[key]);
            assert(rc6_sent == rc && raw_sent == raw);
        }
    }
    advance(108); ir_tx_release();

    /* STB alternate user code 0x3C applies to normal keys and pairing request 0x7D. */
    assert(!ir_user_switch_stb());
    assert(ir_send_key(3)); assert(user == 0x3Cu && command == 0xCEu);
    advance(108); ir_tx_release();
    assert(ir_send_key(3)); assert(user == 0x3Cu && command == 0xCEu);
    advance(108); ir_tx_release();
    assert(ir_user_switch_stb());
    assert(ir_send_key(18)); assert(user == 0x3Au && command == 0x82u);
    advance(108); ir_tx_release();

    /* TV fallback uses the same standard table with TV user code 0x51/0x53. */
    assert(ir_send_key_tv(1)); assert(user == 0x51u && command == 0xDCu);
    advance(108); {unsigned nr = nec_repeats; ir_tx_repeat(1); assert(nec_repeats == nr + 1u);}
    ir_tx_release(); advance(108);
    assert(!ir_user_switch_tv()); assert(ir_send_key_tv(1)); assert(user == 0x53u && command == 0xDCu);
    ir_tx_release(); advance(108);
    ir_user_reset();

    /* Learned values only apply to TV: STB path ignores them and sends standard NEC. */
    learned_kind = 2; learned_key = 2; learned_user = 0x51; learned_cmd = 0;
    {unsigned rc = rc6_sent, nn = nec_sent, rw = raw_sent;
     advance(108); ir_tx_release();
     assert(ir_send_key(2));
     assert(nec_sent == nn + 1u && user == 0x3Au && command == 0xDCu && rc6_sent == rc && raw_sent == rw);
     advance(108); ir_tx_release();}
    assert(ir_send_key_tv(2)); assert(!raw_repeat); {unsigned rw = raw_sent; advance(108); ir_tx_repeat(2); assert(raw_sent == rw + 1u && raw_repeat);}
    ir_tx_release(); advance(108); learned_key = 0;

    /* TV download vs learned priority (latest update wins, equal sequence -> learned). */
    {unsigned dl = ir_dl_sent, rw = raw_sent;
     ir_dl_mock = 1; learned_kind = 2; learned_key = 3;
     ir_dl_seq_mock = 5; ir_learn_seq_mock = 3;
     assert(ir_send_key_tv(3)); assert(ir_dl_sent == dl + 1u && raw_sent == rw); advance(108); ir_tx_release();
     ir_dl_seq_mock = 3; ir_learn_seq_mock = 3;
     assert(ir_send_key_tv(3)); assert(ir_dl_sent == dl + 1u && raw_sent == rw + 1u); advance(108); ir_tx_release();
     ir_dl_seq_mock = 2; ir_learn_seq_mock = 4;
     assert(ir_send_key_tv(3)); assert(ir_dl_sent == dl + 1u && raw_sent == rw + 2u); advance(108); ir_tx_release();
     ir_dl_mock = 0; learned_key = 0; ir_dl_seq_mock = 0; ir_learn_seq_mock = 0;}

    /* Only-TV download temporary reroute remains TV-only; normal STB download still goes to STB. */
    {unsigned dl = ir_dl_sent, nr = nec_sent, rc = rc6_sent;
     ir_dl_tv_only = 1; assert(ir_send_key_tv(4)); assert(ir_dl_sent == dl + 1u && ir_dl_last_tv);
     assert(nec_sent == nr && rc6_sent == rc); advance(108); ir_tx_release();
     ir_dl_tv_only = 0; ir_dl_mock = 1;
     assert(ir_send_key(4)); assert(ir_dl_sent == dl + 2u && !ir_dl_last_tv); advance(108); ir_tx_release();
     assert(ir_send_key_tv(1)); assert(ir_dl_sent == dl + 3u && ir_dl_last_tv); advance(108); ir_tx_release();
     ir_dl_mock = 0;}

    /* APP downloads must cover live K23 and TV business K12 too:
     * irtv K12/K23 and irstb K23 use the downloaded value instead of standard NEC. */
    {unsigned dl = ir_dl_sent, nr = nec_sent, rc = rc6_sent;
     ir_dl_mock = 1;
     advance(108); ir_tx_release();
     assert(ir_send_key_tv(12)); assert(ir_dl_sent == dl + 1u && ir_dl_last_tv); advance(108); ir_tx_release();
     assert(ir_send_key_tv(23)); assert(ir_dl_sent == dl + 2u && ir_dl_last_tv); advance(108); ir_tx_release();
     assert(ir_send_key(23)); assert(ir_dl_sent == dl + 3u && !ir_dl_last_tv); advance(108); ir_tx_release();
     assert(nec_sent == nr && rc6_sent == rc);
     ir_dl_mock = 0;}

    /* Downloaded long press keeps the same key/target and advances the repeat index. */
    {unsigned dl = ir_dl_sent, rep = ir_dl_repeats;
     ir_dl_mock = 1; advance(108); ir_tx_release();
     assert(ir_send_key_tv(7)); assert(ir_dl_sent == dl + 1u && ir_dl_repeats == rep);
     advance(107); ir_tx_repeat(7); assert(ir_dl_sent == dl + 1u && ir_dl_repeats == rep);
     advance(1); ir_tx_repeat(7);
     assert(ir_dl_sent == dl + 2u && ir_dl_repeats == rep + 1u);
     assert(ir_dl_rep_key == 7u && ir_dl_rep_tv && ir_dl_rep_idx == 1u);
     advance(108); ir_tx_repeat(7);
     assert(ir_dl_sent == dl + 3u && ir_dl_repeats == rep + 2u && ir_dl_rep_idx == 2u);
     ir_tx_release(); advance(108); ir_tx_repeat(7);
     assert(ir_dl_sent == dl + 3u && ir_dl_repeats == rep + 2u);
     ir_dl_mock = 0;}

    /* Queue while NEC is busy, then start with standard command 0x80. */
    {unsigned nn = nec_sent, rc = rc6_sent;
     advance(108); ir_tx_release(); nec_busy = true;
     assert(ir_send_key(10)); assert(s_count == 1u);
     {unsigned nr = nec_repeats; ir_tx_repeat(10); assert(nec_repeats == nr);}
     advance(108); assert(nec_sent == nn + 1u && user == 0x3Au && command == 0x80u && rc6_sent == rc);
     ir_tx_release(); advance(108);}

    /* K23 footnote c when BLE disconnected: TV frame (0x51/0x3D) goes first,
     * then the STB frame (0x3A/0x3D) is sent after the 108 ms interval. */
    {unsigned ne = nec_sent;
     advance(108); ir_tx_release();
     assert(ir_send_key_tv(23));
     assert(nec_sent == ne + 1u && user == 0x51u && command == 0x3Du);
     assert(ir_send_key(23));
     assert(s_count == 1u && nec_sent == ne + 1u);
     advance(108);
     assert(nec_sent == ne + 2u && user == 0x3Au && command == 0x3Du && s_count == 0u);
     ir_tx_release(); advance(108);}

    /* STB pairing request is standard NEC 0x7D, not legacy RC6 0xAD. */
    {unsigned ne = nec_sent, rc = rc6_sent; advance(108); ir_tx_release();
     ir_send_pair_code_target(false);
     assert(nec_sent == ne + 1u && user == 0x3Au && command == 0x7Du && rc6_sent == rc);
     advance(108); ir_tx_release();}
    {unsigned ne = nec_sent; advance(108); ir_tx_release();
     ir_send_pair_code_target(true);
     assert(nec_sent == ne + 1u && user == 0x51u && command == 0x7Du);
     advance(108); ir_tx_release();}

    learning = true; n = nec_sent; {unsigned rc = rc6_sent; assert(!ir_send_key(4)); assert(nec_sent == n && rc6_sent == rc);} learning = false;
    rc6_busy = true; assert(ir_send_key(4) && ir_send_key(5) && ir_send_key(6) && ir_send_key(7));
    assert(!ir_send_key(8)); /* capacity 4 */
    while (s_count) advance(108);
    advance(108); ir_tx_release(); ir_user_reset();
    assert(ir_user_for_key(1) == 0x51u && ir_user_for_key(18) == 0x3Au);

    /* Wrap-around timer and legacy RC6 learned waveform path remain intact. */
    now_ms = 0xFFFFFFF0u; {unsigned ne = nec_sent; assert(ir_send_key(4));
        assert(nec_sent == ne + 1u && user == 0x3Au && command == 0x86u);}
    now_ms += 108u; nec_busy = false; {unsigned nr = nec_repeats; ir_tx_repeat(4); assert(nec_repeats == nr + 1u);}
    ir_tx_release(); advance(108);
    ir_user_reset();
    learned_key = 17; learned_kind = 1; advance(108); assert(ir_send_key_tv(17)); first = frame;
    advance(108); ir_tx_repeat(17); assert(frame == first); ir_tx_release(); advance(108);
    assert(ir_send_key_tv(17)); assert(frame == (first ^ 0x8000u));
    ir_tx_release(); advance(108); learned_kind = 0; learned_key = 17; raw_duration = 60000;
    assert(ir_send_key_tv(17)); assert(s_repeat_interval == 108u); ir_tx_release(); advance(108);
    /* Acceptance while another frame is active must never read Flash. */
    {unsigned reads = store_reads; rc6_busy = true; assert(ir_send_key_tv(17)); assert(store_reads == reads); rc6_busy = false; ir_tx_process();}
    advance(108); rc6_busy = false; start_failure = true; assert(ir_send_key_tv(17)); assert(!s_count && !ir_tx_pending() && !s_repeat_key); start_failure = false;
    rc6_busy = true; assert(ir_send_key(4)); ota_busy = 1; ir_tx_process(); assert(!s_count && !ir_tx_pending() && !s_repeat_key && !ir_send_key(18));
    ota_busy = 0; advance(108); assert(ir_send_key(18)); ir_tx_cancel(); assert(!ir_tx_pending());

    /* Legacy Gehua low-battery warning stays RC6 0xC3 (not a standard key value). */
    ir_user_reset(); advance(108); {unsigned rc = rc6_sent; assert(ir_send_low_battery());
        assert(rc6_sent == rc + 1u && (frame & 0xFFFF7FFFu) == 0x801026C3u);}
    ir_tx_cancel();

    puts("TX routing: standard GY/T 407 NEC STB/TV table incl mute 0x9C/replay 0x37, user 0x3A/0x3C/0x51/0x53, pairing 0x7D, learned/dl priority, queue, wrap, legacy RC6 low-battery PASS");
    return 0;
}
