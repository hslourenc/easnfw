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


def _copy_sources(root, component="sensor"):
    source = root / f"fw/easnfw-{component}/app"
    source.parent.mkdir(parents=True)
    app = common_prepare.APP if component == "sensor" else common_prepare.CLOUD_APP
    shutil.copytree(app, source, ignore=shutil.ignore_patterns("build*"))
    shutil.copytree(common_prepare.REPO / "fw/shared", root / "fw/shared",
                    ignore=shutil.ignore_patterns("build*"))
    shutil.copyfile(common_prepare.CLI_DIR / "VERSION.mcubootreq001", source / "VERSION")
    return source


def prepare(kind, output, candidate_version, custom_image=False, log_dir=None, *,
            component="sensor", automatic=False):
    if component not in ("sensor", "cloud"):
        raise ValueError(f"unknown firmware component: {component}")
    if custom_image:
        if not output.is_file():
            raise FileNotFoundError(f"candidate image not found: {output}")
        return
    if candidate_version != VERSION:
        raise ValueError("a custom candidate version requires --image and a prebuilt image")
    if component == "sensor":
        common_prepare.baseline_version()
        baseline_build, board, slot_size = common_prepare.BUILD, common_prepare.BOARD, SLOT_SIZE
    else:
        common_prepare.baseline_cloud_version()
        baseline_build, board, slot_size = (
            common_prepare.CLOUD_BUILD, common_prepare.CLOUD_BOARD, 0x70000)
    config = (baseline_build / "app/zephyr/.config").read_text()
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
        source = _copy_sources(root, component)
        build = root / "build"
        conf = "verif.conf"
        if automatic and component == "cloud":
            (source / "automatic-update.conf").write_text(
                "CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR=y\n"
                "CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION=y\n", encoding="ascii")
            conf += ";automatic-update.conf"
        if kind == "startup-failure":
            symbol = ("EASNFW_VERIF_FAIL_READINESS_START" if component == "sensor"
                      else "EASNFW_VERIF_FAIL_MODEM_INIT")
            (source / "startup-failure.conf").write_text(f"CONFIG_{symbol}=y\n",
                                                         encoding="ascii")
            conf += ";startup-failure.conf"
        sysbuild_options = [f"-DEXTRA_CONF_FILE={conf}",
                            f'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="{key.group(1)}"']
        if component == "sensor":
            sysbuild_options.extend(common_prepare.sensor_console_options(source))
        if automatic:
            sysbuild_options += ["-DSB_CONFIG_EASNFW_TRIAL_WATCHDOG=y",
                                 "-DSB_CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS=30000"]
        common_prepare.west("build", "--sysbuild", "--pristine", "-b", board,
                            source, "-d", build, "--", *sysbuild_options,
                            log_path=log_dir / "candidate-build.log" if log_dir else None,
                            description=f"Building EASNFW-{component.upper()} candidate for {output.name}")
        signed = build / "app/zephyr/zephyr.signed.bin"
        raw = signed.with_name("zephyr.bin" if component == "sensor" else "tfm_merged.hex")
        image = signed.read_bytes()
        if VERSION.encode("ascii") not in image or len(image) < 32:
            raise ValueError("candidate build has an unexpected version or incomplete header")
        magic, load, header, _, _, flags, major, minor, revision, build_num, _ = \
            struct.unpack_from("<IIHHIIBBHII", image)
        if magic != 0x96F3B83D or flags != 0x100 or len(image) >= slot_size:
            raise ValueError("unexpected MCUboot image header or image exceeds slot size")
        output.parent.mkdir(parents=True, exist_ok=True)
        tool = [sys.executable, str(imgtool)]
        sign = tool + ["sign", "--version", f"{major}.{minor}.{revision}+{build_num}",
                       "--slot-size", str(slot_size), "--header-size", str(header),
                       "--align", "4", "--rom-fixed", str(load)]
        if component == "cloud":
            sign.append("--pad-header")
        if kind == "unsigned":
            subprocess.run(sign + [str(raw), str(output)], check=True)
        elif kind == "wrong-key":
            wrong_key = root / "wrong.pem"
            subprocess.run(tool + ["keygen", "-t", "ecdsa-p256", "-k", str(wrong_key)],
                           check=True)
            subprocess.run(sign + ["-k", str(wrong_key), str(raw), str(output)], check=True)
        elif kind == "bad-magic":
            output.write_bytes(bytes([image[0] ^ 1]) + image[1:])
        elif kind in ("valid", "startup-failure"):
            output.write_bytes(image)
        else:
            raise ValueError(f"unknown candidate kind: {kind}")
