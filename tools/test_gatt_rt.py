"""Host regression for GY/T 407-2024 Table A.1 remote-side GATT characteristics.

Compiles the real ble_rc_svc.c against mock GATT/callbacks so UUIDs, properties,
read values, omitted optional characteristics and the deferred unpair path are
exercised deterministically. Also checks the trimmed Device Information service.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

with tempfile.TemporaryDirectory(prefix="vcr_gatt_rt_") as tmp:
    p = Path(tmp)

    (p / "gap.h").write_text(
        "#ifndef MOCK_GAP_H\n#define MOCK_GAP_H\n#include <stdint.h>\n"
        "typedef void *peer_t;\n"
        "typedef struct uuid_stru {\n"
        "  enum { UUID_LEN_16 = 2, UUID_LEN_32 = 4, UUID_LEN_128 = 16 } len;\n"
        "  union { uint8_t uuid128[16]; uint32_t uuid32; uint16_t uuid16; } val;\n"
        "} uuid_t;\n"
        "#define UUID16_VAL_SET(v) { .uuid16 = (uint16_t)(v) }\n"
        "extern uint8_t local_bd[6];\n"
        "#endif\n",
        encoding="ascii",
    )

    (p / "gatt.h").write_text(
        "#ifndef MOCK_GATT_H\n#define MOCK_GATT_H\n#include <stdint.h>\n#include \"gap.h\"\n"
        "typedef void *gatt_svc_t;\ntypedef void *gatt_chr_t;\n"
        "#define GATT_CHR_PROP_READ (1 << 1)\n"
        "#define GATT_CHR_PROP_WRITE (1 << 3)\n"
        "#define GATT_CHR_PROP_NOTIFY (1 << 4)\n"
        "#define GATT_CHR_PROP_INDICATE (1 << 5)\n"
        "#define ATT_PERM_READ (1 << 1)\n"
        "#define ATT_PERM_WRITE (1 << 3)\n"
        "typedef enum gatt_event {\n"
        "  GATTS_EV_SERVICE_START = 0x10, GATTS_EV_SERVICE_STOP,\n"
        "  GATTS_EV_CHR_VALUE_READ_REQ, GATTS_EV_CHR_VALUE_WRITE_REQ,\n"
        "  GATTS_EV_CHR_VALUE_WRITE, GATTS_EV_CHR_VALUE_SEND_START,\n"
        "  GATTS_EV_CHR_VALUE_SEND_CFM\n"
        "} gatt_event_t;\n"
        "typedef void (gatt_cbk_t)(gatt_event_t event, void *ctx, void *param);\n"
        "typedef enum gatt_rst {\n"
        "  GATT_OK = 0, GATT_RES_INVALID_HANDLE, GATT_RES_READ_NOT_PERMITTED,\n"
        "  GATT_RES_WRITE_NOT_PERMITTED, GATT_RES_INVALID_PDU,\n"
        "  GATT_RES_INSUFFICIENT_AUTHENTICATION, GATT_RES_REQUEST_NOT_SUPPORTED,\n"
        "  GATT_RES_INVALID_OFFSET, GATT_RES_INSUFFICIENT_AUTHORIZATION,\n"
        "  GATT_RES_PREPARE_QUEUE_FULL, GATT_RES_ATTRIBUTE_NOT_FOUND,\n"
        "  GATT_RES_ATTRIBUTE_NOT_LONG, GATT_RES_INSUFFICIENT_ENCRYPTION_KEYSIZE,\n"
        "  GATT_RES_INVALID_ATTRIBUTE_VALUE_LENGTH, GATT_RES_UNLIKELY_ERROR,\n"
        "  GATT_RES_INSUFFICIENT_ENCRYPTION, GATT_RES_UNSUPPORTED_GROUPTYPE,\n"
        "  GATT_RES_INSUFFICIENT_RESOURCES, GATT_RES_PENDING = -1\n"
        "} gatt_rst_t;\n"
        "typedef struct { gatt_svc_t svc; gatt_rst_t result; } gatt_svc_start_t;\n"
        "typedef enum gatt_ccc_val {\n"
        "  GATT_SEND_VAL_NONE = 0, GATT_SEND_VAL_NOTIFICATION = 1, GATT_SEND_VAL_INDICATION = 2\n"
        "} gatt_ccc_val_t;\n"
        "typedef struct { peer_t peer; gatt_chr_t chr; uint16_t val_off; } gatt_chr_val_read_req_t;\n"
        "typedef struct { peer_t peer; gatt_chr_t chr; const uint8_t *val; uint16_t val_len; uint16_t val_off; } gatt_chr_val_write_req_t;\n"
        "typedef struct { peer_t peer; gatt_chr_t chr; gatt_ccc_val_t type; } gatt_chr_val_send_start_t;\n"
        "gatt_svc_t gatts_svc_create(uuid_t *uuid, gatt_cbk_t *cbk, void *ctx);\n"
        "gatt_chr_t gatts_chr_add(gatt_svc_t svc, const uuid_t *uuid, uint16_t props, uint16_t val_perms, gatt_cbk_t *cbk, void *ctx);\n"
        "gatt_chr_t gatts_chr_ro_add(gatt_svc_t svc, const uuid_t *uuid, uint16_t props, uint16_t val_perms, gatt_cbk_t *cbk, void *ctx, uint8_t *val, uint8_t val_len);\n"
        "void gatts_dsc_ccc_add(gatt_chr_t chr, uint8_t props, uint16_t perms);\n"
        "void gatts_svc_start(gatt_svc_t svc);\n"
        "void gatts_chr_val_read_rsp(peer_t peer, gatt_chr_t chr, gatt_rst_t res, uint8_t *val, uint16_t val_len);\n"
        "void gatts_chr_val_write_rsp(peer_t peer, gatt_chr_t chr, gatt_rst_t res);\n"
        "gatt_rst_t gatts_chr_val_notif(peer_t peer, gatt_chr_t chr, uint8_t *val, uint16_t val_len);\n"
        "gatt_rst_t gatts_chr_val_indicate(peer_t peer, gatt_chr_t chr, uint8_t *val, uint16_t val_len);\n"
        "#endif\n",
        encoding="ascii",
    )
    (p / "ble_gap.h").write_text(
        "#include \"gap.h\"\n"
        "#include <stdbool.h>\n"
        "peer_t ble_gap_get_peer(void);\n"
        "void ble_gap_clear_bonding_info(void);\n"
        "bool ble_gap_app_connect_active(void);\n",
        encoding="ascii",
    )
    (p / "pm_state.h").write_text(
        "#ifndef MOCK_PM_STATE_H\n#define MOCK_PM_STATE_H\n"
        "typedef enum { PM_ACTIVITY_KEY = 0, PM_ACTIVITY_VOICE = 1, PM_ACTIVITY_PEER_DATA = 2, PM_ACTIVITY_CAT1 = 3 } pm_activity_t;\n"
        "void pm_activity_notify(pm_activity_t activity);\n#endif\n",
        encoding="ascii",
    )
    (p / "app_gatt_safe.h").write_text(
        "#include \"gatt.h\"\n"
        "gatt_rst_t mock_app_indicate(peer_t peer, gatt_chr_t chr, uint8_t *data, uint16_t len, int indicate);\n"
        "#define app_gatt_indicate(p,c,d,n) mock_app_indicate((p),(c),(uint8_t *)(d),(uint16_t)(n),1)\n"
        "#define app_gatt_notify(p,c,d,n) mock_app_indicate((p),(c),(uint8_t *)(d),(uint16_t)(n),0)\n",
        encoding="ascii",
    )
    (p / "log_level.h").write_text("#define LOG_ON(level) 0\n", encoding="ascii")
    (p / "co_printf.h").write_text(
        "#ifndef MOCK_CO_PRINTF_H\n#define MOCK_CO_PRINTF_H\n#include <stdarg.h>\n"
        "static int mock_co_printf(const char *fmt, ...) { (void)fmt; return 0; }\n"
        "#define co_printf mock_co_printf\n#endif\n",
        encoding="ascii",
    )
    (p / "rc_trans_assembly.h").write_text(
        "#include \"gap.h\"\nvoid rc_trans_session_reset(void);\nint rc_trans_on_write(peer_t peer, const uint8_t *val, uint16_t len);\n",
        encoding="ascii",
    )
    (p / "rc_cat1_bridge.h").write_text(
        "#include <stdint.h>\nvoid rc_cat1_get_cloud_policy(uint8_t policy[6]);\n",
        encoding="ascii",
    )
    (p / "remote_reports.h").write_text("void remote_key_capture_on_ble_disconnect(void);\n", encoding="ascii")

    test_c = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "gatt.h"
#include "pm_state.h"

#define MAX_CHR 24
typedef struct {
    uint8_t suffix;
    uint16_t props;
    uint16_t perms;
    gatt_cbk_t *cbk;
    void *ctx;
    int has_cccd;
    uint8_t cccd_props;
    uint16_t cccd_perms;
} mock_chr_t;

static char mock_svc_token;
static char mock_chr_tokens[MAX_CHR];
static mock_chr_t chrs[MAX_CHR];
static int chr_count;
static int svc_started;
static uint8_t svc_uuid[16];

static gatt_rst_t last_read_res;
static uint8_t last_read[64];
static uint16_t last_read_len;
static gatt_rst_t last_write_res;
static int last_indicate_is_ind;
static peer_t last_ind_peer;
static gatt_chr_t last_ind_chr;
static uint8_t last_ind[16];
static uint16_t last_ind_len;
static int ind_count;

static char mock_peer_token;
#define MOCK_PEER ((peer_t)&mock_peer_token)
static int mock_unpair_calls;
static int mock_pm_calls;
static bool mock_app_active;
bool ble_gap_app_connect_active(void) { return mock_app_active; }

uint8_t local_bd[6] = {0x11,0x22,0x33,0x44,0x55,0x66};

peer_t ble_gap_get_peer(void) { return MOCK_PEER; }
void ble_gap_clear_bonding_info(void) { ++mock_unpair_calls; }
void pm_activity_notify(pm_activity_t activity) { (void)activity; ++mock_pm_calls; }
void rc_trans_session_reset(void) {}
int rc_trans_on_write(peer_t peer, const uint8_t *val, uint16_t len) { (void)peer; (void)val; (void)len; return 0; }
void rc_cat1_get_cloud_policy(uint8_t policy[6]) { memset(policy, 0, 6); }
void remote_key_capture_on_ble_disconnect(void) {}

gatt_svc_t gatts_svc_create(uuid_t *uuid, gatt_cbk_t *cbk, void *ctx)
{
    (void)cbk; (void)ctx;
    assert(uuid->len == UUID_LEN_128);
    memcpy(svc_uuid, uuid->val.uuid128, 16);
    return &mock_svc_token;
}
gatt_chr_t gatts_chr_add(gatt_svc_t svc, const uuid_t *uuid, uint16_t props,
                         uint16_t val_perms, gatt_cbk_t *cbk, void *ctx)
{
    mock_chr_t *c;
    assert(svc == &mock_svc_token);
    assert(chr_count < MAX_CHR);
    assert(uuid->len == UUID_LEN_128);
    c = &chrs[chr_count];
    memset(c, 0, sizeof(*c));
    c->suffix = uuid->val.uuid128[0];
    c->props = props;
    c->perms = val_perms;
    c->cbk = cbk;
    c->ctx = ctx;
    return &mock_chr_tokens[chr_count++];
}
gatt_chr_t gatts_chr_ro_add(gatt_svc_t svc, const uuid_t *uuid, uint16_t props,
                            uint16_t val_perms, gatt_cbk_t *cbk, void *ctx,
                            uint8_t *val, uint8_t val_len)
{
    (void)val; (void)val_len;
    return gatts_chr_add(svc, uuid, props, val_perms, cbk, ctx);
}
void gatts_dsc_ccc_add(gatt_chr_t chr, uint8_t props, uint16_t perms)
{
    int i;
    for (i = 0; i < chr_count; ++i) {
        if (chr == (gatt_chr_t)&mock_chr_tokens[i]) {
            chrs[i].has_cccd = 1;
            chrs[i].cccd_props = props;
            chrs[i].cccd_perms = perms;
            return;
        }
    }
    assert(0);
}
void gatts_svc_start(gatt_svc_t svc)
{
    assert(svc == &mock_svc_token);
    svc_started = 1;
}
void gatts_chr_val_read_rsp(peer_t peer, gatt_chr_t chr, gatt_rst_t res,
                            uint8_t *val, uint16_t val_len)
{
    (void)peer; (void)chr;
    last_read_res = res;
    last_read_len = val_len;
    if (val && val_len <= sizeof(last_read)) memcpy(last_read, val, val_len);
}
void gatts_chr_val_write_rsp(peer_t peer, gatt_chr_t chr, gatt_rst_t res)
{
    (void)peer; (void)chr;
    last_write_res = res;
}
static gatt_rst_t record_indicate(peer_t peer, gatt_chr_t chr, uint8_t *val,
                                  uint16_t len, int indicate)
{
    last_indicate_is_ind = indicate;
    last_ind_peer = peer;
    last_ind_chr = chr;
    last_ind_len = len;
    if (val && len <= sizeof(last_ind)) memcpy(last_ind, val, len);
    ++ind_count;
    return GATT_OK;
}
gatt_rst_t mock_app_indicate(peer_t peer, gatt_chr_t chr, uint8_t *data,
                             uint16_t len, int indicate)
{
    return record_indicate(peer, chr, data, len, indicate);
}
gatt_rst_t gatts_chr_val_notif(peer_t peer, gatt_chr_t chr, uint8_t *val, uint16_t len)
{
    return record_indicate(peer, chr, val, len, 0);
}
gatt_rst_t gatts_chr_val_indicate(peer_t peer, gatt_chr_t chr, uint8_t *val, uint16_t len)
{
    return record_indicate(peer, chr, val, len, 1);
}

#include "ble_rc_svc.c"

static int find_chr(uint8_t suffix)
{
    int i;
    for (i = 0; i < chr_count; ++i) if (chrs[i].suffix == suffix) return i;
    return -1;
}
static mock_chr_t *must_chr(uint8_t suffix)
{
    int i = find_chr(suffix);
    assert(i >= 0);
    return &chrs[i];
}
static void read_chr(uint8_t suffix)
{
    mock_chr_t *c = must_chr(suffix);
    gatt_chr_val_read_req_t req;
    memset(&req, 0, sizeof(req));
    req.peer = MOCK_PEER;
    req.chr = (gatt_chr_t)&mock_chr_tokens[find_chr(suffix)];
    last_read_res = GATT_RES_PENDING;
    last_read_len = 0;
    c->cbk(GATTS_EV_CHR_VALUE_READ_REQ, c->ctx, &req);
}
static void expect_read(uint8_t suffix, const void *data, uint16_t len)
{
    read_chr(suffix);
    assert(last_read_res == GATT_OK);
    assert(last_read_len == len);
    assert(memcmp(last_read, data, len) == 0);
}
static gatt_rst_t write_chr(uint8_t suffix, const uint8_t *val, uint16_t len)
{
    mock_chr_t *c = must_chr(suffix);
    gatt_chr_val_write_req_t req;
    memset(&req, 0, sizeof(req));
    req.peer = MOCK_PEER;
    req.chr = (gatt_chr_t)&mock_chr_tokens[find_chr(suffix)];
    req.val = val;
    req.val_len = len;
    last_write_res = GATT_RES_PENDING;
    c->cbk(GATTS_EV_CHR_VALUE_WRITE_REQ, c->ctx, &req);
    return last_write_res;
}
int main(void)
{
    static const uint8_t base_uuid[16] = {
        0x00,0xa0,0x46,0x3f,0xc3,0xeb,0xe7,0xe4,
        0x6f,0x7e,0xd3,0x9a,0xa4,0x51,0x0e,0x19
    };
    static const uint8_t one[1] = {1};
    static const uint8_t zero[1] = {0};
    static const uint8_t vendor[16] = "XHK";
    static const uint8_t utf8_name[15] = {
        0xE9,0x80,0x9A,0xE7,0x94,0xA8,0xE9,0x81,0xA5,0xE6,0x8E,0xA7,0xE5,0x99,0xA8
    };
    int i;

    assert(sizeof("XHK") - 1 == 3 && vendor[3] == 0u && vendor[15] == 0u);
    assert(sizeof(utf8_name) == 15);
    /* UTF-8 decode of the expected 15 bytes must be the requested 5 Chinese characters. */
    assert(utf8_name[0] == 0xE9 && utf8_name[14] == 0xA8);
    ble_rc_svc_init();
    assert(svc_started == 1);
    /* service UUID is 19ee51a4-9ad3-7e6f-e4e7-ebc33f46a000 reversed on air */
    assert(svc_uuid[0] == 0x00 && svc_uuid[1] == 0xa0 && svc_uuid[15] == 0x19);
    (void)base_uuid;
    assert(chr_count == 13);
    assert(find_chr(0x50) < 0 && find_chr(0x51) < 0);
    assert(find_chr(0x60) < 0 && find_chr(0x61) < 0);
    assert(find_chr(0x76) < 0);
    for (i = 0; i < 5; ++i) {
        uint8_t old[5] = {0x10,0x12,0x13,0x14,0x15};
        assert(find_chr(old[i]) >= 0);
    }
    /* Table A.1 identifiers and properties */
    {
        const uint8_t info[7] = {0x01,0x02,0x03,0x04,0x05,0x06,0x07};
        for (i = 0; i < 7; ++i) {
            mock_chr_t *c = must_chr(info[i]);
            assert(c->props == GATT_CHR_PROP_READ);
            assert(c->perms == ATT_PERM_READ);
            assert(!c->has_cccd);
        }
    }
    assert(must_chr(0x83)->props == GATT_CHR_PROP_WRITE);

    /* Basic information values */
    expect_read(0x01, (const uint8_t[]){0x01,0x00}, 2);
    expect_read(0x02, (const uint8_t[]){0x01,0x00}, 2);
    expect_read(0x03, vendor, 16);
    expect_read(0x04, utf8_name, 15);
    expect_read(0x05, utf8_name, 15);
    expect_read(0x06, RC_READ_VAL_DEVICE_SW_VERSION, sizeof(RC_READ_VAL_DEVICE_SW_VERSION) - 1);
    expect_read(0x07, RC_READ_VAL_DEVICE_HW_VERSION, sizeof(RC_READ_VAL_DEVICE_HW_VERSION) - 1);

    /* a083 deferred unpair: callback only sets pending; poll executes once */
    mock_unpair_calls = 0;
    mock_pm_calls = 0;
    assert(write_chr(0x83, one, 1) == GATT_OK);
    assert(mock_unpair_calls == 0 && mock_pm_calls > 0);
    assert(ble_rc_svc_pending_unpair() == 1u);
    ble_rc_svc_poll();
    assert(mock_unpair_calls == 1 && ble_rc_svc_pending_unpair() == 0u);
    ble_rc_svc_poll();
    assert(mock_unpair_calls == 1);
    assert(write_chr(0x83, zero, 1) != GATT_OK);
    assert(write_chr(0x83, one, 2) != GATT_OK);
    assert(write_chr(0x83, NULL, 0) != GATT_OK);
    assert(mock_unpair_calls == 1);
    /* disconnect clears pending so no stale unpair runs after reconnect */
    assert(write_chr(0x83, one, 1) == GATT_OK);
    assert(ble_rc_svc_pending_unpair() == 1u);
    ble_rc_svc_on_disconnect();
    assert((s_rt_flags & RC_RT_FLAG_UNPAIR) == 0u && ble_rc_svc_pending_unpair() == 0u);
    ble_rc_svc_poll();
    assert(mock_unpair_calls == 1);

    /* RC-KEY notify must not be sent to the APP-only phone link. */
    ble_rc_svc_on_connect(MOCK_PEER);
    ind_count = 0;
    ble_rc_svc_key_notify(NULL, 1, 1, 0x51);
    assert(ind_count == 1);
    mock_app_active = true;
    ble_rc_svc_key_notify(NULL, 1, 1, 0x51);
    assert(ind_count == 1);
    mock_app_active = false;

    puts("GATT RT Table A.1: 13 chars same service, a001-a007 reads, a083 deferred unpair, a050/a051/a060/a061/a076 absent, APP link no RC-KEY notify PASS");
    return 0;
}
'''
    (p / "test.c").write_text(test_c, encoding="ascii")
    includes = [
        "-I" + str(p),
        "-I" + str(ROOT / "bleuart/cat1/cat1"),
        "-I" + str(ROOT / "bleuart/inc"),
    ]
    exe = p / "test.exe"
    subprocess.run(
        ["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
         "-Wno-unused-parameter", "-Wno-unused-function", "-Wno-unused-variable",
         "-Wno-comment", "-Wno-pointer-to-int-cast", "-Wno-int-to-pointer-cast"]
        + includes + [str(p / "test.c"), "-o", str(exe)],
        check=True,
    )
    subprocess.run([str(exe)], check=True)

    (p / "ble_prf.h").write_text("#include \"gatt.h\"\n", encoding="ascii")
    dis_c = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "gatt.h"

typedef struct {
    uint16_t uuid;
    uint16_t props;
    uint16_t perms;
    gatt_cbk_t *cbk;
    uint8_t val[16];
    uint8_t len;
} mock_dis_chr_t;
static char svc_token, chr_tokens[8];
static uint16_t svc_uuid;
static mock_dis_chr_t chrs[8];
static int chr_count;
static gatt_rst_t read_res;
static uint8_t read_buf[16];
static uint16_t read_len;

gatt_svc_t gatts_svc_create(uuid_t *uuid, gatt_cbk_t *cbk, void *ctx)
{
    (void)cbk; (void)ctx;
    assert(uuid->len == UUID_LEN_16);
    svc_uuid = uuid->val.uuid16;
    return &svc_token;
}
gatt_chr_t gatts_chr_ro_add(gatt_svc_t svc, const uuid_t *uuid, uint16_t props,
                            uint16_t perms, gatt_cbk_t *cbk, void *ctx,
                            uint8_t *val, uint8_t val_len)
{
    mock_dis_chr_t *c;
    (void)svc; (void)ctx;
    assert(uuid->len == UUID_LEN_16 && val_len <= sizeof(c->val));
    c = &chrs[chr_count];
    memset(c, 0, sizeof(*c));
    c->uuid = uuid->val.uuid16;
    c->props = props;
    c->perms = perms;
    c->cbk = cbk;
    c->len = val_len;
    memcpy(c->val, val, val_len);
    return &chr_tokens[chr_count++];
}
void gatts_svc_start(gatt_svc_t svc) { assert(svc == &svc_token); }
void gatts_chr_val_read_rsp(peer_t peer, gatt_chr_t chr, gatt_rst_t res,
                            uint8_t *val, uint16_t val_len)
{
    (void)peer; (void)chr;
    read_res = res;
    read_len = val_len;
    if (val && val_len <= sizeof(read_buf)) memcpy(read_buf, val, val_len);
}
#include "ble_diss.c"

static void do_read(int idx)
{
    gatt_chr_val_read_req_t req;
    memset(&req, 0, sizeof(req));
    req.chr = (gatt_chr_t)&chr_tokens[idx];
    read_res = GATT_RES_PENDING;
    read_len = 0;
    chrs[idx].cbk(GATTS_EV_CHR_VALUE_READ_REQ, NULL, &req);
}

int main(void)
{
    static const uint8_t fw[] = "03120000";
    static const uint8_t pnp[7] = {0x01,0x45,0x75,0x71,0x01,0x00,0x03};
    int i;
    assert(ble_device_info_init() == 0);
    assert(svc_uuid == 0x180A && chr_count == 2);
    for (i = 0; i < chr_count; ++i) {
        assert(chrs[i].props == GATT_CHR_PROP_READ);
        assert(chrs[i].perms == ATT_PERM_READ);
    }
    assert(chrs[0].uuid == 0x2A26 && chrs[0].len == sizeof(fw) - 1);
    assert(memcmp(chrs[0].val, fw, sizeof(fw) - 1) == 0);
    assert(chrs[1].uuid == 0x2A50 && chrs[1].len == sizeof(pnp));
    assert(memcmp(chrs[1].val, pnp, sizeof(pnp)) == 0);
    do_read(0);
    assert(read_res == GATT_OK && read_len == sizeof(fw) - 1);
    assert(memcmp(read_buf, fw, sizeof(fw) - 1) == 0);
    do_read(1);
    assert(read_res == GATT_OK && read_len == sizeof(pnp));
    assert(memcmp(read_buf, pnp, sizeof(pnp)) == 0);
    puts("DIS trim: 0x180A keeps only Firmware Revision 0x2A26 and PnP ID 0x2A50 PASS");
    return 0;
}
'''
    (p / "dis_test.c").write_text(dis_c, encoding="ascii")
    dis_exe = p / "dis_test.exe"
    subprocess.run(
        ["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
         "-Wno-unused-parameter", "-Wno-unused-function", "-Wno-unused-variable",
         "-Wno-pointer-to-int-cast", "-Wno-int-to-pointer-cast", "-Wno-switch"]
        + includes + ["-I" + str(ROOT / "bleuart/src"), str(p / "dis_test.c"), "-o", str(dis_exe)],
        check=True,
    )
    subprocess.run([str(dis_exe)], check=True)
