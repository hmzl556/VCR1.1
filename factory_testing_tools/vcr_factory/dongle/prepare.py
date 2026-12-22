"""Prepare the independent BR1601A01-DK factory Dongle from BARROT DAT SDK r6103.

The original SDK and the remote application are read-only inputs. No flashing.
"""
import argparse
import pathlib
import shutil
import xml.etree.ElementTree as ET


def edit(path, replacements):
    data = path.read_text(encoding="utf-8")
    for old, new in replacements:
        if data.count(old) != 1:
            raise RuntimeError(f"Unexpected SDK revision: {path.name}: {old!r}")
        data = data.replace(old, new)
    path.write_text(data, encoding="utf-8")


def usb_always_on(demo):
    """USB-powered DK has no companion MCU sleep/wakeup handshake."""
    edit(demo / "user/src/main.c", [
        ("trans_uart_send_enable(false);", "trans_uart_send_enable(true);"),
        ("    while (1)\n    {\n        cs_schedule();\n        uint8_t task_busy = task_schedule();\n"
         "        user_ble_sleep_task();\n        \n"
         "        if(task_busy == 0 && (!BLE_SLEEP_LOCK_MASK_GET())) { \n"
         "            br_sleep();\n        }\n        user_ble_wakeup_task();\n    }",
         '    /* USB Dongle: keep USART/DMA and BLE scheduling available continuously. */\n'
         '    trans_uart_event_ind("+VCRBOOT:USB_UART_ON");\n'
         '    while (1)\n    {\n        cs_schedule();\n        task_schedule();\n    }'),
    ])


def configure_dk_link(demo):
    """A01 has 256 KiB; use safe RAM defaults, not DAT's 512 KiB NV layout."""
    cfg = demo / "user/src/cfg.c"
    data = cfg.read_text(encoding="utf-8")
    start = data.index("void cfg_init(void)\n{")
    end = data.index("\nuint16_t cfg_get(", start)
    data = data[:start] + '''/* This standalone USB Dongle does not load/store DAT configuration in NV.
 * The A01 board has 256 KiB, and old DAT images assume 512 KiB. */
static uint8_t vcr_addr_type = 0;

uint8_t cfg_vcr_own_addr_type(void)
{
    return vcr_addr_type;
}

void cfg_init(void)
{
    uint8_t factory_addr[6] = {0};
    const uint8_t zero[6] = {0};
    const uint8_t erased[6] = {0xff,0xff,0xff,0xff,0xff,0xff};
    /* Bench-only static random address, unique to this prototype image. */
    const uint8_t bench_addr[6] = {0x31,0xa9,0x07,0xf2,0x84,0xc6};
    memcpy(&s_cur_cfg, &default_cfg, sizeof(s_cur_cfg));
    if (br_addr_get(factory_addr) && memcmp(factory_addr, zero, 6) &&
        memcmp(factory_addr, erased, 6)) {
        memcpy(s_cur_cfg.addr, factory_addr, 6);
        vcr_addr_type = 0;
    } else {
        memcpy(s_cur_cfg.addr, bench_addr, 6);
        vcr_addr_type = 1;
    }
    /* cfg_get()/cfg_reserver_get() use this nonzero value to access RAM. */
    g_cfg = DATA_OFFSET;
}

void cfg_factory(void)
{
    cfg_init(); /* No erase of the board's Flash/calibration area. */
}
''' + data[end:]
    cfg.write_text(data, encoding="utf-8")
    edit(cfg, [
        ("    if(s_update_id == NULL)\n        TIMER_CREATE_ONESHOT(&s_update_id, DELAY_STORE_TIME_MS, NULL, app_update_cfg_task);\n    else\n        timer_restart(&s_update_id);",
         "    /* Factory tools use volatile configuration only. */"),
    ])
    edit(demo / "user/inc/cfg.h", [
        ("void cfg_init(void);", "void cfg_init(void);\nuint8_t cfg_vcr_own_addr_type(void);"),
    ])
    edit(demo / "hal/inc/hal_flash.h", [
        ("#define FLASH_TOTAL_SIZE                512*1024", "#define FLASH_TOTAL_SIZE                (256*1024)"),
    ])
    edit(demo / "user/src/app_ble.c", [
        ("le_conn_par_t target;\n        target.peer_addr_type = addr->addr_type;\n        memcpy(target.peer_addr, addr->addr, BD_ADDR_LEN);\n        le_conn_create(&target, NULL);",
         "le_conn_par_t target = {0};\n"
         "        target.own_addr_type = cfg_vcr_own_addr_type();\n"
         "        target.peer_addr_type = addr->addr_type;\n"
         "        memcpy(target.peer_addr, addr->addr, BD_ADDR_LEN);\n"
         "        target.phys = SCH_PHY_BITS_1M;\n"
         "        target.scn_intv = 0x80;\n        target.scn_win = 0x40;\n"
         "        target.conn_intv_min = 24;\n        target.conn_intv_max = 48;\n"
         "        target.latency_max = 0;\n        target.sv_timeout = 400;\n"
         "        le_conn_create_ex(&target, NULL);"),
        ("gap_param.mac_addr_type = ADDR_TYPE_PUBLIC;", "gap_param.mac_addr_type = cfg_vcr_own_addr_type();"),
    ])
    edit(demo / "ble/src/ble_scan.c", [
        ('#include "ble_scan.h"', '#include "ble_scan.h"\n#include "cfg.h"'),
        ("param.own_addr_type = ADDR_TYPE_PUBLIC;", "param.own_addr_type = cfg_vcr_own_addr_type();"),
    ])
    edit(demo / "user/src/main.c", [
        ("    user_ble_event_cb(BLE_READY, NULL);", 
         "    if (cfg_vcr_own_addr_type() == ADDR_TYPE_RANDOM) {\n"
         "        uint8_t addr[6];\n"
         "        cfg_get(CFG_TYPE_ADDR, addr, sizeof(addr));\n"
         "        gap_set_local_addr(ADDR_TYPE_RANDOM, addr);\n"
         "    }\n    user_ble_event_cb(BLE_READY, NULL);"),
    ])
    # A successful GAP completion and peer-feature check are separate; expose
    # the real HCI reason in any disconnection, including a failed creation.
    edit(demo / "user/src/app_task.c", [
        ('USER_UART_EVENT_IND("+VCRDOWN:%u", param->disconnect_ind.conhdl);',
         'USER_UART_EVENT_IND("+VCRDOWN:%u", param->disconnect_ind.conhdl);\n'
         '                    USER_UART_EVENT_IND("+VCRREASON:%02x", param->disconnect_ind.reason);'),
    ])
    remove_dk_nv_code(demo)


