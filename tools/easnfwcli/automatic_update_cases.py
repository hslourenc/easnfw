"""Requirement-based simulated firmware-update cases."""

import os
import struct
import time
import zlib

from verification_cases import fields

CASES = tuple(f"easnfw-cloud-req-007-tc-{number:03d}" for number in range(1, 9))
REQUIRED_FIELDS = {
    "cloud_mock_update": ("error", "active", "token", "id", "offset"),
    "cloud_status": ("state",),
    "cloud_update_status": ("phase",),
    "cloud_update_attempt": ("id", "state"),
    "update_peer_status": ("phase", "confirmed"),
    "update_local_status": ("phase", "confirmed"),
}


def _query(shell, command):
    result = fields(shell.command(command))
    missing = [key for key in REQUIRED_FIELDS[command.split()[0]] if key not in result]
    if missing:
        raise RuntimeError(f"missing update status fields in {command.split()[0]}: {missing}")
    return result


def _producer(shell, request):
    result = _query(shell, "cloud_mock_update " + request.hex())
    if int(result["error"]) != 0:
        raise RuntimeError(f"simulated update producer failed: {result}")
    return result


def _wait(shell, command, predicate, timeout, description):
    deadline = time.monotonic() + timeout
    while True:
        result = _query(shell, command)
        if predicate(result):
            return result
        if time.monotonic() >= deadline:
            raise TimeoutError(f"{description}: {result}")
        time.sleep(1)


def run(shell, case, image, candidate_version, readiness_timeout):
    if case not in CASES:
        raise ValueError(f"unknown update case: {case}")
    if readiness_timeout <= 0 or len(image) < 132:
        raise ValueError("invalid readiness timeout or candidate image")
    if candidate_version.encode("ascii") not in image:
        raise ValueError("candidate image does not contain the expected version")

    index = CASES.index(case)
    target = "sensor" if index < 4 else "cloud"
    kind = index % 4
    target_number = 1 if target == "sensor" else 2
    image = bytearray(image)
    if kind == 1:
        header_size = struct.unpack_from("<H", image, 8)[0]
        if header_size + 100 >= len(image):
            raise ValueError("candidate image header is invalid")
        image[header_size + 100] ^= 1
    image = bytes(image)

    shell.reset()
    versions = {component: shell.version(component) for component in ("sensor", "cloud")}
    for component, version in versions.items():
        print(f"Initial EASNFW-{component.upper()} version: {version}", flush=True)
    before = versions[target]
    if before == candidate_version:
        raise RuntimeError("running and candidate image versions must differ")
    _wait(shell, "cloud_status", lambda result: result["state"] == "3",
          readiness_timeout, "LTE-M did not register")
    source = _producer(shell, b"\x00")
    worker = _query(shell, "cloud_update_status")
    attempt = _query(shell, "cloud_update_attempt")
    receiver_command = "update_peer_status" if target == "sensor" else "update_local_status"
    receiver = _query(shell, receiver_command)
    if source["active"] != "0" or worker["phase"] != "0" or attempt["state"] not in (
            "0", "3", "4"):
        raise RuntimeError(f"another update is active: {source}, {worker}, {attempt}")
    if receiver["phase"] != "0" or receiver["confirmed"] != "1":
        raise RuntimeError(f"update receiver is not idle and confirmed: {receiver}")

    token = bytes.fromhex(source["token"])
    candidate_id = os.urandom(16)
    version = struct.unpack_from("<BBHI", image, 20)
    offer = (b"\x01" + token + candidate_id + bytes([target_number]) +
             struct.pack("<BBHI", *version) + struct.pack("<II", len(image), zlib.crc32(image)))
    _producer(shell, offer)
    print(f"Streaming {len(image)} bytes to EASNFW-{target.upper()}.", flush=True)
    next_report = 10
    for offset in range(0, len(image), 64):
        block = image[offset:offset + 64]
        _producer(shell, b"\x02" + token + candidate_id + struct.pack("<I", offset) + block)
        if kind != 3 and offset + len(block) == len(image):
            break
        deadline = time.monotonic() + 120
        while True:
            source = _producer(shell, b"\x00")
            if source["token"] != token.hex() or source["id"] != candidate_id.hex():
                raise RuntimeError(f"simulated source identity changed: {source}")
            if int(source["offset"]) == offset + len(block):
                break
            if time.monotonic() >= deadline:
                raise TimeoutError(f"update block not consumed: {source}")
            time.sleep(0.1)
        if kind == 3:
            _wait(shell, "cloud_update_attempt",
                  lambda value: value["state"] == "5" and value["id"] == candidate_id.hex(),
                  120, "transfer identity was not persisted")
            shell.command("reset cloud")
            break
        percent = 100 * (offset + len(block)) // len(image)
        if percent >= next_report:
            print(f"Update streamed: {percent}%.", flush=True)
            next_report += 10

    expected_state = "3" if kind == 0 else "4"
    deadline = time.monotonic() + 300
    last_observation = "no response"
    while True:
        try:
            attempt = _query(shell, "cloud_update_attempt")
            last_observation = str(attempt)
            if attempt["id"] == candidate_id.hex() and attempt["state"] == expected_state:
                break
        except (RuntimeError, TimeoutError) as exc:
            last_observation = str(exc)
            print(f"Waiting for update status after reboot: {exc}", flush=True)
            shell.sync()
        if time.monotonic() >= deadline:
            raise TimeoutError(f"update did not resolve: {last_observation}")
        time.sleep(2)

    expected_version = candidate_version if kind == 0 else before
    actual = shell.version(target)
    receiver = _query(shell, receiver_command)
    if actual != expected_version or receiver["confirmed"] != "1":
        raise RuntimeError(f"unexpected update outcome: version={actual}, receiver={receiver}")
    if kind == 3 and receiver["phase"] != "0":
        raise RuntimeError(f"interrupted receiver is not idle: {receiver}")
    _wait(shell, "cloud_update_status", lambda value: value["phase"] == "0",
          120, "update worker did not become idle")
    source = _producer(shell, b"\x00")
    if source["active"] == "1":
        if source["id"] != candidate_id.hex():
            raise RuntimeError(f"simulated source belongs to a different candidate: {source}")
        source = _producer(shell, b"\x03" + bytes.fromhex(source["token"]) + candidate_id)
        if source["active"] != "0":
            raise RuntimeError(f"simulated candidate was not cleared: {source}")
    print(f"EASNFW-{target.upper()} update outcome: {actual}, attempt {expected_state}.",
          flush=True)
