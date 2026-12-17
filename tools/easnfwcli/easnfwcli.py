"""Run verification cases and special workloads over EASNFW-SENSOR-SHELL."""

from __future__ import annotations

import argparse
import copy
import importlib
import json
import os
import re
import shlex
import struct
import subprocess
import sys
import tempfile
import time
import uuid
import wave
import zlib
from datetime import datetime
from pathlib import Path

import serial
from serial.tools import list_ports

import automatic_update_cases
import common_post
import common_prepare
import candidate
import verification_cases

CASES = tuple(f"easnfw-common-req-001-tc-{i:03d}" for i in range(1, 5))
CLOUD_CASES = tuple(f"easnfw-common-req-001-tc-{i:03d}" for i in range(5, 9))
CLOUD_KINDS = ("unsigned", "wrong-key", "bad-magic", "valid")
CONFIRMATION_CASES = tuple(f"easnfw-common-req-024-tc-{i:03d}" for i in range(1, 5))
CANDIDATE_VERSION = "1.2.3-mcubootreq001"
PROMPT = b"uart:~$ "
RESET_EVENT = b"EASNFW-CLI:EVT:BEGIN EVTNAME=EASNFW-SENSOR_Reset EASNFW-CLI:EVT:END"
RESPONSE = re.compile(
    rb"EASNFW-CLI:RSP:BEGIN CMD=(\S+) STATUS=([01])"
    rb"(?: RSPDATA=(\S+))? EASNFW-CLI:RSP:END"
)
RESET_OUTCOME = re.compile(
    rb"(?P<response>" + RESPONSE.pattern + rb")|(?P<boot>" + re.escape(RESET_EVENT) + rb")"
)
ANSI = re.compile(rb"\x1b\[[0-9;?]*[ -/]*[@-~]")
RUNS = Path(__file__).parent / "runs"
TASK_EVENT = re.compile(rb"EASNFW-CLI:EVT:BEGIN EVTNAME=task_(?:start|end) "
                        rb"EVTDATA=[a-z-]+ EASNFW-CLI:EVT:END")


class Shell:
    def __init__(self, port: serial.Serial, timeout: float = 30, transcript=None,
                 show_task_events: bool = False):
        self.port = port
        self.timeout = timeout
        self.buffer = b""
        self.transcript = transcript
        self.show_task_events = show_task_events

    def _send(self, command: str) -> None:
        if self.transcript is not None:
            self.transcript.write(f"\n>>> {command}\n".encode("ascii"))
            self.transcript.flush()
        self.port.write(command.encode("ascii") + b"\r")

    def _wait(self, pattern: re.Pattern[bytes], description: str,
              timeout: float | None = None) -> re.Match[bytes]:
        deadline = time.monotonic() + (self.timeout if timeout is None else timeout)
        while time.monotonic() < deadline:
            self.buffer = ANSI.sub(b"", self.buffer)
            if self.show_task_events:
                while event := TASK_EVENT.search(self.buffer):
                    print(event.group().decode("ascii"), flush=True)
                    self.buffer = self.buffer[:event.start()] + self.buffer[event.end():]
            match = pattern.search(self.buffer)
            if match:
                self.buffer = self.buffer[match.end():]
                return match
            data = self.port.read(min(self.port.in_waiting or 1, 256))
            if data:
                if self.transcript is not None:
                    self.transcript.write(data)
                    self.transcript.flush()
                self.buffer += data
                if len(self.buffer) > 65536:
                    self.buffer = self.buffer[-32768:]
        raise TimeoutError(f"timed out waiting for {description}")

    def sync(self) -> None:
        deadline = time.monotonic() + self.timeout
        while True:
            self._send("")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("timed out waiting for shell prompt")
            try:
                self._wait(re.compile(re.escape(PROMPT)), "shell prompt", min(1, remaining))
                return
            except TimeoutError:
                if time.monotonic() >= deadline:
                    raise

    def wait_sensor_reboot(self) -> None:
        self._wait(re.compile(re.escape(RESET_EVENT)), "sensor reset event")
        self.sync()

    def command(self, command: str, *, wait_prompt: bool = True) -> str | None:
        self._send(command)
        response = self._wait(RESPONSE, f"response to {command}")
        name, status, data = response.groups()
        if name.decode("ascii") != command.split()[0]:
            raise RuntimeError(f"unexpected shell response for {name.decode('ascii')}")
        if wait_prompt:
            self._wait(re.compile(re.escape(PROMPT)), "shell prompt")
        if status != b"0":
            raise RuntimeError(f"shell command failed: {command.split()[0]}")
        return data.decode("ascii") if data is not None else None

    def reset(self) -> None:
        for _ in range(3):
            self._send("reset sensor")
            outcome = self._wait(RESET_OUTCOME, "sensor reset response")
            if outcome.group("boot") is not None:
                print("EASNFW-SENSOR rebooted before the reset response; retrying.",
                      file=sys.stderr, flush=True)
                self.sync()
                continue
            response = RESPONSE.fullmatch(outcome.group("response"))
            if response is None or response.group(1) != b"reset":
                raise RuntimeError("unexpected shell response to reset sensor")
            if response.group(2) != b"0":
                raise RuntimeError("shell command failed: reset")
            self._wait(re.compile(re.escape(RESET_EVENT)), "sensor reset event")
            self.sync()
            return
        raise RuntimeError("sensor rebooted before every reset response")

    def version(self, target: str = "sensor") -> str:
        version = self.command(f"print_fw_ver {target}")
        if not version:
            raise RuntimeError(f"{target} version response is empty")
        return version

    def upload(self, image: bytes, target: str = "sensor") -> None:
        progress = 0
        for offset in range(0, len(image), 32):
            chunk = image[offset:offset + 32]
            sent = offset + len(chunk)
            chunk += b"\xff" * (-len(chunk) % 4)
            self.command(f"fw_img_data {target} {chunk.hex()} {offset}")
            completed = sent * 10 // len(image)
            if completed > progress:
                progress = completed
                print(f"Upload progress: {progress * 10}%.", flush=True)


