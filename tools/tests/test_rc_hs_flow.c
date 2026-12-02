/*
 * test_rc_hs_flow.c -- RC-HS1 绑定握手流程测试（setup 状态机内）
 *
 * 覆盖：正确应答 → 继续 CEREG；ERROR / 超时 / 错答案 → 3 次重试后 CAT1_SETUP_AUTH_FAIL；
 *       每次重试必须换 nonce；发送的 idx 必须是本机密钥号。
 */
#define RCHS_ENFORCE        1u
#define RCHS_ALLOW_TEST_KEY 0u

#include "mock_merge.h"
#include <windows.h>

#include "rc_hs.c"
#include "cat1_skt_udp.c"
#include "rchs_at_mock.h"

int main(void)
{
    uint32_t t0;

    SetErrorMode(SEM_NOGPFAULTERRORBOX);

    /* ---- 1. 正确应答：握手一次通过，进入 CEREG ---- */
    s_rchs_mode = 0u;
    rchs_mock_reset();
    assert(rchs_mock_run(20000u) == CAT1_SETUP_BUSY);
    assert(s_setup_phase == SETUP_PHASE_CEREG);
    assert(s_rchs_sent == 1u);
    assert(s_rchs_nonce_cnt == 1u);

    /* ---- 2. 模组回 ERROR：重试 3 次 → AUTH_FAIL ---- */
    s_rchs_mode = 1u;
    rchs_mock_reset();
    assert(rchs_mock_run(20000u) == CAT1_SETUP_AUTH_FAIL);
    assert(s_rchs_sent == RCHS_RETRY_MAX);
    assert(s_rchs_nonce_cnt == RCHS_RETRY_MAX);

    /* ---- 3. 模组不回：每次 300 ms 超时，3 次 → AUTH_FAIL ---- */
    s_rchs_mode = 2u;
    rchs_mock_reset();
    t0 = now_ms;
    assert(rchs_mock_run(20000u) == CAT1_SETUP_AUTH_FAIL);
    assert(s_rchs_sent == RCHS_RETRY_MAX);
    assert((now_ms - t0) >= (RCHS_RETRY_MAX * RCHS_TIMEOUT_MS));

    /* ---- 4. 应答错误（答案被改）：立即失败，3 次 → AUTH_FAIL ---- */
    s_rchs_mode = 3u;
    rchs_mock_reset();
    assert(rchs_mock_run(20000u) == CAT1_SETUP_AUTH_FAIL);
    assert(s_rchs_sent == RCHS_RETRY_MAX);

    /* ---- 5. AUTH_FAIL 后再次推进仍返回 AUTH_FAIL（交 bridge 处理） ---- */
    assert(cat1_skt_udp_setup_step() == CAT1_SETUP_AUTH_FAIL);

    /* ---- 6. setup_reset 后可重新握手（模拟 bridge 复位重试） ---- */
    s_rchs_mode = 0u;
    rchs_mock_reset();
    assert(rchs_mock_run(20000u) == CAT1_SETUP_BUSY);
    assert(s_setup_phase == SETUP_PHASE_CEREG);
    assert(s_rchs_sent == 1u);

    puts("rc_hs flow: correct resp -> CEREG; ERROR x3 / timeout x3 / bad-answer x3 -> AUTH_FAIL; "
         "nonce renewed each retry; idx checked; reset re-handshakes PASS");
    return 0;
}
