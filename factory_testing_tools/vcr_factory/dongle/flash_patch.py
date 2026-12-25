"""Install the SWD programmer in the generated Dongle project."""
import hashlib
from pathlib import Path
import shutil
import struct
import sys
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
LOADER_SHA256 = "5abff0608372ee8ee94aae1ad48c0789fd040960cccee3a8ed18c949e842f098"


def build_loader(path):
    elf = path.read_bytes()
    if hashlib.sha256(elf).hexdigest() != LOADER_SHA256:
        raise ValueError("Expected the BARROT r6103 BR1601A02 512 KiB flash algorithm")
    section_offset = struct.unpack_from("<I", elf, 32)[0]
    entry_size, count, names_index = struct.unpack_from("<HHH", elf, 46)
    sections = [struct.unpack_from("<10I", elf, section_offset + i * entry_size)
                for i in range(count)]

    def data(section):
        return elf[section[4]:section[4] + section[5]]

    def name(strings, offset):
        return strings[offset:strings.index(b"\0", offset)].decode("ascii")

    section_names = data(sections[names_index])
    named = {name(section_names, s[0]): s for s in sections}
    code, rw = named["PrgCode"], named["PrgData"]
    assert code[3] == 0 and rw[3] == code[5]
    symtab = named[".symtab"]
    strings = data(sections[symtab[6]])
    symbols = {}
    for offset in range(0, symtab[5], symtab[9]):
        key, value = struct.unpack_from("<II", data(symtab), offset)
        if key:
            symbols[name(strings, key)] = value
    content = data(code) + data(rw)
    assert len(content) % 4 == 0 and len(content) <= 0x900
    device = data(named["DevDscr"])
    assert struct.unpack_from("<III",device,132)==(0x01000000,0x80000,1024)
    lines = ["/* Generated from the pinned BARROT BR1601A02 FLM. */",
             "#define FLASH_ALGO_RW_OFFSET 0x%Xu" % rw[3]]
    for symbol in ("Init", "UnInit", "EraseChip", "ProgramPage", "Verify", "Verify_CRC32", "FLASH_Transfer"):
        assert symbols[symbol] & 1 and symbols[symbol] < code[5]
        lines.append("#define FLASH_ALGO_%s 0x%Xu" % (symbol, symbols[symbol]))
    lines.append("static const uint32_t flash_algo_code[] = {")
    words = struct.unpack("<%dI" % (len(content) // 4), content)
    for offset in range(0, len(words), 8):
        lines.append("    " + ", ".join("0x%08Xu" % w for w in words[offset:offset+8]) + ",")
    return "\n".join(lines + ["};", ""])


def install(path, stage):
    source = stage / "demo" / "ble" / "dt_sdk" / "user" / "src"
    (source / "factory_flash_algo.inc").write_text(build_loader(path), encoding="ascii")
    shutil.copyfile(HERE / "factory_swd.inc", source / "factory_swd.inc")
    at = source / "atprocess.c"
    text = at.read_text(encoding="utf-8")
    if '#include "vcr_dongle_version.h"' not in text:
        anchor = 'static int at_vcrft_handler(const char *match, const char *arg)'
        response = '    s_cmd_rsp_fmt_out("+VCRFT:2,BR1601A01,FACTORY");'
        if text.count(anchor) != 1 or text.count(response) != 1:
            raise ValueError("Dongle identity handler anchor is missing or ambiguous")
        text = text.replace(anchor, '#include "vcr_dongle_version.h"\n' + anchor)
        text = text.replace(response, response + '\n    s_cmd_rsp_fmt_out("+VCRFTVER:" VCR_DONGLE_VERSION);')
    anchor = "const cmd_info_t cmd_table[] = {"
    if '#include "factory_swd.inc"' not in text:
        if text.count(anchor) != 1:
            raise ValueError("AT command table anchor is missing or ambiguous")
        text = text.replace(anchor, '#include "factory_swd.inc"\n\n' + anchor +
                            '\n    {"VCRPG", at_vcrpg_handler},')
    if "pg_receive_byte((uint8_t)cCurr)" not in text:
        anchor = "char cCurr = buf[data_len];"
        if text.count(anchor) != 1:
            raise ValueError("AT UART receive anchor is missing or ambiguous")
        text = text.replace(anchor,anchor+"\n        if (pg_receive_byte((uint8_t)cCurr)) continue;")
    at.write_text(text, encoding="utf-8")
    project_dir = source.parents[1] / "prj"
    shutil.copyfile(HERE / "stamp_dongle.ps1", project_dir / "stamp_dongle.ps1")
    project = project_dir / "VCR_Dongle_A01.uvprojx"
    tree = ET.parse(project)
    before_make = tree.find(".//BeforeMake")
    command = r'powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\stamp_dongle.ps1'
    if before_make.findtext("UserProg1Name") != command or before_make.findtext("RunUserProg1") != "1":
        if before_make.findtext("RunUserProg1") == "1":
            raise ValueError("Keil Before Build/Rebuild command slot is already in use")
        before_make.find("RunUserProg1").text = "1"
        before_make.find("UserProg1Name").text = command
        tree.write(project, encoding="utf-8", xml_declaration=True)
    scatter = project_dir / "dat.sct"
    text = scatter.read_text(encoding="utf-8")
    if "atprocess.o(FACTORY_PAGE)" not in text:
        anchor = "RW_IRAM1 0x20004000 0x00008000  {    ; RW data"
        if text.count(anchor) != 1:
            raise ValueError("Dongle RW_IRAM1 scatter anchor is missing or ambiguous")
        scatter.write_text(text.replace(anchor,anchor+"\n    atprocess.o(FACTORY_PAGE)"),encoding="utf-8")
    main = source / "main.c"
    text = main.read_text(encoding="utf-8")
    anchor = "    extern void vcr_irb_poll(void);"
    if "    vcr_flash_pins_idle();" not in text:
        if text.count(anchor)!=1:
            raise ValueError("Dongle main initialization anchor is missing or ambiguous")
        text = text.replace(anchor,anchor+"\n    extern void vcr_flash_pins_idle(void);\n    vcr_flash_pins_idle();")
        main.write_text(text,encoding="utf-8")
    if "vcr_flash_led_poll();" not in text:
        init_anchor = "    vcr_flash_pins_idle();"
        loop_anchor = "        vcr_irb_poll();"
        if text.count(init_anchor)!=1 or text.count(loop_anchor)!=1:
            raise ValueError("Dongle main LED animation anchors are missing or ambiguous")
        text = text.replace(init_anchor, "    extern void vcr_flash_led_poll(void);\n"+init_anchor)
        text = text.replace(loop_anchor, loop_anchor+"\n        vcr_flash_led_poll();")
        main.write_text(text,encoding="utf-8")


if __name__ == "__main__":
    install(Path(sys.argv[1]), Path(sys.argv[2]))
