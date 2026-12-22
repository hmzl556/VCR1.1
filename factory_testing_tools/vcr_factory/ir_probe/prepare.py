"""Create isolated bootloader-free Keil project for remote B; do not write the DUT project."""
from pathlib import Path
import os
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
BASE = ROOT / "bleuart" / "prj"
DEST = HERE / "keil"
DEST.mkdir(exist_ok=True)
tree = ET.parse(BASE / "ble_dtss.uvprojx")
root = tree.getroot()
target = root.find(".//Target")

def relative(path):
    return os.path.relpath(path, DEST).replace("/", "\\")

def set_all(tag, value):
    for n in target.iter(tag):
        n.text = value

target.find("TargetName").text = "VCR_IR_Probe_Standalone"
set_all("OutputDirectory", ".\\Objects\\")
set_all("OutputName", "VCR_IR_Probe_Standalone")
set_all("ListingPath", ".\\Listings\\")
set_all("RunUserProg1", "0")
set_all("RunUserProg2", "0")
set_all("UserProg1Name", "")
set_all("UserProg2Name", "")
set_all("ScatterFile", ".\\probe.sct")
set_all("Misc", relative(ROOT / "cs" / "src" / "symdefs.obj") + " --keep=startup_br1601x.o(HEAP)")
for node in target.iter("IncludePath"):
    if node.text and node.text.strip():
        node.text = ";".join(relative(BASE / p.replace("\\", "/")) for p in node.text.split(";") if p)

# Only core, required chip drivers and existing raw IR codec are linked.
keep = {"system_br1601x.c", "startup_br1601x.s", "cs.lib", "gpio.c", "rcc.c", "tim.c", "lpuart.c", "iwdg.c", "misc.c", "ir_raw.c"}
groups = target.find("Groups")
for group in list(groups):
    files = group.find("Files")
    if files is None:
        groups.remove(group)
        continue
    for item in list(files):
        if item.findtext("FileName") not in keep:
            files.remove(item)
        else:
            p = item.find("FilePath")
            p.text = relative(BASE / p.text.replace("\\", "/"))
    if not list(files):
        groups.remove(group)
g = ET.SubElement(groups, "Group")
ET.SubElement(g, "GroupName").text = "IR Probe B only"
f = ET.SubElement(ET.SubElement(g, "Files"), "File")
ET.SubElement(f, "FileName").text = "probe.c"
ET.SubElement(f, "FileType").text = "1"
ET.SubElement(f, "FilePath").text = "..\\probe.c"
tree.write(DEST / "VCR_IR_Probe_Standalone.uvprojx", encoding="utf-8", xml_declaration=True)
print(DEST / "VCR_IR_Probe_Standalone.uvprojx")
