#!/usr/bin/env python3
"""Verify the address against the exported hardware and complete ZedBoard's DTB."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET
import zipfile


def hardware(path):
    """Read the hardware description embedded in a Vivado XSA."""
    with zipfile.ZipFile(path) as xsa:
        name, = (name for name in xsa.namelist() if name.endswith(".hwh"))
        return ET.fromstring(xsa.read(name))


def ps_config(hwh):
    """Collect PS7 parameters used to check bootloader compatibility."""
    ps, = (node for node in hwh.findall(".//MODULE") if node.get("MODTYPE") == "processing_system7")
    return {p.get("NAME"): p.get("VALUE") for p in ps.findall("PARAMETERS/PARAMETER")
            if p.get("NAME").startswith("PCW_")}


def fdtget(node, prop, kind="s"):
    """Read a device tree property as text or hexadecimal cells."""
    return subprocess.check_output(
        ["fdtget", "-t", kind, str(dtb), node, prop], universal_newlines=True
    ).strip()


def fdtput(node, prop, kind, *values):
    """Write a typed property to the output DTB."""
    subprocess.run(["fdtput", "-t", kind, str(dtb), node, prop, *map(str, values)], check=True)


def nodes(parent="/"):
    """Yield absolute node paths below parent, including parent itself."""
    yield parent
    names = subprocess.check_output(
        ["fdtget", "-l", str(dtb), parent], universal_newlines=True
    ).split()
    for name in names:
        yield from nodes(parent.rstrip("/") + "/" + name)


def new_node(node):
    """Create a device tree node at an absolute path."""
    subprocess.run(["fdtput", "-c", str(dtb), node], check=True)


xsa, dtb = map(Path, sys.argv[1:])
hwh = hardware(xsa)
mappings = {(int(node.get("BASEVALUE"), 16), int(node.get("HIGHVALUE"), 16))
            for node in hwh.findall(".//MEMRANGE") if node.get("INSTANCE") == "mixer_0"}
if mappings != {(0x43C00000, 0x43C0FFFF)}:
    raise ValueError(f"Unexpected XSA address range: {mappings}")

# The course FSBL uses the Lab 3 PS7 setup. Only interrupt routing may differ.
# Keep the reference digest here so the Lab 3 XSA is not needed at build time.
reference = "104c6e077b0cae02e21eecf57bfdac686358140e3c6f8098f42a10477205db6e"
settings = {k: v for k, v in ps_config(hwh).items()
            if "IRQ" not in k and "INTERRUPT" not in k}
if hashlib.sha256(json.dumps(settings, sort_keys=True).encode()).hexdigest() != reference:
    raise ValueError("Check FSBL compatibility with the PS7 changes")

present = list(nodes())
matches = [node for node in present if node.lower().endswith("@43c00000")]
if matches:
    node, = matches
    if tuple(int(x, 16) for x in fdtget(node, "reg", "x").split()) != (0x43C00000, 0x10000):
        raise ValueError("The generated register mapping does not match the XSA")
else:
    # HSI may omit a module-reference AXI slave. The HWH address was verified above.
    bus = "/amba_pl" if "/amba_pl" in present else "/axi"
    node = bus + "/audio-mixer@43c00000"
    new_node(node)
    fdtput(node, "reg", "x", "43c00000", "10000")
fdtput(node, "compatible", "s", "generic-uio")
fdtput(node, "linux,uio-name", "s", "AUDIO_MIXER")
fdtput(node, "status", "s", "okay")

ethernet = fdtget("/aliases", "ethernet0")
if fdtget(ethernet, "status") != "okay" or fdtget(ethernet, "phy-mode") != "rgmii-id":
    raise ValueError("Expected the enabled ZedBoard GEM0 in RGMII-ID mode")
properties = subprocess.check_output(["fdtget", "-p", str(dtb), ethernet], universal_newlines=True).split()
if "phy-handle" not in properties:
    # zynq-zed.dts uses the on-board Marvell PHY at MDIO address 0.
    phy = ethernet + "/ethernet-phy@0"
    if phy not in present:
        new_node(phy)
        fdtput(phy, "reg", "x", "0")
    handles = set()
    for path in present:
        props = subprocess.check_output(["fdtget", "-p", str(dtb), path], universal_newlines=True).split()
        if "phandle" in props:
            handles.add(int(fdtget(path, "phandle", "x"), 16))
    handle = format(max(handles, default=0) + 1, "x")
    fdtput(phy, "phandle", "x", handle)
    fdtput(ethernet, "phy-handle", "x", handle)

args = fdtget("/chosen", "bootargs").split()
args = [arg for arg in args if not arg.startswith("uio_pdrv_genirq.of_id=")]
fdtput("/chosen", "bootargs", "s", " ".join(args + ["uio_pdrv_genirq.of_id=generic-uio"]))
subprocess.run(["dtc", "-I", "dtb", "-O", "dts", "-o", str(dtb.with_suffix(".dts")), str(dtb)], check=True)
info = {"uio": node, "base": "0x43c00000", "size": "0x10000", "irq": None, "ethernet": ethernet}
dtb.with_name("hardware.json").write_text(json.dumps(info, indent=2) + "\n")
print("PASS device tree from XSA and mixer UIO address")
