"""Build and flash the common verification test bench."""

import os
import re
import subprocess
from pathlib import Path

CLI_DIR = Path(__file__).resolve().parent
REPO = CLI_DIR.parent.parent
APP = REPO / "fw/easnfw-sensor/app"
BUILD = CLI_DIR / "build/sensor"
BOARD = "nrf5340_audio_dk/nrf5340/cpuapp"
CLOUD_APP = REPO / "fw/easnfw-cloud/app"
CLOUD_BUILD = CLI_DIR / "build/cloud"
CLOUD_BOARD = "nrf9151dk/nrf9151/ns"


def workspace():
    zephyr = os.environ.get("ZEPHYR_BASE")
    if not zephyr or not (Path(zephyr) / "CMakeLists.txt").is_file():
        raise RuntimeError("activate the nRF Connect SDK environment and set ZEPHYR_BASE")
    return Path(zephyr).resolve().parent


def west(*args, log_path=None, description=None):
    command = ["west", *map(str, args)]
    if log_path is None:
        subprocess.run(command, cwd=workspace(), check=True)
        return
    print(f"{description}...", flush=True)
    try:
        with log_path.open("w", encoding="utf-8") as log:
            subprocess.run(command, cwd=workspace(), stdout=log,
                           stderr=subprocess.STDOUT, check=True)
    except (OSError, RuntimeError, subprocess.CalledProcessError):
        print(f"{description}: failed.", flush=True)
        raise
    except KeyboardInterrupt:
        print(f"{description}: interrupted.", flush=True)
        raise
    print(f"{description}: succeeded.", flush=True)


def baseline_version():
    return _baseline_version(BUILD)


def baseline_cloud_version():
    return _baseline_version(CLOUD_BUILD)


def _baseline_version(build):
    header = build / "app/zephyr/include/generated/zephyr/app_version.h"
    text = header.read_text()
    match = re.search(r'^#define\s+APP_VERSION_STRING\s+"([^"]+)"', text, re.MULTILINE)
    if not match:
        raise RuntimeError(f"cannot determine baseline version from {header}")
    for path in (build / "domains.yaml", build / "app/zephyr/zephyr.signed.hex",
                 build / "mcuboot/zephyr/zephyr.hex"):
        if not path.is_file():
            raise RuntimeError(f"baseline build artifact missing: {path}")
    return match.group(1)


def flash(device_id, log_path=None):
    if not device_id:
        raise ValueError("--device-id is required when flashing the SENSOR board")
    baseline_version()
    west("flash", "-d", BUILD, "--no-rebuild", "--dev-id", device_id,
         log_path=log_path,
         description=f"Flashing retained EASNFW-SENSOR verification build {BUILD} to {device_id}")


def prepare(device_id, log_dir=None):
    if not device_id:
        raise ValueError("--device-id is required for common preparation")
    west("build", "--sysbuild", "--pristine", "-b", BOARD, APP, "-d", BUILD,
         "--", "-DEXTRA_CONF_FILE=verif.conf",
         log_path=log_dir / "common-build.log" if log_dir else None,
         description=f"Building EASNFW-SENSOR verification image for {BOARD} in {BUILD}")
    flash(device_id, log_path=log_dir / "common-flash.log" if log_dir else None)


def flash_cloud(device_id, log_path=None):
    if not device_id:
        raise ValueError("--cloud-device-id is required when flashing EASNFW-CLOUD")
    baseline_cloud_version()
    west("flash", "-d", CLOUD_BUILD, "--no-rebuild", "--dev-id", device_id,
         log_path=log_path,
         description=f"Flashing retained EASNFW-CLOUD verification build {CLOUD_BUILD} to {device_id}")


def prepare_cloud(device_id, log_dir=None):
    if not device_id:
        raise ValueError("--cloud-device-id is required for EASNFW-CLOUD preparation")
    west("build", "--sysbuild", "--pristine", "-b", CLOUD_BOARD, CLOUD_APP,
         "-d", CLOUD_BUILD, "--", "-DEXTRA_CONF_FILE=verif.conf",
         log_path=log_dir / "common-build.log" if log_dir else None,
         description=f"Building EASNFW-CLOUD verification image for {CLOUD_BOARD} in {CLOUD_BUILD}")
    flash_cloud(device_id, log_path=log_dir / "common-flash.log" if log_dir else None)
