"""Check the running firmware and restore the common verification image."""

import subprocess
import sys

import common_prepare


def run(read_version, device_id, report=None, log_dir=None):
    errors = []
    version = None
    if report is None:
        report = {}
    try:
        version = read_version()
        report["version_before_restoration"] = version
        print(f"Running EASNFW-SENSOR version: {version}")
        if version.partition("-")[2] != "official":
            print("WARNING: running image is likely a test image", file=sys.stderr)
    except (OSError, ValueError, RuntimeError, TimeoutError) as exc:
        errors.append(f"could not check running version: {exc}")

    # TODO: check and restore CLOUD as well when its verification support exists.
    try:
        expected = common_prepare.baseline_version()
        report["baseline_version"] = expected
        if version is not None:
            report["restoration_needed"] = version != expected
            if version == expected:
                report["restoration"] = "skipped"
                print("EASNFW-SENSOR version matches the retained build; skipping restoration.")
                return
        print("Restoring the retained EASNFW-SENSOR verification image.")
        report["restoration"] = "attempted"
        common_prepare.flash(device_id,
                             log_path=log_dir / "restoration-flash.log" if log_dir else None)
        report["restoration"] = "flashed"
        actual = read_version()
        report["version_after_restoration"] = actual
        if actual != expected:
            raise RuntimeError(f"expected restored version {expected}, got {actual}")
        report["restoration"] = "verified"
        print(f"Restored EASNFW-SENSOR version: {actual}")
    except (OSError, ValueError, RuntimeError, TimeoutError,
            subprocess.CalledProcessError) as exc:
        errors.append(f"could not restore verification image: {exc}")
    if errors:
        raise RuntimeError("; ".join(errors))