def remove_dk_nv_code(demo):
    """Keep the RAM cfg API, remove unused flash persistence helpers."""
    cfg = demo / "user/src/cfg.c"
    data = cfg.read_text(encoding="utf-8")
    start = data.index("static bool flash_cfg_read(")
    end = data.index("static void app_update_cfg(app_cfg_strc_t* app)", start)
    data = data[:start] + data[end:]
    start = data.index("static bool cfg_valid_check(")
    end = data.index("void __weak sdk_default_cfg(", start)
    data = data[:start] + data[end:]
    cfg.write_text(data, encoding="utf-8")
    edit(cfg, [
        ("static uint32_t g_cur_cfg_cnt = 0;", ""),
        ("static tid_t s_update_id = NULL;", ""),
        ("    if(s_update_id != NULL){\n        timer_delete(&s_update_id);\n        app_update_cfg_task(0,NULL);\n    }",
         "    /* Runtime configuration is volatile; nothing to flush. */"),
    ])


def prepare(sdk, dest, debug_template=None):
    if dest.exists():
        raise FileExistsError(f"Use an empty destination: {dest}")
    for name in ("bsp", "cs", "demo/ble/dt_sdk"):
        shutil.copytree(sdk / name, dest / name, ignore=shutil.ignore_patterns(
            "tools", "Objects", "Listings", "*.uvguix.*", "*.uvoptx"))
    demo = dest / "demo/ble/dt_sdk"
    edit(demo / "user/src/cfg.c", [
        (".command_mode = 0,", ".command_mode = 1,"),
        (".btmode = 0x02,", ".btmode = 0x01,"),
        ("flash_cfg_read(CONFIG_AREA, g_cfg, (void *)&s_cur_cfg, sizeof(app_cfg_strc_t));\n}",
         "flash_cfg_read(CONFIG_AREA, g_cfg, (void *)&s_cur_cfg, sizeof(app_cfg_strc_t));\n"
         "    /* Factory Dongle runtime transport/role; preserve the board MAC and calibration. */\n"
         "    s_cur_cfg.uart_baud = 115200;\n    s_cur_cfg.uart_fc = 0;\n"
         "    s_cur_cfg.command_mode = 1;\n    s_cur_cfg.btmode = 1;\n"
         "    s_cur_cfg.multi_conn = 0;\n    s_cur_cfg.auto_unlock = 0;\n"
         "    s_cur_cfg.ind_prefix_type = 1;\n    s_cur_cfg.ind_suffix_type = 1;\n"
         "    s_cur_cfg.reserve[SILENT_OFF] = 0;\n"
         "    s_cur_cfg.scan_params = default_cfg.scan_params;\n}"),
    ])
    edit(demo / "user/inc/cfg.h", [
        ('BR_DEFAULT_CONFIG_VERSION\t"i2616e_00_260511_r6103"',
         'BR_DEFAULT_CONFIG_VERSION\t"VCR_DONGLE_01_261218"'),
    ])
    # The first milestone verifies the real GAP link, not DTSS/CCC or pairing.
    # A subsequent release will discover the remote's factory service.
    edit(demo / "user/src/app_task.c", [
        ("prf_dtsc_enable_prf(node->conhdl);",
         'USER_UART_EVENT_IND("+VCRLINK:%u,%02x%02x%02x%02x%02x%02x,%u",\n'
         '                         node->conhdl, node->addr[5], node->addr[4], node->addr[3],\n'
         '                         node->addr[2], node->addr[1], node->addr[0], node->addr_type);'),
        ("if(node->role == MASTER_ROLE) {\n                    if(param->disconnect_ind.reason",
         'if(node == NULL) {\n                    break;\n                }\n'
         '                if(node->role == MASTER_ROLE) {\n'
         '                    USER_UART_EVENT_IND("+VCRDOWN:%u", param->disconnect_ind.conhdl);\n'
         '                    if(param->disconnect_ind.reason'),
        ("if(s_create_tid != NULL) {\n                            ble_conn_req_t remote = {0};\n"
         "                            remote.addr_type = node->addr_type;\n"
         "                            memcpy(remote.addr, node->addr, BD_ADDR_LEN);\n"
         "                            ble_gap_connect(&remote);\n                        }\n"
         "                        else {\n                            USER_UART_EVENT_IND(IM_CONN_TIMEOUT);\n                        }",
         "/* Factory attempt is one-shot; the PC owns retry policy. */\n"
         "                        timer_delete(&s_create_tid);\n"
         "                        USER_UART_EVENT_IND(IM_CONN_TIMEOUT);"),
    ])
    edit(demo / "user/src/atprocess.c", [
        ('const cmd_info_t cmd_table[] = {',
         'static int at_vcrft_handler(const char *match, const char *arg)\n'
         '{\n    (void)match;\n    if (*arg != 0 && *arg != \'?\') return CMD_INVALID_FORMAT;\n'
         '    s_cmd_rsp_fmt_out("+VCRFT:1,BR1601A01,SCAN_LINK");\n'
         '    return CMD_NO_ERR;\n}\n\n'
         'const cmd_info_t cmd_table[] = {\n    {"VCRFT", at_vcrft_handler},'),
    ])
    usb_always_on(demo)
    configure_dk_link(demo)
    from protocol_v2 import protocol_v2
    protocol_v2(demo)
    # Independent standalone image, not the remote's bootloader APP1.
    source_project = demo / "prj/dt_sdk.uvprojx"
    project = demo / "prj/VCR_Dongle_A01.uvprojx"
    tree = ET.parse(source_project)
    targets = tree.getroot().find("Targets")
    for target in list(targets):
        if target.findtext("TargetName") != "dat":
            targets.remove(target)
            continue
        target.find("TargetName").text = "VCR_Dongle_A01"
        for e in target.iter("Define"):
            if e.text and "BR1601A02" in e.text:
                e.text = e.text.replace("BR1601A02", "BR1601A01").replace(",CFG_BLE_FC", "")
                e.text = e.text.replace(",CFG_SLEEP_IO", "").replace(",CFG_WKUP_MCU", "")
        target.find(".//CreateHexFile").text = "1"
        target.find(".//AfterMake/RunUserProg2").text = "0"
        # Keep the SDK scatter file authoritative; show the physical BR1601A01
        # Flash/RAM ranges in Keil's Target tab instead of ARMCM0 defaults.
        common = target.find(".//TargetCommonOption")
        common.find("Cpu").text = ('IROM(0x01000000,0x40000) IRAM(0x20000000,0xC000) '
                                   'CPUTYPE("Cortex-M0") CLOCK(12000000) ESEL ELITTLE')
        common.find("FlashDriverDll").text = (
            'UL2CM3(-S0 -C0 -P0 -FD20000000 -FC1000 -FN1 '
            '-FF0BR1601A01 -FS01000000 -FL040000)')
        memories = target.find(".//OnChipMemories")
        memories.find("IROM/StartAddress").text = "0x01000000"
        memories.find("IRAM/Size").text = "0xC000"
        # No automatic download just by entering debug mode.
        target.find(".//Flash1/UpdateFlashBeforeDebugging").text = "0"
    tree.write(project, encoding="utf-8", xml_declaration=True)
    source_project.unlink()
    if debug_template:
        # Mirror this repository's established CMSIS-DAP settings; never carry
        # over its file groups/breakpoints (they belong to the remote APP1).
        opt = ET.parse(debug_template)
        root = opt.getroot()
        for node in list(root):
            if node.tag == "Group":
                root.remove(node)
        target = root.find("Target")
        target.find("TargetName").text = "VCR_Dongle_A01"
        bp = target.find("TargetOption/Breakpoint")
        if bp is not None:
            bp.clear()
        opt.write(project.with_suffix(".uvoptx"), encoding="utf-8", xml_declaration=True)
    (demo / "prj/bin").mkdir(exist_ok=True)
    print(project)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=pathlib.Path)
    parser.add_argument("dest", type=pathlib.Path)
    parser.add_argument("--debug-template", type=pathlib.Path,
                        help="Existing BR1601A01 Keil .uvoptx for the user's debug probe")
    args = parser.parse_args()
    prepare(args.sdk.resolve(), args.dest.resolve(), args.debug_template)
