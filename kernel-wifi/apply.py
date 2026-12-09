#!/usr/bin/env python3
"""Puts MediaTek's Wi-Fi stack for the MT6625L radio into a 7.0 kernel tree.

The stack itself is not kept here: it is taken from frank-w's Banana Pi tree (branch
6.0-mt6625), where it was carried forward to kernel 6.0 for the MT7623 chip. On top of it comes
stack-7.0.patch: the changes for kernel 7.0 and the glue for the MT6735/MT6737 chip.

Usage: apply.py KERNEL-TREE STACK-TREE
Safe to run again: the stack's folder in the kernel tree is replaced each time.
"""
import pathlib
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
SUB = "drivers/misc/mediatek"
GLUE = "connectivity/common/conn_soc"


def add_line(path, marker, line, before=None):
    text = path.read_text()
    if marker in text:
        return
    if before is None:
        text = text.rstrip("\n") + "\n" + line + "\n"
    else:
        at = text.rindex(before)
        text = text[:at] + line + "\n" + text[at:]
    path.write_text(text)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    tree, stack = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    source, target = stack / SUB, tree / SUB
    if not (source / "connectivity").is_dir():
        sys.exit("no Wi-Fi stack in %s" % source)
    if target.exists():
        shutil.rmtree(target)
    shutil.copytree(source, target)
    # the glue for this chip starts as a copy of the MT7623 one; the patch turns it into ours
    shutil.copytree(target / GLUE / "mt7623", target / GLUE / "mt6735")
    subprocess.run(["patch", "-s", "-p1", "-d", str(target), "-i", str(HERE / "stack-7.0.patch")],
                   check=True)
    misc = tree / "drivers/misc"
    add_line(misc / "Kconfig", SUB + "/Kconfig", 'source "%s/Kconfig"' % SUB, before="endmenu")
    add_line(misc / "Makefile", "mediatek/", "obj-$(CONFIG_MTK_COMBO)\t\t+= mediatek/")
    print("Wi-Fi stack placed in %s" % target)


if __name__ == "__main__":
    main()
