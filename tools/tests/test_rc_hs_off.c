/*
 * test_rc_hs_off.c -- 总开关 RCHS_ENFORCE=0 时的旁路验证
 *
 * 期望：CSCON 成功后直接进入 CEREG，不发送任何 AT+RCHS，行为与加功能前一致。
 */
#define RCHS_ENFORCE        0u
#define RCHS_ALLOW_TEST_KEY 0u

#include "mock_merge.h"
#include <windows.h>

#include "rc_hs.c"
#include "cat1_skt_udp.c"
#include "rchs_at_mock.h"

int main(void)
{
    SetErrorMode(SEM_NOGPFAULTERRORBOX);

    s_rchs_mode = 0u;
    rchs_mock_reset();
    assert(rchs_mock_run(20000u) == CAT1_SETUP_BUSY);
    assert(s_setup_phase == SETUP_PHASE_CEREG);
    assert(s_rchs_sent == 0u);           /* 总开关关：一条都不发 */

    puts("rc_hs off: RCHS_ENFORCE=0 bypasses handshake (CSCON -> CEREG, no AT+RCHS) PASS");
    return 0;
}
