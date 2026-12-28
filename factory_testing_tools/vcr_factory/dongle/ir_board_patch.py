"""Install the VCR1-IR board emitter/feedback driver in the generated Dongle project."""
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent


def replace(path, old, new):
    text = path.read_text(encoding="utf-8")
    if new in text:
        return
    if text.count(old) != 1:
        raise RuntimeError(f"Patch anchor not unique: {path}: {old}")
    path.write_text(text.replace(old, new), encoding="utf-8")


def install(stage):
    src = stage / "demo" / "ble" / "dt_sdk" / "user" / "src"
    shutil.copyfile(HERE / "ir_board.inc", src / "ir_board.inc")

    app = src / "app_task.c"
    text = app.read_text(encoding="utf-8")
    if '#include "ir_board.inc"' not in text:
        app.write_text(text.rstrip() + '\n\n#include "ir_board.inc"\n', encoding="utf-8")

    at = src / "atprocess.c"
    replace(at, "extern void vcr_ir_arm(void);", r'''extern int vcr_irtx_start(uint8_t kind,uint8_t a,uint8_t c);
static int vcr_tx_hex2(const char **pp,unsigned *out)
{
    const char *p=*pp;
    unsigned v=0u,i;
    for (i=0u;i<2u;i++) {
        char ch=*p++;
        if (ch>='0' && ch<='9') v=(v<<4)|(unsigned)(ch-'0');
        else if (ch>='A' && ch<='F') v=(v<<4)|(unsigned)(ch-'A'+10);
        else if (ch>='a' && ch<='f') v=(v<<4)|(unsigned)(ch-'a'+10);
        else return 0;
    }
    *pp=p;*out=v;return 1;
}
static int at_vcr_tx_handler(const char *match,const char *arg)
{
    const char *p=arg;
    unsigned kind,a,c;
    (void)match;
    if (*p++!='=') return CMD_INVALID_FORMAT;
    if (!strncmp(p,"NEC,",4)) kind=0u;
    else if (!strncmp(p,"RC6,",4)) kind=1u;
    else return CMD_INVALID_FORMAT;
    p+=4;
    if (!vcr_tx_hex2(&p,&a) || *p++!=',') return CMD_INVALID_FORMAT;
    if (!vcr_tx_hex2(&p,&c) || *p!='\0') return CMD_INVALID_FORMAT;
    return vcr_irtx_start((uint8_t)kind,(uint8_t)a,(uint8_t)c) ? CMD_NO_ERR : CMD_RUNING_FAILED;
}
extern int vcr_ircap_arm(void);
static int at_vcr_cap_handler(const char *match,const char *arg)
{
    (void)match;
    if (*arg) return CMD_INVALID_FORMAT;
    return vcr_ircap_arm() ? CMD_NO_ERR : CMD_RUNING_FAILED;
}
extern void vcr_ir_arm(void);''')
    replace(at, '    {"VCRIR", at_vcr_ir_handler},',
            '    {"VCRCAP", at_vcr_cap_handler},\n    {"VCRTX", at_vcr_tx_handler},\n    {"VCRIR", at_vcr_ir_handler},')

    main = src / "main.c"
    replace(main, "    extern void vcr_ir_poll(void);",
            "    extern void vcr_ir_poll(void);\n"
            "    extern void vcr_irtx_init(void);\n"
            "    extern void vcr_irtx_poll(void);\n"
            "    extern void vcr_ircap_poll(void);\n"
            "    vcr_irtx_init();")
    replace(main, "        vcr_ir_poll();", "        vcr_ir_poll();\n        vcr_irtx_poll();\n        vcr_ircap_poll();")


if __name__ == "__main__":
    install(Path(sys.argv[1]))
