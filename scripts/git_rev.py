import subprocess
import time

revision = ""
try:
    revision = (
        subprocess.check_output(["git", "describe", "--always", "--abbrev=7"], stderr=subprocess.DEVNULL)
        .strip()
        .decode("utf-8")
    )
    # Version.h stamped by the release workflow
    changed = subprocess.call(
        ["git", "diff", "--quiet", "HEAD", "--", ".", ":!ESPGeiger/src/App/Version.h"],
        stderr=subprocess.DEVNULL) == 1
    # an untracked source still builds
    untracked = subprocess.check_output(
        ["git", "ls-files", "--others", "--exclude-standard", "--", "ESPGeiger", "lib"],
        stderr=subprocess.DEVNULL).strip()
    if changed or untracked:
        revision += "-dirty"
except:
    pass

# no git, built from a zip: the build time, so pages still fetch new scripts
if not revision:
    revision = "nogit-" + time.strftime("%y%m%d%H%M")

print("-DGIT_VERSION='\"%s\"'" % revision)
