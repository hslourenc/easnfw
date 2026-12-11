"""Check the running firmware and restore the common verification image."""

import subprocess
import sys

import common_prepare


def run(read_version, device_id, report=None, log_dir=None):
    return _run(read_version, device_id, common_prepare.baseline_version,
                common_prepare.flash, "EASNFW-SENSOR", report, log_dir)


def run_cloud(read_version, device_id, report=None, log_dir=None):
    return _run(read_version, device_id, common_prepare.baseline_cloud_version,
                common_prepare.flash_cloud, "EASNFW-CLOUD", report, log_dir)


def _run(read_version, device_id, baseline_version, flash, component, report, log_dir):
    errors = []
    version = None
    if report is None:
        report = {}
    try:
        version = read_version()
        report["version_before_restoration"] = version
        print(f"Running {component} version: {version}")
        if version.partition("-")[2] != "official":
            print("WARNING: running image is likely a test image", file=sys.stderr)
    except (OSError, ValueError, RuntimeError, TimeoutError) as exc:
        errors.append(f"could not check running version: {exc}")

    try:
        expected = baseline_version()
        report["baseline_version"] = expected
        if version is not None:
            report["restoration_needed"] = version != expected
            if version == expected:
                report["restoration"] = "skipped"
                print(f"{component} version matches the retained build; skipping restoration.")
                return
        print(f"Restoring the retained {component} verification image.")
        report["restoration"] = "attempted"
        flash(device_id, log_path=log_dir / "restoration-flash.log" if log_dir else None)
        report["restoration"] = "flashed"
        actual = read_version()
        report["version_after_restoration"] = actual
        if actual != expected:
            raise RuntimeError(f"expected restored version {expected}, got {actual}")
        report["restoration"] = "verified"
        print(f"Restored {component} version: {actual}")
    except (OSError, ValueError, RuntimeError, TimeoutError,
            subprocess.CalledProcessError) as exc:
        errors.append(f"could not restore verification image: {exc}")
    if errors:
        raise RuntimeError("; ".join(errors))
