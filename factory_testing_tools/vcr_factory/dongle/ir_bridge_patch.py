from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
DEMO = (Path(sys.argv[1]) if len(sys.argv)>1 else HERE / "keil") / "demo" / "ble" / "dt_sdk"
SRC = DEMO / "user" / "src"

def replace(path, old, new):
    text = path.read_text(encoding="utf-8")
    if new in text:
        return
    if text.count(old) != 1:
        raise RuntimeError(f"Patch anchor not unique: {path}: {old}")
    path.write_text(text.replace(old, new), encoding="utf-8")

shutil.copyfile(HERE / "ir_bridge.inc", SRC / "ir_bridge.inc")
app = SRC / "app_task.c"
s = app.read_text(encoding="utf-8")
if '#include "ir_bridge.inc"' not in s:
    app.write_text(s + '\n#include "ir_bridge.inc"\n', encoding="utf-8")
at = SRC / "atprocess.c"
replace(at, 'extern void vcr_ir_arm(void);', '''extern int vcr_irb_begin(int ping);
static int at_vcr_irb_handler(const char *match,const char *arg){
    (void)match;
    if (*arg && strcmp(arg,"?")) return CMD_INVALID_FORMAT;
    return vcr_irb_begin(*arg=='?') ? CMD_NO_ERR : CMD_RUNING_FAILED;
}
extern void vcr_ir_arm(void);''')
replace(at, '    {"VCRIR", at_vcr_ir_handler},', '    {"VCRIRB", at_vcr_irb_handler},\n    {"VCRIR", at_vcr_ir_handler},')
main = SRC / "main.c"
replace(main, '    extern void vcr_ir_poll(void);', '    extern void vcr_ir_poll(void);\n    extern void vcr_irb_poll(void);')
replace(main, '        vcr_ir_poll();', '        vcr_ir_poll();\n        vcr_irb_poll();')
