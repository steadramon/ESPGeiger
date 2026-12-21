#!/usr/bin/env python3
"""Builds eboot.elf from this folder with the toolchain-xtensa package.

  build.py OUTDIR [TOOLCHAIN_BIN SDK_INCLUDE]   the two default to the PlatformIO packages
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(os.path.dirname(HERE), "src")
PKGS = os.path.expanduser("~/.platformio/packages")
CFLAGS = ("-std=gnu17 -Os -fcommon -Wall -Wpointer-arith -Wno-implicit-function-declaration "
          "-fno-inline-functions -nostdlib -mlongcalls -mno-text-section-literals "
          "-ffunction-sections -fdata-sections -free -fipa-pta").split()
LDFLAGS = "-nostdlib -Wl,--no-check-sections -Wl,--gc-sections -umain".split()
OBJS = [os.path.join(HERE, f) for f in ("eboot.c", "eboot_command.c", "ab.c")] + [os.path.join(SRC, "ab_cfg.c")]


def build(outdir, tc_bin, sdk_inc):
    gcc = os.path.join(tc_bin, "xtensa-lx106-elf-gcc")
    ar = os.path.join(tc_bin, "xtensa-lx106-elf-ar")
    os.makedirs(outdir, exist_ok=True)
    objs = []
    for c in OBJS:
        o = os.path.join(outdir, os.path.basename(c)[:-2] + ".o")
        subprocess.check_call([gcc, "-c"] + CFLAGS + ["-I", HERE, "-I", SRC, "-I", sdk_inc, c, "-o", o])
        objs.append(o)
    lib = os.path.join(outdir, "eboot.a")
    if os.path.exists(lib):
        os.remove(lib)
    subprocess.check_call([ar, "cru", lib] + objs)
    elf = os.path.join(outdir, "eboot.elf")
    subprocess.check_call([gcc, "-T" + os.path.join(HERE, "eboot.ld"), "-L", HERE] + LDFLAGS +
                          ["-Wl,-Map," + os.path.join(outdir, "eboot.map"), "-Wl,--start-group",
                           "-Wl,--sort-common", lib, "-Wl,--end-group", "-o", elf])
    return elf


if __name__ == "__main__":
    if len(sys.argv) not in (2, 4):
        sys.exit(__doc__)
    tc = sys.argv[2] if len(sys.argv) == 4 else os.path.join(PKGS, "toolchain-xtensa", "bin")
    inc = sys.argv[3] if len(sys.argv) == 4 else os.path.join(PKGS, "framework-arduinoespressif8266", "tools", "sdk", "include")
    print(build(sys.argv[1], tc, inc))
