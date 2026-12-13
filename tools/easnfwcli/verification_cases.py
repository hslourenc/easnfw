"""Requirement-based cases that do not install firmware images."""

import subprocess
import time


CASES = tuple(
    f"easnfw-common-req-{requirement:03d}-tc-{case:03d}"
    for requirement in range(2, 20)
    for case in range(1, 3)
)
FAULT_CASE = "ifl-faults"


def fields(data):
    if not data:
        raise RuntimeError("empty diagnostic response")
    result = {}
    for item in data.split(","):
        key, separator, value = item.partition(":")
        if not separator or not key or not value or key in result:
            raise RuntimeError(f"invalid diagnostic response: {data}")
        result[key] = value
    return result


def expect(actual, expected, description):
    if actual != expected:
        raise RuntimeError(f"{description}: expected {expected}, got {actual}")


def number(data, key):
    try:
        return int(data[key], 0)
    except (KeyError, ValueError) as exc:
        raise RuntimeError(f"invalid or missing diagnostic field {key}") from exc


def status(shell, target):
    return fields(shell.command(f"ifl_status {target}"))


def wait_status(shell, target):
    deadline = time.monotonic() + shell.timeout
    while True:
        data = status(shell, target)
        if number(data, "request") == 1 and number(data, "handshake") != 0:
            return data
        if time.monotonic() >= deadline:
            raise TimeoutError(f"{target} handshake did not finish")
        time.sleep(0.1)


def peer(shell, target):
    return fields(shell.command(f"ifl_peer {target}"))


def check_peer(data, expected_version):
    expect(number(data, "valid"), 1, "peer validity")
    expect(data.get("version"), expected_version, "peer version")
    number(data, "reset_cause")
    return number(data, "order")


def wait_peer(shell, target, previous, expected_version, reset_pin=False):
    deadline = time.monotonic() + shell.timeout
    while True:
        data = peer(shell, target)
        if number(data, "valid") == 1 and number(data, "order") > previous:
            check_peer(data, expected_version)
            if reset_pin and not number(data, "reset_cause") & 1:
                raise RuntimeError("peer reset cause does not include pin reset")
            return
        if time.monotonic() >= deadline:
            raise TimeoutError(f"{target} peer snapshot was not updated")
        time.sleep(0.1)


def reset_target(shell, target):
    if target == "sensor":
        shell.reset()
    else:
        shell.command("reset cloud")


def check_status(data, expected):
    for key, value in expected.items():
        expect(number(data, key), value, key)


def pin_reset(device_id):
    if not device_id:
        raise ValueError("--cloud-device-id is required for the cloud pin-reset case")
    subprocess.run(
        ["nrfutil", "device", "reset", "--reset-kind", "RESET_PIN",
         "--serial-number", device_id],
        check=True,
    )


def run_fault_checks(shell, cloud_version):
    for target in ("sensor", "cloud"):
        for fault in ("ack-once", "response-once", "ack-all", "response-all"):
            result = fields(shell.command(f"ifl_fault {target} {fault}"))
            attempts = number(result, "attempts")
            dropped = number(result, "dropped")
            if fault.endswith("-once"):
                if attempts < 2:
                    raise RuntimeError(f"{target} {fault} did not retry")
                expect(dropped, 1, "dropped replies")
                expected = {"ack_timeout": 0, "acked": 1, "accepted": 1,
                            "response_timeout": 0}
            else:
                if attempts < 1:
                    raise RuntimeError(f"{target} {fault} made no attempts")
                expect(dropped, attempts, "dropped replies")
                ack = fault == "ack-all"
                expected = {"ack_timeout": int(ack), "acked": int(not ack),
                            "accepted": int(not ack), "response_timeout": 1}
            check_status(result, expected)

        before = fields(shell.command(f"ifl_chunk_fault {target} status"))
        shell.command(f"ifl_chunk_fault {target} arm")
        expect(shell.version("cloud"), cloud_version, "cloud version after chunk loss")
        after = fields(shell.command(f"ifl_chunk_fault {target} status"))
        check_status(after, {"armed": 0, "dropped": 1})
        if number(after, "loss") <= number(before, "loss"):
            raise RuntimeError(f"{target} receive loss counter did not increase")
        expect(shell.version("cloud"), cloud_version, "cloud version after resynchronization")


