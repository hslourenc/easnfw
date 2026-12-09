"""Shared candidate build and image-signing operations for MCUboot cases."""

import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import common_prepare

VERSION = "1.2.3-mcubootreq001"
SLOT_SIZE = 0x74000


def prepare(kind, output, candidate_version, custom_image=False, log_dir=None):
    if custom_image:
        if not output.is_file():
            raise FileNotFoundError(f"candidate image not found: {output}")
        return
    if candidate_version != VERSION:
        raise ValueError("a custom candidate version requires --image and a prebuilt image")
    common_prepare.baseline_version()
    config = (common_prepare.BUILD / "app/zephyr/.config").read_text()
    key = re.search(r'^CONFIG_MCUBOOT_SIGNATURE_KEY_FILE="([^"]+)"', config, re.MULTILINE)
    if not key:
        raise RuntimeError("cannot determine baseline signing key")
    if not Path(key.group(1)).is_file():
        raise FileNotFoundError(f"baseline signing key not found: {key.group(1)}")
    workspace = common_prepare.workspace()
    imgtool = workspace / "bootloader/mcuboot/scripts/imgtool.py"
    if not imgtool.is_file():
        raise FileNotFoundError(f"MCUboot imgtool not found: {imgtool}")

    with tempfile.TemporaryDirectory(prefix="easnfwcli-candidate-") as directory:
        root = Path(directory)
        source = root / "app"
        shutil.copytree(common_prepare.APP, source, ignore=shutil.ignore_patterns("build*"))
        shutil.copyfile(common_prepare.CLI_DIR / "VERSION.mcubootreq001", source / "VERSION")
        build = root / "build"
        common_prepare.west("build", "--sysbuild", "--pristine", "-b", common_prepare.BOARD,
                            source, "-d", build, "--", "-DEXTRA_CONF_FILE=verif.conf",
                            f'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="{key.group(1)}"',
                            log_path=log_dir / "candidate-build.log" if log_dir else None,
                            description=f"Building EASNFW-SENSOR candidate for {output.name}")
        signed = build / "app/zephyr/zephyr.signed.bin"
        raw = signed.with_name("zephyr.bin")
        image = signed.read_bytes()
        if VERSION.encode("ascii") not in image or len(image) < 32:
            raise ValueError("candidate build has an unexpected version or incomplete header")
        magic, load, header, _, _, flags, major, minor, revision, build_num, _ = \
            struct.unpack_from("<IIHHIIBBHII", image)
        if magic != 0x96F3B83D or flags != 0x100 or len(image) >= SLOT_SIZE:
            raise ValueError("unexpected MCUboot image header or image exceeds slot size")
        output.parent.mkdir(parents=True, exist_ok=True)
        tool = [sys.executable, str(imgtool)]
        sign = tool + ["sign", "--version", f"{major}.{minor}.{revision}+{build_num}",
                       "--slot-size", str(SLOT_SIZE), "--header-size", str(header),
                       "--align", "4", "--rom-fixed", str(load)]
        if kind == "unsigned":
            subprocess.run(sign + [str(raw), str(output)], check=True)
        elif kind == "wrong-key":
            wrong_key = root / "wrong.pem"
            subprocess.run(tool + ["keygen", "-t", "ecdsa-p256", "-k", str(wrong_key)],
                           check=True)
            subprocess.run(sign + ["-k", str(wrong_key), str(raw), str(output)], check=True)
        elif kind == "bad-magic":
            output.write_bytes(bytes([image[0] ^ 1]) + image[1:])
        elif kind == "valid":
            output.write_bytes(image)
        else:
            raise ValueError(f"unknown candidate kind: {kind}")
