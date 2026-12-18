#!/usr/bin/env python3
"""Build EASNFW with an installed nRF Connect SDK toolchain (Linux/macOS)."""

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


REPO = Path(__file__).resolve().parents[2]
BOARDS = {
    "easnfw-sensor": "nrf5340_audio_dk/nrf5340/cpuapp",
    "easnfw-cloud": "nrf9151dk/nrf9151/ns",
}
FRAGMENTS = {
    "development": None,
    "production": "prod.conf",
    "debug": "dbg.conf",
    "verification": "verif.conf",
    "natural": "natural.conf",
}
SDK_SHELL = """
source "$1/zephyr/zephyr-env.sh" || exit $?
shift
exec west "$@"
"""


def resolved_path(value):
    """Expand user paths relative to the invocation directory."""
    return Path(value).expanduser().resolve()


def sdk_version(sdk):
    """Read the SDK release, independently of its installation directory name."""
    for relative in ("nrf/VERSION", "zephyr/zephyr-env.sh", ".west/config"):
        if not (sdk / relative).is_file():
            raise ValueError(f"Not an initialized NCS installation: missing {sdk / relative}")
    values = {}
    for line in (sdk / "nrf/VERSION").read_text(encoding="utf-8").splitlines():
        if "=" in line:
            name, value = line.split("=", 1)
            values[name.strip()] = value.strip()
    numbers = [values.get(name, "") for name in ("VERSION_MAJOR", "VERSION_MINOR", "PATCHLEVEL")]
    suffix = values.get("EXTRAVERSION", "")
    if not all(re.fullmatch(r"\d+", number) for number in numbers):
        raise ValueError(f"Invalid SDK version metadata: {sdk / 'nrf/VERSION'}")
    if suffix and not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", suffix):
        raise ValueError(f"Unsupported SDK prerelease suffix: {suffix!r}")
    return "v" + ".".join(numbers) + (f"-{suffix}" if suffix else "")


def contains(parent, child):
    """Return whether child is parent itself or below it."""
    return parent == child or parent in child.parents


def validate_output(output, component, sdk, key):
    """Refuse pristine cleanup of sources, protected inputs or unrelated data."""
    if any(character.isspace() for character in str(output)):
        raise ValueError(f"NCS build output paths cannot contain whitespace: {output}")
    protected = [REPO, sdk, *(REPO / "fw" / name / "app" for name in BOARDS)]
    if key:
        protected.append(key)
    if any(contains(output, path) for path in protected):
        raise ValueError(f"Output directory contains protected inputs: {output}")
    if contains(sdk, output) or contains(REPO / ".git", output):
        raise ValueError(f"Output directory is inside SDK or Git metadata: {output}")
    sources = [REPO / "fw" / name / "app" for name in BOARDS]
    sources.extend(REPO / directory for directory in
                   ("fw/shared", "tools", "docs", "tests", "env-cfg", "agents"))
    if any(contains(source, output) for source in sources):
        raise ValueError(f"Output directory is inside project sources: {output}")
    if not output.exists():
        return
    if not output.is_dir():
        raise ValueError(f"Output is not a directory: {output}")
    if not any(output.iterdir()):
        return
    cache = output / "CMakeCache.txt"
    if cache.is_file():
        match = re.search(r"^APP_DIR:PATH=(.+)$", cache.read_text(encoding="utf-8"), re.MULTILINE)
        if match and resolved_path(match.group(1)) == REPO / "fw" / component / "app":
            return
    raise ValueError(f"Refusing to pristine an unrelated nonempty directory: {output}")


def parser():
    """Define the supported build interface."""
    result = argparse.ArgumentParser(description=__doc__)
    result.add_argument("--ncs-path", required=True, type=resolved_path,
                        help="initialized NCS installation (e.g. ~/ncs/v3.4.2)")
    result.add_argument("--component", choices=(*BOARDS, "both"), default="both")
    result.add_argument("--build-type", choices=FRAGMENTS, default="development")
    result.add_argument("--signing-key", type=resolved_path,
                        help="ECDSA-P256 PEM key for application signing and MCUboot")
    result.add_argument("--static-analysis", action="store_true",
                        help="enable GCC analysis for project-owned application/shared C sources")
    for name in ("sensor", "cloud"):
        result.add_argument(f"--out-dir-{name}", type=resolved_path,
                            help=f"override the EASNFW-{name.upper()} build directory")
    return result