def select_port(requested: str | None) -> str:
    if requested:
        return requested
    ports = [port.device for port in list_ports.comports()]
    if len(ports) != 1:
        raise RuntimeError("specify --port when zero or multiple serial ports exist")
    return ports[0]


def special_configuration(shell: Shell) -> tuple[int, int]:
    data = verification_cases.fields(shell.command("special_info"))
    rate = verification_cases.number(data, "rate")
    duration = verification_cases.number(data, "duration")
    if rate <= 0 or duration <= 0:
        raise RuntimeError("invalid special workload configuration")
    return rate, duration


def download_audio(shell: Shell, duration: int, rate: int, token: str) -> Path:
    expected_audio = duration * rate * 2
    if expected_audio > 0xFFFFFFFF - 112 or expected_audio > 0xFFFFFFFF - 36:
        raise ValueError("track is too long for the record or WAV format")
    response = verification_cases.fields(shell.command(f"special_capture {duration} {token}"))
    record_id = verification_cases.number(response, "id")
    audio = verification_cases.number(response, "audio")
    length = verification_cases.number(response, "length")
    header_size = length - audio - 12
    header_versions = {60: 2, 100: 3}
    if (verification_cases.number(response, "rate") != rate or audio != expected_audio or
            header_size not in header_versions or not 0 <= record_id <= 0xFFFFFFFF):
        raise RuntimeError("invalid captured record metadata")

    fd, temporary_name = tempfile.mkstemp(prefix=".easnfw-audio-", suffix=".tmp", dir=".")
    temporary = Path(temporary_name)
    try:
        with os.fdopen(fd, "w+b") as output:
            with wave.open(output, "wb") as wav:
                wav.setnchannels(1)
                wav.setsampwidth(2)
                wav.setframerate(rate)
                offset = 0
                header = b""
                tail = b""
                crc = 0
                written = 0
                progress = -1
                while offset < length:
                    chunk = verification_cases.fields(shell.command(f"special_read {offset}"))
                    if (verification_cases.number(chunk, "id") != record_id or
                            verification_cases.number(chunk, "offset") != offset):
                        raise RuntimeError("unexpected record chunk identity or offset")
                    try:
                        raw = bytes.fromhex(chunk["data"])
                    except (KeyError, ValueError) as exc:
                        raise RuntimeError("invalid record chunk encoding") from exc
                    if not raw or len(raw) > 256 or len(raw) > length - offset:
                        raise RuntimeError("invalid record chunk length")
                    offset += len(raw)
                    if len(header) < header_size:
                        needed = header_size - len(header)
                        header += raw[:needed]
                        raw = raw[needed:]
                        if len(header) == header_size:
                            magic, version, saved_id, saved_rate = struct.unpack_from("<4I", header)
                            saved_audio, = struct.unpack_from("<I", header, 40)
                            if (magic, version, saved_id, saved_rate, saved_audio) != (
                                    0x52534145, header_versions[header_size],
                                    record_id, rate, audio):
                                raise RuntimeError("captured record header is invalid")
                            crc = zlib.crc32(header)
                    tail += raw
                    if len(tail) > 12:
                        data, tail = tail[:-12], tail[-12:]
                        written += len(data)
                        if written > audio:
                            raise RuntimeError("record contains excess audio")
                        crc = zlib.crc32(data, crc)
                        wav.writeframesraw(data)
                    percent = offset * 10 // length
                    if percent > progress:
                        progress = percent
                        print(f"Download progress: {percent * 10}%.", flush=True)
                if len(header) != header_size or len(tail) != 12 or written != audio:
                    raise RuntimeError("record is truncated")
                magic, saved_length, saved_crc = struct.unpack("<III", tail)
                if (magic, saved_length, saved_crc) != (0x54494D43, audio, crc):
                    raise RuntimeError("record footer or CRC is invalid")
            output.flush()
            os.fsync(output.fileno())
        while True:
            result = Path(f"easnfw-audio-{uuid.uuid4().hex}.wav")
            try:
                os.link(temporary, result)
                break
            except FileExistsError:
                continue
        return result
    finally:
        temporary.unlink(missing_ok=True)


