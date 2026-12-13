#!/usr/bin/env python3
"""eboot-ab images.

  abimage.py splice EBOOT.elf IN.bin OUT.bin   IN with its sector 0 swapped for EBOOT, crc redone
  abimage.py cfg GOOD.bin OUT.bin              8 KB for 0x200000: GOOD as last-good, nothing on trial
  abimage.py show CFG.bin                      the two config sectors read back
  abimage.py check BIN...                      exit 1 naming each BIN whose sector 0 is not the A/B eboot
"""
import argparse, os, struct, sys

PKGS = os.path.expanduser("~/.platformio/packages")
FW = os.environ.get("AB_FW_TOOLS") or os.path.join(PKGS, "framework-arduinoespressif8266", "tools")
TC = os.path.join(PKGS, "toolchain-xtensa", "bin")
sys.path.insert(0, FW)
import elf2bin as E   # noqa: E402

MAGIC, NONE = 0xEBAB0001, 0xFFFFFFFF
FIELDS = "magic seq src dst len trial good_len good_crc crc copied boots rolled".split()


def splice(eboot, src, out, tc=TC):
    raw = open(src, "rb").read()
    mode, sf = raw[2], raw[3]
    inv = lambda d, v: next(k for k, x in d.items() if x == v)   # noqa: E731
    a = argparse.Namespace(path=tc, flash_mode=inv(E.fmodeb, mode),
                           flash_freq=inv(E.ffreqb, sf & 15), flash_size=inv(E.fsizeb, sf >> 4))
    with open(out, "wb") as f:
        E.write_bin(f, a, eboot, [".text", ".rodata"], 4096)
    boot = open(out, "rb").read()
    assert len(boot) == 4096 and boot[2:4] == raw[2:4], "header differs"
    open(out, "wb").write(boot + raw[4096:])
    add_crc(out)


def is_ab(path):
    """sector 0 holds the A/B eboot: its config magic is a literal in the code"""
    with open(path, "rb") as f:
        return struct.pack("<I", MAGIC) in f.read(4096)


def add_crc(path):
    """elf2bin's length and crc, but over the image without the flash mode byte: Updater sets it"""
    raw = bytearray(open(path, "rb").read())
    mode = raw[2]
    raw[2] = 0
    E.store_word(raw, E.crcsize_offset, 0)
    E.store_word(raw, E.crcval_offset, 0)
    crc = E.crc8266(raw)
    raw[2] = mode
    E.store_word(raw, E.crcsize_offset, len(raw))
    E.store_word(raw, E.crcval_offset, crc)
    open(path, "wb").write(raw)


def cfg_bytes(c):
    w = [c[k] for k in FIELDS]
    body = struct.pack("<8I", *w[:8])
    w[8] = E.crc8266(body)
    return struct.pack("<12I", *w)


def cfg(good, out):
    raw = open(good, "rb").read()
    glen, gcrc = struct.unpack_from("<2I", raw, 0x1010)
    assert glen == len(raw)
    c = dict(magic=MAGIC, seq=1, src=0, dst=0, len=0, trial=0, good_len=glen, good_crc=gcrc,
             crc=0, copied=0, boots=0, rolled=NONE)
    sec = cfg_bytes(c).ljust(4096, b"\xff")
    open(out, "wb").write(sec + b"\xff" * 4096)
    print("good %#x crc %08x" % (glen, gcrc))


def show(path):
    raw = open(path, "rb").read()
    for i in range(2):
        w = struct.unpack_from("<12I", raw, i * 4096)
        c = dict(zip(FIELDS, w))
        ok = c["magic"] == MAGIC and c["crc"] == E.crc8266(raw[i * 4096:i * 4096 + 32])
        print("sector %d %s %s" % (i, "ok " if ok else "-- ", " ".join("%s=%x" % kv for kv in c.items())))


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "splice" and len(sys.argv) == 5:
        splice(*sys.argv[2:])
    elif cmd == "cfg" and len(sys.argv) == 4:
        cfg(*sys.argv[2:])
    elif cmd == "show" and len(sys.argv) == 3:
        show(sys.argv[2])
    elif cmd == "check" and len(sys.argv) > 2:
        bad = [b for b in sys.argv[2:] if not is_ab(b)]
        for b in bad:
            print("%s: sector 0 is not the A/B eboot" % b, file=sys.stderr)
        sys.exit(1 if bad else 0)
    else:
        sys.exit(__doc__)
