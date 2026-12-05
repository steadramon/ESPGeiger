# ESP8266: every bin carries the A/B eboot in sector 0, in place of the core's.
# Runs when the library is pulled in, for any env; other chips do nothing

Import("env", "pio_lib_builder")
import os
import sys
from SCons.Action import ListAction
from SCons.Script import DefaultEnvironment

proj = DefaultEnvironment()
if proj.get("PIOPLATFORM") != "espressif8266":
    Return()

here = os.path.join(pio_lib_builder.path, "eboot")
platform = proj.PioPlatform()
fw = platform.get_package_dir("framework-arduinoespressif8266")
tc = os.path.join(platform.get_package_dir("toolchain-xtensa"), "bin")
os.environ["AB_FW_TOOLS"] = os.path.join(fw, "tools")
sys.path.insert(0, here)
sys.dont_write_bytecode = True
import abimage  # noqa: E402
import mkeboot  # noqa: E402


def splice(target, source, env):
    bin_ = str(target[0])
    out = os.path.join(proj.subst("$BUILD_DIR"), "eboot")
    elf = mkeboot.build(out, tc, os.path.join(fw, "tools", "sdk", "include"))
    abimage.splice(elf, bin_, bin_ + ".ab", tc)
    with open(bin_ + ".ab", "rb") as f:
        want = f.read(4096)
    os.replace(bin_ + ".ab", bin_)
    with open(bin_, "rb") as f:
        if f.read(4096) != want:
            raise RuntimeError("%s: sector 0 is not the A/B eboot" % bin_)


# Part of the bin's own builder, not a post action on it: PlatformIO attaches a post action at once
# when the file is already on disk, before the bin has a builder, and SCons drops it (an incremental
# build then left the stock eboot in the bin, 12-02)
builder = proj["BUILDERS"]["ElfToBin"]
builder.action = ListAction([builder.action, proj.VerboseAction(splice, "Splicing eboot-ab into $TARGET")])