def run_special(args) -> int:
    token = uuid.uuid4().hex
    try:
        port_name = select_port(args.port)
        with serial.Serial(port_name, 115200, timeout=0.1) as port:
            shell = Shell(port, timeout=30, show_task_events=True)
            shell.sync()
            rate, configured_duration = special_configuration(shell)
            duration = args.track_len if args.special_command == "acquire-audio" else configured_duration
            shell.timeout = max(120, duration * 3 + 120)
            started = False
            try:
                if args.special_command == "acquire-audio":
                    if duration * rate * 2 > 0xFFFFFFFF - 72:
                        raise ValueError("track is too long for the record or WAV format")
                    print("Capturing audio; serial download may take several minutes.", flush=True)
                    started = True
                    result = download_audio(shell, duration, rate, token)
                    print(f"Saved audio: {result}", flush=True)
                else:
                    started = True
                    shell.command(f"special_task {args.task} {token}")
                    print(f"Task completed: {args.task}", flush=True)
            except (OSError, ValueError, RuntimeError, TimeoutError,
                    serial.SerialException, KeyboardInterrupt) as exc:
                print(f"ERROR: special operation failed: {exc or 'interrupted'}",
                      file=sys.stderr, flush=True)
                raise
            finally:
                if started:
                    shell.timeout = 30
                    try:
                        shell.sync()
                        shell.command(f"special_cleanup {token}")
                    except (OSError, RuntimeError, TimeoutError, serial.SerialException) as exc:
                        print(f"ERROR: verification record cleanup is unconfirmed: {exc}",
                              file=sys.stderr, flush=True)
                        raise RuntimeError("verification record cleanup is unconfirmed") from exc
                    except KeyboardInterrupt:
                        print("ERROR: verification record cleanup is unconfirmed: interrupted",
                              file=sys.stderr, flush=True)
                        raise
        return 0
    except KeyboardInterrupt:
        print("ERROR: interrupted", file=sys.stderr)
        return 130
    except (OSError, ValueError, RuntimeError, TimeoutError, serial.SerialException) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1


def check_confirmation(shell: Shell, case: str, original: str, candidate_version: str) -> None:
    index = CONFIRMATION_CASES.index(case)
    target = "cloud" if index >= 2 else "sensor"
    failure = index % 2 == 0
    deadline = time.monotonic() + 60
    if failure:
        while True:
            if target == "sensor":
                ready = (shell.command("sensors_status") == "ready" and
                         shell.command("cloud_readiness_status") == "start_failed")
            else:
                status = verification_cases.fields(shell.command("cloud_status"))
                ready = status.get("state") == "6" and status.get("error") == "-5"
            if ready:
                break
            if time.monotonic() >= deadline:
                raise TimeoutError(f"{target} startup failure was not observed")
            time.sleep(0.5)

    while True:
        try:
            shell.command(f"fw_img_data {target} 00000000 0")
            written = True
        except RuntimeError as exc:
            if str(exc) != "shell command failed: fw_img_data":
                raise
            written = False
        if written == (not failure):
            break
        if failure:
            raise RuntimeError("unconfirmed image allowed a secondary-slot write")
        if time.monotonic() >= deadline:
            raise TimeoutError(f"{target} image did not allow a secondary-slot write")
        time.sleep(0.5)

    if target == "cloud":
        shell.command("reset cloud")
        actual = shell.version("cloud")
    else:
        shell.reset()
        actual = shell.version()
    expected = original if failure else candidate_version
    if actual != expected:
        raise RuntimeError(f"expected version {expected} after reset, got {actual}")
    print(f"Version after confirmation check: {actual}", flush=True)


def run_case(shell: Shell, case: str, image: bytes, candidate_version: str) -> None:
    if not image:
        raise ValueError("candidate image is empty")
    if candidate_version.encode("ascii") not in image:
        raise ValueError("candidate image does not contain the expected version string")
    print("Resetting EASNFW-SENSOR before the test case.", flush=True)
    shell.reset()
    cloud = case in (*CLOUD_CASES, *CONFIRMATION_CASES[2:])
    target = "cloud" if cloud else "sensor"
    component = f"EASNFW-{target.upper()}"
    before = shell.version("cloud") if cloud else shell.version()
    print(f"Initial {component} version: {before}", flush=True)
    if before == candidate_version:
        raise RuntimeError("running and candidate image versions must differ")
    print(f"Uploading {len(image)} image bytes.", flush=True)
    if cloud:
        shell.upload(image, "cloud")
    else:
        shell.upload(image)
    print(f"Requesting a test upgrade and resetting {component}.", flush=True)
    shell.command(f"fw_upgrade {target}")
    if cloud:
        shell.command("reset cloud")
        after = shell.version("cloud")
    else:
        shell.reset()
        after = shell.version()
    expected = candidate_version if case in (CASES[3], CLOUD_CASES[3],
                                               *CONFIRMATION_CASES) else before
    print(f"{component} version after upgrade: {after}; expected: {expected}",
          flush=True)
    if after != expected:
        raise RuntimeError(f"expected version {expected}, got {after}")
    if case in CONFIRMATION_CASES:
        check_confirmation(shell, case, before, candidate_version)


