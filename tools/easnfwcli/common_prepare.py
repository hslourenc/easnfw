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
AUTOMATIC_SENSOR_BUILD = CLI_DIR / "build/automatic-sensor"
AUTOMATIC_CLOUD_BUILD = CLI_DIR / "build/automatic-cloud"


def sensor_console_options(app):
    """Keep verification console flow control in both sysbuild images."""
    overlay = app / "console-flow-control.overlay"
    return (f"-Dapp_EXTRA_DTC_OVERLAY_FILE={overlay}",
            f"-Dmcuboot_EXTRA_DTC_OVERLAY_FILE={overlay}")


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
         "--", "-DEXTRA_CONF_FILE=verif.conf", *sensor_console_options(APP),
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


def prepare_automatic(sensor_id, cloud_id, log_dir, before_flash):
    """Build and flash both experimental update images and retain official builds."""
    if not sensor_id or not cloud_id or sensor_id == cloud_id:
        raise ValueError("distinct EASNFW-SENSOR and EASNFW-CLOUD device IDs are required")
    for component, board, app, build in (
            ("SENSOR", BOARD, APP, BUILD), ("CLOUD", CLOUD_BOARD, CLOUD_APP, CLOUD_BUILD)):
        west("build", "--sysbuild", "--pristine", "-b", board, app, "-d", build,
             "--", "-DEXTRA_CONF_FILE=verif.conf",
             *(sensor_console_options(app) if component == "SENSOR" else ()),
             log_path=log_dir / f"official-{component.lower()}-build.log",
             description=f"Building retained EASNFW-{component} verification image")
    config = CLI_DIR / "build/automatic-cloud.conf"
    config.parent.mkdir(parents=True, exist_ok=True)
    config.write_text("CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR=y\n"
                      "CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION=y\n", encoding="ascii")
    for component, board, app, build, baseline, conf in (
            ("SENSOR", BOARD, APP, AUTOMATIC_SENSOR_BUILD, BUILD, "verif.conf"),
            ("CLOUD", CLOUD_BOARD, CLOUD_APP, AUTOMATIC_CLOUD_BUILD, CLOUD_BUILD,
             f"verif.conf;{config}")):
        baseline_config = (baseline / "app/zephyr/.config").read_text()
        key = re.search(r'^CONFIG_MCUBOOT_SIGNATURE_KEY_FILE="([^"]+)"',
                        baseline_config, re.MULTILINE)
        if not key or not Path(key.group(1)).is_file():
            raise RuntimeError(f"cannot determine EASNFW-{component} baseline signing key")
        west("build", "--sysbuild", "--pristine", "-b", board, app, "-d", build,
             "--", f"-DEXTRA_CONF_FILE={conf}",
             *(sensor_console_options(app) if component == "SENSOR" else ()),
             f'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="{key.group(1)}"',
             "-DSB_CONFIG_EASNFW_TRIAL_WATCHDOG=y",
             "-DSB_CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS=30000",
             log_path=log_dir / f"automatic-{component.lower()}-build.log",
             description=f"Building experimental EASNFW-{component} update image")
    before_flash()
    for component, build, device in (
            ("SENSOR", AUTOMATIC_SENSOR_BUILD, sensor_id),
            ("CLOUD", AUTOMATIC_CLOUD_BUILD, cloud_id)):
        west("flash", "-d", build, "--no-rebuild", "--dev-id", device,
             log_path=log_dir / f"automatic-{component.lower()}-flash.log",
             description=f"Flashing experimental EASNFW-{component} update image")
