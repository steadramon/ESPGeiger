#!/usr/bin/env python3
"""Builds ESPGeiger_webinstall.<version>.zip, a folder + offsets.json per env

The webinstaller repo reads each offsets.json for its manifest.json, so a new
chip family is one line in INCLUDE_TO_CHIP.
"""
from __future__ import annotations
import json
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
BUILD_DIR = REPO / ".pio" / "build"

# arduino-esp32 include subdir -> esp-web-tools chipFamily label
INCLUDE_TO_CHIP = {
    "esp32s3": "ESP32-S3",
    "esp32s2": "ESP32-S2",
    "esp32c3": "ESP32-C3",
    "esp32c2": "ESP32-C2",
    "esp32c6": "ESP32-C6",
    "esp32h2": "ESP32-H2",
    "esp32":   "ESP32",
}
ESP8266_CHIP = "ESP8266"


def detect_chip_family(metadata: dict) -> str | None:
    """Find which esp32X include path is on the build's include list."""
    includes = metadata.get("includes", {}).get("build", [])
    hit = None
    for inc in includes:
        for key in INCLUDE_TO_CHIP:
            if f"/{key}/" in inc:
                if hit is None or len(key) > len(hit):
                    hit = key
    return INCLUDE_TO_CHIP[hit] if hit else None


def pio_metadata(env: str) -> dict:
    out = subprocess.check_output(
        ["pio", "project", "metadata", "-e", env, "--json-output"],
        cwd=str(REPO),
    )
    return json.loads(out).get(env, {})


def app_offset_from_table(flash_images: list) -> str | None:
    """pioarduino has no application_offset in the metadata: first factory/ota_0 in the table."""
    for img in flash_images:
        if int(img["offset"], 16) != 0x8000 or not Path(img["path"]).exists():
            continue
        data = Path(img["path"]).read_bytes()
        for i in range(0, len(data) - 31, 32):
            e = data[i:i + 32]
            if e[:2] != b"\xaa\x50":
                break
            if e[2] == 0 and e[3] in (0x00, 0x10):
                return hex(int.from_bytes(e[4:8], "little"))
    return None


def env_payload(env: str, env_build: Path, dest_root: Path) -> bool:
    meta = pio_metadata(env)
    flash_images = meta.get("extra", {}).get("flash_images", [])
    app_offset = meta.get("extra", {}).get("application_offset")
    if app_offset is None:
        app_offset = app_offset_from_table(flash_images)
    chip = detect_chip_family(meta)
    if not flash_images or app_offset is None or chip is None:
        sys.exit(f"{env}: missing PIO metadata (images {len(flash_images)}, app offset {app_offset}, chip {chip})")

    dest = dest_root / env
    dest.mkdir(parents=True, exist_ok=True)

    parts = []
    for img in flash_images:
        src = Path(img["path"])
        if not src.exists():
            sys.exit(f"{env}: image missing {src}")
        shutil.copy2(src, dest / src.name)
        parts.append({"file": src.name, "offset": int(img["offset"], 16)})

    fw = env_build / "firmware.bin"
    shutil.copy2(fw, dest / "firmware.bin")
    parts.append({"file": "firmware.bin", "offset": int(app_offset, 16)})

    with open(dest / "offsets.json", "w") as f:
        json.dump({"chipFamily": chip, "parts": parts}, f, indent=2)
    print(f"  {env}: {chip}, {len(parts)} parts")
    return True


def esp8266_payload(env: str, env_build: Path, dest_root: Path) -> bool:
    fw = env_build / "firmware.bin"
    if not fw.exists():
        return False
    dest = dest_root / env
    dest.mkdir(parents=True, exist_ok=True)
    shutil.copy2(fw, dest / "firmware.bin")
    with open(dest / "offsets.json", "w") as f:
        json.dump({"chipFamily": ESP8266_CHIP,
                   "parts": [{"file": "firmware.bin", "offset": 0}]}, f, indent=2)
    print(f"  {env}: {ESP8266_CHIP}, 1 part")
    return True


def main():
    version = sys.argv[1] if len(sys.argv) > 1 else "dev"
    payload_dir = REPO / "webinstall_payload"
    if payload_dir.exists():
        shutil.rmtree(payload_dir)
    payload_dir.mkdir()

    count = 0
    for env_build in sorted(BUILD_DIR.glob("*/")):
        if (env_build / "bootloader.bin").exists():
            if env_payload(env_build.name, env_build, payload_dir):
                count += 1
        elif (env_build / "firmware.bin").exists():
            # ESP8266 builds: no bootloader split needed, single firmware.bin.
            if esp8266_payload(env_build.name, env_build, payload_dir):
                count += 1

    if count == 0:
        sys.exit("no envs to package")

    zip_path = REPO / f"ESPGeiger_webinstall.{version}.zip"
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as zf:
        for root, _, files in os.walk(payload_dir):
            for name in files:
                p = Path(root) / name
                zf.write(p, p.relative_to(payload_dir))
    shutil.rmtree(payload_dir)
    print(f"wrote {zip_path.relative_to(REPO)} ({count} envs)")


if __name__ == "__main__":
    main()