def run_single(args, command, parent=None):
    if args.case in automatic_update_cases.CASES:
        return run_automatic_single(args, command, parent)
    if args.case in (*verification_cases.CASES, verification_cases.FAULT_CASE):
        return run_verification_single(args, command, parent)
    image_path = args.image or Path(__file__).parent / "build/candidates" / f"{args.case}.bin"
    cloud = args.case in (*CLOUD_CASES, *CONFIRMATION_CASES[2:])
    device_id = args.cloud_device_id if cloud else args.device_id
    report = {
        "command": shlex.join(command),
        "case": args.case,
        "result": "not_run",
        "overall_result": "in_progress",
        "error": None,
        "case_error": None,
        "post_error": None,
        "common_preparation": "not_run",
        "case_preparation": "not_run",
        "post_execution": "not_run",
        "restoration_needed": None,
        "restoration": "not_attempted",
        "version_before_restoration": None,
        "baseline_version": None,
        "version_after_restoration": None,
    }
    run_dir = None
    try:
        if parent is None:
            RUNS.mkdir(parents=True, exist_ok=True)
            parent = RUNS
        timestamp = datetime.now().strftime("%Y%m%d-%H%M%S")
        run_dir = Path(tempfile.mkdtemp(prefix=f"{timestamp}-{args.case}-", dir=parent))
        transcript = (run_dir / "easnfw-sensor.log").open("wb")
    except OSError as exc:
        print(f"ERROR: cannot create run output: {exc}", file=sys.stderr)
        report["overall_result"] = "failed"
        report["error"] = f"cannot create run output: {exc}"
        return 1, run_dir, report
    print(f"Run output: {run_dir}", flush=True)
    result = 1
    try:
        if args.timeout <= 0:
            raise ValueError("timeout must be positive")
        if (args.common_prep or not args.skip_post) and not device_id:
            option = "--cloud-device-id" if cloud else "--device-id"
            raise ValueError(f"{option} is required for common preparation or post-execution")
        if cloud and args.device_id and args.device_id == args.cloud_device_id:
            raise ValueError("EASNFW-SENSOR and EASNFW-CLOUD device IDs must differ")
        port_name = select_port(args.port)
        print(f"Using EASNFW-SENSOR-SHELL serial port {port_name}.", flush=True)
        if args.common_prep:
            report["common_preparation"] = "failed"
            print("Running common preparation.", flush=True)
            prepare_common = common_prepare.prepare_cloud if cloud else common_prepare.prepare
            prepare_common(device_id, log_dir=run_dir)
            report["common_preparation"] = "passed"
            print("Common preparation completed.", flush=True)
        else:
            print("Skipping common preparation.", flush=True)
        if not args.skip_post:
            if cloud:
                common_prepare.baseline_cloud_version()
            else:
                common_prepare.baseline_version()
        if not args.skip_case_prep:
            report["case_preparation"] = "failed"
            print(f"Running case-specific preparation: {args.case}.", flush=True)
            if args.case in CONFIRMATION_CASES:
                index = CONFIRMATION_CASES.index(args.case)
                kind = "startup-failure" if index % 2 == 0 else "valid"
                candidate.prepare(kind, image_path, args.candidate_version,
                                  args.image is not None, log_dir=run_dir,
                                  component="cloud" if cloud else "sensor")
            elif cloud:
                kind = CLOUD_KINDS[CLOUD_CASES.index(args.case)]
                candidate.prepare(kind, image_path, args.candidate_version,
                                  args.image is not None, log_dir=run_dir,
                                  component="cloud")
            else:
                module = importlib.import_module(args.case.replace("-", "_"))
                module.prepare(image_path, args.candidate_version, args.image is not None,
                               log_dir=run_dir)
            report["case_preparation"] = "passed"
            print("Case-specific preparation completed.", flush=True)
        else:
            print("Skipping case-specific preparation.", flush=True)

        def read_version():
            with serial.Serial(port_name, 115200, timeout=0.1) as port:
                shell = Shell(port, args.timeout, transcript)
                shell.sync()
                return shell.version("cloud") if cloud else shell.version()

        case_error = None
        try:
            report["result"] = "failed"
            print(f"Running {args.case} with image {image_path}.", flush=True)
            image = image_path.read_bytes()
            with serial.Serial(port_name, 115200, timeout=0.1) as port:
                shell = Shell(port, args.timeout, transcript)
                print("Synchronizing with EASNFW-SENSOR-SHELL.", flush=True)
                shell.sync()
                run_case(shell, args.case, image, args.candidate_version)
            report["result"] = "passed"
            print(f"Test case {args.case} passed.", flush=True)
        except (OSError, ValueError, RuntimeError, TimeoutError) as exc:
            case_error = exc
            report["case_error"] = str(exc)
        except KeyboardInterrupt:
            report["result"] = "interrupted"
            report["case_error"] = "interrupted"
            raise
        finally:
            if not args.skip_post:
                report["post_execution"] = "failed"
                print("Running post-execution.", flush=True)
                try:
                    post = common_post.run_cloud if cloud else common_post.run
                    post(read_version, device_id, report, log_dir=run_dir)
                    report["post_execution"] = "passed"
                    print("Post-execution completed.", flush=True)
                except (OSError, ValueError, RuntimeError, TimeoutError,
                        subprocess.CalledProcessError) as exc:
                    report["post_error"] = str(exc)
                    if case_error is not None:
                        print(f"ERROR: {case_error}", file=sys.stderr)
                    raise RuntimeError(f"post-execution failed: {exc}") from exc
            else:
                print("Skipping post-execution.", flush=True)
        if case_error is not None:
            raise case_error
        print(f"PASS {args.case}")
        report["overall_result"] = "passed"
        result = 0
    except (OSError, ValueError, RuntimeError, TimeoutError, serial.SerialException,
            subprocess.CalledProcessError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        report["overall_result"] = "failed"
        report["error"] = str(exc)
    except KeyboardInterrupt:
        print("ERROR: interrupted", file=sys.stderr)
        report["overall_result"] = "interrupted"
        report["error"] = "interrupted"
        result = 130
    finally:
        try:
            transcript.close()
        except OSError as exc:
            print(f"ERROR: cannot close serial log: {exc}", file=sys.stderr)
            report["overall_result"] = "failed"
            report["error"] = f"cannot close serial log: {exc}"
            result = 1
        try:
            (run_dir / "result.json").write_text(
                json.dumps(report, indent=2) + "\n", encoding="utf-8")
        except OSError as exc:
            print(f"ERROR: cannot save run output: {exc}", file=sys.stderr)
            report["overall_result"] = "failed"
            report["error"] = f"cannot save run output: {exc}"
            result = 1
        logs = [run_dir / name for name in ("common-build.log", "common-flash.log",
                                             "candidate-build.log", "restoration-flash.log")]
        logs = [path for path in logs if path.exists()]
        if logs:
            print("Build/flash logs:", flush=True)
            for path in logs:
                print(f"  {path}", flush=True)
    return result, run_dir, report


def run_automatic_single(args, command, parent=None):
    report = {
        "command": shlex.join(command), "case": args.case, "result": "not_run",
        "overall_result": "in_progress", "error": None, "case_error": None,
        "post_error": None, "common_preparation": "not_run",
        "case_preparation": "not_run", "post_execution": "not_run",
    }
    run_dir = None
    touched = False
    case_error = None
    try:
        parent = Path(parent) if parent is not None else RUNS
        parent.mkdir(parents=True, exist_ok=True)
        timestamp = datetime.now().strftime("%Y%m%d-%H%M%S")
        run_dir = Path(tempfile.mkdtemp(prefix=f"{timestamp}-{args.case}-", dir=parent))
        print(f"Run output: {run_dir}", flush=True)
        if args.timeout <= 0 or args.readiness_timeout <= 0:
            raise ValueError("timeouts must be positive")
        if args.common_prep or not args.skip_post:
            if not args.device_id or not args.cloud_device_id or args.device_id == args.cloud_device_id:
                raise ValueError("distinct device IDs are required for preparation or restoration")
        if not args.common_prep and not args.skip_post:
            common_prepare.baseline_version()
            common_prepare.baseline_cloud_version()
        port_name = select_port(args.port)
        with (run_dir / "easnfw-sensor.log").open("wb") as transcript:
            try:
                if args.common_prep:
                    def mark_touched():
                        nonlocal touched
                        touched = True

                    report["common_preparation"] = "failed"
                    common_prepare.prepare_automatic(args.device_id, args.cloud_device_id, run_dir,
                                                     mark_touched)
                    report["common_preparation"] = "passed"
                image_path = args.image or Path(__file__).parent / "build/candidates" / f"{args.case}.bin"
                index = automatic_update_cases.CASES.index(args.case)
                target = "sensor" if index < 4 else "cloud"
                if not args.skip_case_prep:
                    report["case_preparation"] = "failed"
                    candidate.prepare("startup-failure" if index % 4 == 2 else "valid",
                                      image_path, args.candidate_version, args.image is not None,
                                      log_dir=run_dir, component=target, automatic=True)
                    report["case_preparation"] = "passed"
                image = image_path.read_bytes()
                with serial.Serial(port_name, 115200, timeout=0.1) as port:
                    shell = Shell(port, args.timeout, transcript)
                    shell.sync()
                    touched = True
                    report["result"] = "failed"
                    automatic_update_cases.run(shell, args.case, image, args.candidate_version,
                                               args.readiness_timeout)
                    report["result"] = "passed"
            except (OSError, ValueError, RuntimeError, TimeoutError,
                    subprocess.CalledProcessError) as exc:
                case_error = exc
                report["case_error"] = str(exc)
            finally:
                if touched:
                    try:
                        with serial.Serial(port_name, 115200, timeout=0.1) as port:
                            shell = Shell(port, args.timeout, transcript)
                            shell.sync()
                            for target in ("sensor", "cloud"):
                                version = shell.version(target)
                                print(f"Running EASNFW-{target.upper()} version: {version}")
                                if version.partition("-")[2] != "official":
                                    print("WARNING: running image is likely a test image",
                                          file=sys.stderr)
                    except (OSError, ValueError, RuntimeError, TimeoutError) as exc:
                        print(f"WARNING: could not read versions after the case: {exc}",
                              file=sys.stderr)
                if touched and not args.skip_post:
                    report["post_execution"] = "failed"
                    errors = []
                    for target, flash, device in (
                            ("cloud", common_prepare.flash_cloud, args.cloud_device_id),
                            ("sensor", common_prepare.flash, args.device_id)):
                        try:
                            flash(device, log_path=run_dir / f"restore-{target}.log")
                        except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as exc:
                            errors.append(f"{target} restoration failed: {exc}")
                    if not errors:
                        try:
                            with serial.Serial(port_name, 115200, timeout=0.1) as port:
                                shell = Shell(port, args.timeout, transcript)
                                shell.sync()
                                for target, expected in (
                                        ("sensor", common_prepare.baseline_version()),
                                        ("cloud", common_prepare.baseline_cloud_version())):
                                    actual = shell.version(target)
                                    if actual != expected:
                                        raise RuntimeError(f"{target}: expected {expected}, got {actual}")
                        except (OSError, ValueError, RuntimeError, TimeoutError) as exc:
                            errors.append(f"restoration verification failed: {exc}")
                    if errors:
                        report["post_error"] = "; ".join(errors)
                        print(f"ERROR: {report['post_error']}", file=sys.stderr)
                    else:
                        report["post_execution"] = "passed"
            if case_error is not None:
                raise RuntimeError(f"case failed: {case_error}") from case_error
            if report["post_error"]:
                raise RuntimeError(report["post_error"])
            report["overall_result"] = "passed"
            print(f"PASS {args.case}", flush=True)
    except (OSError, ValueError, RuntimeError, TimeoutError, serial.SerialException,
            subprocess.CalledProcessError) as exc:
        report["overall_result"] = "failed"
        report["error"] = str(exc)
        print(f"ERROR: {exc}", file=sys.stderr)
    except KeyboardInterrupt:
        report["overall_result"] = "interrupted"
        report["error"] = "interrupted"
        print("ERROR: interrupted", file=sys.stderr)
    if run_dir is not None:
        try:
            (run_dir / "result.json").write_text(json.dumps(report, indent=2) + "\n",
                                                  encoding="utf-8")
        except OSError as exc:
            report["overall_result"] = "failed"
            report["error"] = f"cannot save run output: {exc}"
            print(f"ERROR: {report['error']}", file=sys.stderr)
    return {"passed": 0, "interrupted": 130}.get(report["overall_result"], 1), run_dir, report


def run_verification_single(args, command, parent=None):
    report = {
        "command": shlex.join(command),
        "case": args.case,
        "result": "not_run",
        "overall_result": "in_progress",
        "error": None,
        "case_error": None,
        "post_error": None,
        "common_preparation": "not_run",
        "case_preparation": "not_run",
        "post_execution": "not_run",
    }
    run_dir = None
    try:
        parent = Path(parent) if parent is not None else RUNS
        parent.mkdir(parents=True, exist_ok=True)
        timestamp = datetime.now().strftime("%Y%m%d-%H%M%S")
        run_dir = Path(tempfile.mkdtemp(prefix=f"{timestamp}-{args.case}-", dir=parent))
        with (run_dir / "easnfw-sensor.log").open("wb") as transcript:
            if args.timeout <= 0:
                raise ValueError("timeout must be positive")
            if args.common_prep:
                report["common_preparation"] = "failed"
                if not args.device_id or not args.cloud_device_id:
                    raise ValueError("both device IDs are required for common preparation")
                if args.device_id == args.cloud_device_id:
                    raise ValueError("EASNFW-SENSOR and EASNFW-CLOUD device IDs must differ")
                cloud_dir = run_dir / "cloud-preparation"
                sensor_dir = run_dir / "sensor-preparation"
                cloud_dir.mkdir()
                sensor_dir.mkdir()
                common_prepare.prepare_cloud(args.cloud_device_id, log_dir=cloud_dir)
                common_prepare.prepare(args.device_id, log_dir=sensor_dir)
                report["common_preparation"] = "passed"
            sensor_version = common_prepare.baseline_version()
            cloud_version = common_prepare.baseline_cloud_version()
            port_name = select_port(args.port)
            print(f"Run output: {run_dir}", flush=True)
            case_error = None
            post_error = None
            report["result"] = "failed"
            try:
                with serial.Serial(port_name, 115200, timeout=0.1) as port:
                    shell = Shell(port, args.timeout, transcript)
                    shell.sync()
                    shell.reset()
                    verification_cases.run(shell, args.case, sensor_version,
                                           cloud_version, args.cloud_device_id,
                                           args.readiness_timeout)
                report["result"] = "passed"
            except (OSError, ValueError, RuntimeError, TimeoutError,
                    subprocess.CalledProcessError) as exc:
                case_error = exc
                report["case_error"] = str(exc)
            finally:
                if not args.skip_post:
                    report["post_execution"] = "failed"
                    targets = (("sensor", "cloud") if args.case in verification_cases.DEBUG_DELIVERY_CASES
                               or args.case in verification_cases.FATAL_DIAGNOSTIC_CASES
                               or args.case in verification_cases.RESET_FATAL_CASES
                               or args.case in (
                                   verification_cases.FAULT_CASE,
                                   verification_cases.SENSOR_DELIVERY_CASE,
                                   verification_cases.SENSOR_POWER_ON_CASE,
                                   verification_cases.SENSOR_PERIODIC_CASE)
                               else ("cloud",) if args.case in verification_cases.CLOUD_STATUS_CASES
                               or args.case == verification_cases.CLOUD_POWER_ON_CASE
                               or args.case == verification_cases.DIAGNOSTIC_CONTEXT_CASES[1]
                               else ("sensor",) if args.case.startswith("easnfw-sensor-")
                               or args.case.endswith("-001")
                               or args.case in (verification_cases.DIAGNOSTIC_CONTEXT_CASES[0],
                                                verification_cases.DIAGNOSTIC_CONTEXT_CASES[2])
                               else ("cloud",))
                    try:
                        with serial.Serial(port_name, 115200, timeout=0.1) as port:
                            shell = Shell(port, args.timeout, transcript)
                            shell.sync()
                            versions = {}
                            for target in targets:
                                version = shell.version(target)
                                versions[target] = version
                                print(f"Running EASNFW-{target.upper()} version: {version}")
                                if version.partition("-")[2] != "official":
                                    print("WARNING: running image is likely a test image",
                                          file=sys.stderr)
                        report["version_after_case"] = versions
                        report["post_execution"] = "passed"
                    except (OSError, ValueError, RuntimeError, TimeoutError) as exc:
                        post_error = exc
                        report["post_error"] = str(exc)
            if case_error is not None:
                raise RuntimeError(f"case failed: {case_error}") from case_error
            if post_error is not None:
                raise RuntimeError(f"post-execution failed: {post_error}") from post_error
            report["overall_result"] = "passed"
            print(f"PASS {args.case}", flush=True)
    except (OSError, ValueError, RuntimeError, TimeoutError, serial.SerialException,
            subprocess.CalledProcessError) as exc:
        report["overall_result"] = "failed"
        report["error"] = str(exc)
        print(f"ERROR: {exc}", file=sys.stderr)
    except KeyboardInterrupt:
        report["overall_result"] = "interrupted"
        report["error"] = "interrupted"
        print("ERROR: interrupted", file=sys.stderr)
    if run_dir is not None:
        try:
            (run_dir / "result.json").write_text(
                json.dumps(report, indent=2) + "\n", encoding="utf-8")
        except OSError as exc:
            report["overall_result"] = "failed"
            report["error"] = f"cannot save run output: {exc}"
            print(f"ERROR: {report['error']}", file=sys.stderr)
    result = {"passed": 0, "interrupted": 130}.get(report["overall_result"], 1)
    return result, run_dir, report


def run_all(args, command):
    cases = (CLOUD_CASES if args.case == "all-cloud" else
             verification_cases.CASES if args.case == "all-requirements" else CASES)
    try:
        RUNS.mkdir(parents=True, exist_ok=True)
        timestamp = datetime.now().strftime("%Y%m%d-%H%M%S")
        suite_dir = Path(tempfile.mkdtemp(prefix=f"{timestamp}-all-", dir=RUNS))
    except OSError as exc:
        print(f"ERROR: cannot create suite output: {exc}", file=sys.stderr)
        return 1
    print(f"Suite output: {suite_dir}", flush=True)
    summary = {
        "command": shlex.join(command),
        "passed": 0,
        "failed": 0,
        "failed_cases": [],
        "not_run": len(cases),
    }
    result = 0
    try:
        for index, case in enumerate(cases):
            case_args = copy.copy(args)
            case_args.case = case
            case_args.common_prep = args.common_prep and index == 0
            status, run_dir, report = run_single(case_args, command, parent=suite_dir)
            summary["not_run"] -= 1
            if status == 0:
                summary["passed"] += 1
            else:
                summary["failed"] += 1
                summary["failed_cases"].append({
                    "case": case,
                    "output": str(run_dir) if run_dir is not None else None,
                })
                result = 130 if status == 130 else 1
                if (status == 130 or run_dir is None or
                        report["common_preparation"] == "failed" or
                        report["post_execution"] == "failed" or
                        (report["result"] == "not_run" and
                         report["case_preparation"] == "not_run")):
                    print("Stopping the suite; remaining cases will not run.", file=sys.stderr)
                    break
    except KeyboardInterrupt:
        print("ERROR: interrupted", file=sys.stderr)
        result = 130
    finally:
        try:
            (suite_dir / "result.json").write_text(
                json.dumps(summary, indent=2) + "\n", encoding="utf-8")
        except OSError as exc:
            print(f"ERROR: cannot save suite result: {exc}", file=sys.stderr)
            result = 1
    print(f"Suite results: {summary['passed']} passed, {summary['failed']} failed, "
          f"{summary['not_run']} not run.", flush=True)
    print(f"Suite summary: {suite_dir / 'result.json'}", flush=True)
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="mode", required=True)
    case_parser = subparsers.add_parser("case", help="run verification cases")
    special_parser = subparsers.add_parser("special", help="run verification utilities")
    special_parser.add_argument("--port", help="EASNFW-SENSOR shell serial port")
    special_parser.add_argument("--track-len", type=int, metavar="N",
                                help="audio duration in seconds (default: 30)")
    special_parser.add_argument("--task", choices=("acquire-sensor", "store", "acquire-store"))
    special_parser.add_argument("special_command", choices=("acquire-audio", "execute-task"))
    case_parser.add_argument("case", choices=(*CASES, *CLOUD_CASES, *CONFIRMATION_CASES,
                                        *automatic_update_cases.CASES,
                                        *verification_cases.CASES,
                                        verification_cases.FAULT_CASE,
                                        "all", "all-cloud", "all-requirements"),
                        type=str.lower)
    case_parser.add_argument("--port", help="sensor shell serial port")
    case_parser.add_argument("--image", type=Path, help="candidate image binary")
    case_parser.add_argument("--candidate-version")
    case_parser.add_argument("--timeout", type=float)
    case_parser.add_argument("--readiness-timeout", type=float, default=900,
                        help="seconds to wait for LTE and UTC readiness (default: 900)")
    case_parser.add_argument("--device-id", help="SENSOR debug probe serial number for flashing")
    case_parser.add_argument("--cloud-device-id", help="EASNFW-CLOUD debug probe serial number for flashing")
    case_parser.add_argument("--common-prep", action="store_true",
                        help="build and flash the common verification image")
    case_parser.add_argument("--skip-case-prep", action="store_true",
                        help="use an existing candidate image")
    case_parser.add_argument("--skip-post", action="store_true",
                        help="skip post-execution restoration and checks")
    args = parser.parse_args(argv)
    if args.mode == "special":
        if args.track_len is not None and args.track_len <= 0:
            special_parser.error("--track-len must be positive")
        if args.special_command == "execute-task" and args.task is None:
            special_parser.error("--task is required for execute-task")
        if args.special_command == "execute-task" and args.track_len is not None:
            special_parser.error("--track-len applies only to acquire-audio")
        if args.special_command == "acquire-audio" and args.task is not None:
            special_parser.error("--task applies only to execute-task")
        if args.track_len is None:
            args.track_len = 30
        return run_special(args)
    if args.image is not None or args.candidate_version is not None:
        if args.case in ("all", "all-cloud", "all-requirements"):
            parser.error("--image and --candidate-version cannot be used with all suites")
        if args.case in (*verification_cases.CASES, verification_cases.FAULT_CASE):
            parser.error("--image and --candidate-version apply only to image-update cases")
    if args.candidate_version is None:
        args.candidate_version = CANDIDATE_VERSION
    if args.timeout is None:
        args.timeout = (120 if args.case in (*CLOUD_CASES, *CONFIRMATION_CASES[2:],
                                             *automatic_update_cases.CASES,
                                             *verification_cases.CASES,
                                             verification_cases.FAULT_CASE,
                                             "all-cloud", "all-requirements") else 30)
    command = sys.argv if argv is None else ["easnfwcli", *argv]
    if args.case in ("all", "all-cloud", "all-requirements"):
        return run_all(args, command)
    return run_single(args, command)[0]


if __name__ == "__main__":
    sys.exit(main())