def build_commands(args):
    """Validate all inputs and prepare commands before any pristine build runs."""
    version = sdk_version(args.ncs_path)
    nrfutil = shutil.which("nrfutil")
    if not nrfutil:
        raise ValueError("nrfutil is missing from PATH; install it with the sdk-manager command")
    if not shutil.which("bash"):
        raise ValueError("bash is required (Linux/macOS)")
    if args.signing_key:
        if not args.signing_key.is_file():
            raise ValueError(f"Signing key does not exist: {args.signing_key}")
        if any(character in str(args.signing_key) for character in ('"', ";", "\n", "\r")):
            raise ValueError("Signing-key paths cannot contain quotes, semicolons or newlines")
    components = tuple(BOARDS) if args.component == "both" else (args.component,)
    outputs = {}
    for component in BOARDS:
        override = getattr(args, f"out_dir_{component.removeprefix('easnfw-')}")
        if component not in components:
            if override is not None:
                raise ValueError(f"Output override supplied for unselected component: {component}")
            continue
        output = override or REPO / "fw" / component / f"build_{args.build_type}"
        validate_output(output, component, args.ncs_path, args.signing_key)
        outputs[component] = output
    if len(outputs) == 2:
        sensor, cloud = outputs.values()
        if contains(sensor, cloud) or contains(cloud, sensor):
            raise ValueError("Component output directories must not overlap")
    commands = []
    for component, output in outputs.items():
        app = REPO / "fw" / component / "app"
        fragment = FRAGMENTS[args.build_type]
        if not (app / "CMakeLists.txt").is_file() or (fragment and not (app / fragment).is_file()):
            raise ValueError(f"Application or selected image fragment is missing: {app}")
        command = [
            nrfutil, "sdk-manager", "toolchain", "launch", "--ncs-version", version,
            "--chdir", str(args.ncs_path), "--",
            "bash", "--noprofile", "--norc", "-c", SDK_SHELL, "easnfw-build",
            str(args.ncs_path),
            "build", "--sysbuild", "--pristine=always", "-b", BOARDS[component],
            str(app), "-d", str(output),
        ]
        options = []
        if fragment:
            options.append(f"-DEXTRA_CONF_FILE={fragment}")
        if component == "easnfw-sensor" and args.build_type in ("verification", "natural"):
            overlay = app / "console-flow-control.overlay"
            if not overlay.is_file():
                raise ValueError(f"Console flow-control overlay is missing: {overlay}")
            options.extend((f"-Dapp_EXTRA_DTC_OVERLAY_FILE={overlay}",
                            f"-Dmcuboot_EXTRA_DTC_OVERLAY_FILE={overlay}"))
        if args.signing_key:
            options.append(f'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="{args.signing_key}"')
        if args.static_analysis:
            options.append("-Dapp_EASNFW_GCC_ANALYSIS=ON")
        if options:
            command.extend(["--", *options])
        commands.append((component, output, command))
    return commands


def main(argv=None):
    """Build selected components, preserving tool failures and interruption."""
    arguments = parser()
    args = arguments.parse_args(argv)
    try:
        commands = build_commands(args)
    except (OSError, ValueError) as error:
        arguments.error(str(error))
    environment = os.environ.copy()
    environment.pop("ZEPHYR_SCA_VARIANT", None)
    environment.pop("app_ZEPHYR_SCA_VARIANT", None)
    environment.pop("EASNFW_GCC_ANALYSIS", None)
    environment.pop("app_EASNFW_GCC_ANALYSIS", None)
    try:
        for component, output, command in commands:
            mode = "GCC analysis" if args.static_analysis else "normal"
            print(f"Building {component}: {args.build_type}, {mode}, pristine -> {output}",
                  flush=True)
            subprocess.run(command, env=environment, check=True)
            print(f"Built {component} successfully: {output}", flush=True)
    except subprocess.CalledProcessError as error:
        print(f"Build failed (exit {error.returncode}).", file=sys.stderr)
        return error.returncode if error.returncode > 0 else 1
    except OSError as error:
        print(f"Cannot launch build: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("Build interrupted.", file=sys.stderr)
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