def run(shell, case, sensor_version, cloud_version, cloud_device_id=None):
    if case == FAULT_CASE:
        run_fault_checks(shell, cloud_version)
        return
    if case not in CASES:
        raise ValueError(f"unsupported verification case: {case}")
    parts = case.split("-")
    requirement = int(parts[3])
    index = int(parts[5])
    target = "sensor" if index == 1 else "cloud"
    expected_peer = cloud_version if target == "sensor" else sensor_version

    def cloud_info():
        expect(shell.version("cloud"), cloud_version, "cloud version")

    if requirement == 2:
        if target == "sensor":
            cloud_info()
        else:
            reset_target(shell, target)
            check_status(wait_status(shell, target), {"request": 1, "tx": 0})
    elif requirement == 3:
        cloud_info()
        receiver = "cloud" if target == "sensor" else "sensor"
        previous = check_peer(peer(shell, receiver),
                              sensor_version if receiver == "cloud" else cloud_version)
        shell.command(f"ifl_async_info {target}")
        wait_peer(shell, receiver, previous,
                  sensor_version if receiver == "cloud" else cloud_version)
    elif requirement == 4:
        reset_target(shell, target)
        check_status(wait_status(shell, target), {
            "ack_timeout": 0, "acked": 1, "accepted": 1, "response_timeout": 0,
        })
    elif requirement == 5:
        cloud_info()
        previous = check_peer(peer(shell, target), expected_peer)
        if target == "sensor":
            reset_target(shell, "cloud")
            check_status(wait_status(shell, "cloud"), {
                "acked": 1, "accepted": 1, "response_timeout": 0,
            })
        else:
            cloud_info()
        wait_peer(shell, target, previous, expected_peer)
    elif requirement == 6:
        cloud_info()
        if target == "cloud":
            check_peer(peer(shell, "cloud"), sensor_version)
    elif requirement in (7, 8):
        before = fields(shell.command(f"ifl_uart_buffers {target}"))
        for _ in range(32):
            cloud_info()
        after = fields(shell.command(f"ifl_uart_buffers {target}"))
        keys = ("given",) if requirement == 7 else ("released", "reused")
        for key in keys:
            if number(before, key) == number(after, key):
                raise RuntimeError(f"{target} buffer counter {key} did not change")
    elif requirement in (9, 10, 18):
        if requirement == 18 and target == "sensor":
            wait_status(shell, target)
        event = {9: "stopped", 10: "disabled", 18: "aborted"}[requirement]
        shell.command(f"ifl_uart_event {target} {event}")
    elif requirement in (11, 19):
        if requirement == 11:
            reset_target(shell, target)
        expect(shell.command(f"error_handling_status {target}"), "ready",
               "error handling status")
    elif requirement == 12:
        reset_target(shell, target)
        check_status(status(shell, target), {"init": 1})
    elif requirement == 13:
        reset_target(shell, target)
        check_status(wait_status(shell, target), {
            "handshake": 1, "request": 1, "tx": 0, "ack_timeout": 0,
            "acked": 1, "accepted": 1, "response_timeout": 0,
        })
        check_peer(peer(shell, target), expected_peer)
    elif requirement == 14:
        cloud_info()
        if target == "sensor":
            previous = check_peer(peer(shell, "sensor"), cloud_version)
            pin_reset(cloud_device_id)
            wait_peer(shell, "sensor", previous, cloud_version, reset_pin=True)
        else:
            check_peer(peer(shell, "cloud"), sensor_version)
    elif requirement == 15:
        cloud_info()
        previous = check_peer(peer(shell, target), expected_peer)
        cloud_info()
        wait_peer(shell, target, previous, expected_peer)
    elif requirement in (16, 17):
        cloud_info()
