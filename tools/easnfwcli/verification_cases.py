"""Requirement-based cases that do not install firmware images."""

import subprocess
import time


COMMON_CASES = tuple(
    f"easnfw-common-req-{requirement:03d}-tc-{case:03d}"
    for requirement in range(2, 22)
    for case in range(1, 3)
)
CLOUD_STATUS_CASES = (
    "easnfw-cloud-req-002-tc-001",
    "easnfw-cloud-req-002-tc-002",
)
CLOUD_POWER_ON_CASE = "easnfw-cloud-req-005-tc-001"
DEBUG_DELIVERY_CASES = (
    "easnfw-cloud-req-006-tc-001",
    "easnfw-cloud-req-006-tc-002",
)
DIAGNOSTIC_CONTEXT_CASES = (
    "easnfw-common-req-021-tc-003",
    "easnfw-common-req-022-tc-001",
    "easnfw-common-req-022-tc-002",
)
SENSOR_STORAGE_CASE = "easnfw-sensor-req-002-tc-001"
SENSOR_SENSORS_CASE = "easnfw-sensor-req-003-tc-001"
SENSOR_ENVIRONMENT_CASE = "easnfw-sensor-req-004-tc-001"
SENSOR_AUDIO_CASE = "easnfw-sensor-req-005-tc-001"
SENSOR_RECORD_CASE = "easnfw-sensor-req-006-tc-001"
SENSOR_CAPTURE_CASE = "easnfw-sensor-req-007-tc-001"
SENSOR_FULL_CAPTURE_CASE = "easnfw-sensor-req-007-tc-002"
SENSOR_CLOUD_READINESS_CASE = "easnfw-sensor-req-008-tc-001"
SENSOR_PEER_STOP_CASE = "easnfw-sensor-req-009-tc-001"
SENSOR_DELIVERY_CASE = "easnfw-sensor-req-010-tc-001"
SENSOR_POWER_ON_CASE = "easnfw-sensor-req-011-tc-001"
SENSOR_PERIODIC_CASE = "easnfw-sensor-req-012-tc-001"
FATAL_DIAGNOSTIC_CASES = (
    "easnfw-common-req-021-tc-004",
    "easnfw-common-req-021-tc-005",
)
RESET_FATAL_CASES = (
    "easnfw-common-req-021-tc-006",
    "easnfw-common-req-021-tc-007",
)
SENSOR_STARTUP_CASES = {
    SENSOR_STORAGE_CASE: ("mass_storage_status", "mass storage"),
    SENSOR_SENSORS_CASE: ("sensors_status", "sensors"),
}
CASES = (COMMON_CASES + CLOUD_STATUS_CASES + (CLOUD_POWER_ON_CASE,) + DEBUG_DELIVERY_CASES +
         DIAGNOSTIC_CONTEXT_CASES + FATAL_DIAGNOSTIC_CASES + RESET_FATAL_CASES +
         tuple(SENSOR_STARTUP_CASES) +
         (SENSOR_ENVIRONMENT_CASE, SENSOR_AUDIO_CASE, SENSOR_RECORD_CASE, SENSOR_CAPTURE_CASE,
          SENSOR_FULL_CAPTURE_CASE, SENSOR_CLOUD_READINESS_CASE, SENSOR_PEER_STOP_CASE,
          SENSOR_DELIVERY_CASE, SENSOR_POWER_ON_CASE, SENSOR_PERIODIC_CASE))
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


def reset_fatal_token(data):
    token = data.get("boot", "")
    if len(token) != 32 or any(c not in "0123456789abcdef" for c in token):
        raise RuntimeError("invalid reset-fatal boot token")
    return token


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


def wait_local_ifl(shell):
    deadline = time.monotonic() + shell.timeout
    while True:
        state = number(status(shell, "sensor"), "init")
        if state == 1:
            return
        if state != 0:
            raise RuntimeError(f"EASNFW-SENSOR IFL initialization failed: {state}")
        if time.monotonic() >= deadline:
            raise TimeoutError("EASNFW-SENSOR IFL initialization did not finish")
        time.sleep(0.1)


def wait_ready(shell, command, description):
    deadline = time.monotonic() + shell.timeout
    while True:
        result = shell.command(command)
        if result != "pending":
            expect(result, "ready", f"{description} status")
            return
        if time.monotonic() >= deadline:
            raise TimeoutError(f"{description} initialization did not finish")
        time.sleep(0.1)


def wait_sensor_cloud_ready(shell, readiness_timeout):
    if readiness_timeout <= 0:
        raise ValueError("readiness timeout must be positive")
    wait_ready(shell, "mass_storage_status", "mass storage")
    wait_ready(shell, "sensors_status", "sensors")
    deadline = time.monotonic() + readiness_timeout
    while True:
        result = shell.command("cloud_readiness_status")
        if result == "ready":
            return
        if result not in ("waiting", "not_started"):
            raise RuntimeError(f"invalid cloud readiness state: {result}")
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError(f"sensor cloud readiness not reached: {result}")
        time.sleep(min(5, remaining))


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


def run(shell, case, sensor_version, cloud_version, cloud_device_id=None,
        readiness_timeout=900):
    if case == FAULT_CASE:
        run_fault_checks(shell, cloud_version)
        return
    if case not in CASES:
        raise ValueError(f"unsupported verification case: {case}")
    if case in RESET_FATAL_CASES:
        target = "sensor" if case == RESET_FATAL_CASES[0] else "cloud"
        wait_local_ifl(shell)
        before = fields(shell.command(f"fatal_reset_test {target} status"))
        check_status(before, {"phase": 0, "count": 0, "value": 0})
        token = reset_fatal_token(before)
        accepted = False
        try:
            try:
                injection = shell.command(f"fatal_reset_test {target} inject")
            except (OSError, RuntimeError, TimeoutError) as exc:
                raise RuntimeError(
                    f"{target} reset-fatal injection outcome is unknown; inspect its "
                    "test status before retrying or clearing it"
                ) from exc
            expect(injection, "queued", "reset-fatal injection")
            accepted = True
            if target == "sensor":
                shell.wait_sensor_reboot()
            deadline = time.monotonic() + shell.timeout
            while True:
                try:
                    result = fields(shell.command(f"fatal_reset_test {target} status"))
                except RuntimeError as exc:
                    if target != "cloud" or str(exc) != "shell command failed: fatal_reset_test":
                        raise
                    result = None
                if result and reset_fatal_token(result) != token:
                    check_status(result, {"phase": 1, "count": 1, "value": 18})
                    break
                if result and number(result, "phase") == 3:
                    raise RuntimeError(f"reset-fatal injection failed: {result}")
                if time.monotonic() >= deadline:
                    raise TimeoutError(f"{target} recovery reset was not observed")
                time.sleep(0.5)
        finally:
            if accepted:
                try:
                    expect(shell.command(f"fatal_reset_test {target} clear"), "cleared",
                           "isolated reset history cleanup")
                finally:
                    if target == "cloud":
                        shell.reset()
        return
    if case in FATAL_DIAGNOSTIC_CASES:
        target = "sensor" if case == FATAL_DIAGNOSTIC_CASES[0] else "cloud"
        component = 1 if target == "sensor" else 2
        wait_sensor_cloud_ready(shell, readiness_timeout)
        expect(shell.command("acquisition_status"), "ready", "initial acquisition state")
        try:
            expect(shell.command(f"fatal_test {target} inject"), "queued", "fatal injection")
            deadline = time.monotonic() + readiness_timeout
            while True:
                observation = shell.command(f"fatal_test {target} status")
                if observation not in ("none", "pending"):
                    data = fields(observation)
                    check_status(data, {"component": component, "error": 20})
                    if target == "sensor":
                        expect(number(data, "stopped"), 1, "snapshot acquisition stop")
                    break
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError("fatal diagnostic was not stored")
                time.sleep(min(1, remaining))
            expect(shell.command("acquisition_status"), "stopped", "fatal acquisition stop")
            while True:
                data = fields(shell.command("fatal_delivery_status"))
                if number(data, "match") == 1:
                    check_status(data, {"peer": 1, "persist_error": 0, "peer_error": 0})
                    break
                if number(data, "match") != 0:
                    raise RuntimeError(f"invalid fatal delivery status: {data}")
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError("fatal debug payload was not acknowledged")
                time.sleep(min(5, remaining))
        finally:
            try:
                reset_target(shell, target)
                expect(shell.command(f"fatal_test {target} clear"), "cleared",
                       "verification diagnostic cleanup")
            finally:
                if target == "cloud":
                    shell.reset()
        return
    if case in SENSOR_STARTUP_CASES:
        command, description = SENSOR_STARTUP_CASES[case]
        wait_ready(shell, command, description)
        return
    if case == SENSOR_ENVIRONMENT_CASE:
        wait_ready(shell, "sensors_status", "sensors")
        data = fields(shell.command("environment_sample"))
        temperature = number(data, "temperature_mc")
        pressure = number(data, "pressure_pa")
        humidity = number(data, "humidity_mpct")
        gas = number(data, "gas_ohms")
        if not (-100000 <= temperature <= 150000 and pressure > 0 and
                0 <= humidity <= 100000 and gas > 0):
            raise RuntimeError(f"environmental sample outside expected range: {data}")
        return
    if case == SENSOR_AUDIO_CASE:
        wait_ready(shell, "sensors_status", "sensors")
        data = fields(shell.command("audio_sample"))
        count = number(data, "samples")
        expected = number(data, "expected")
        peak = number(data, "peak")
        if count <= 0 or count != expected or not 1 <= peak <= 32768:
            raise RuntimeError(f"invalid or silent microphone block: {data}")
        return
    if case == SENSOR_RECORD_CASE:
        wait_ready(shell, "mass_storage_status", "mass storage")
        expect(shell.command("record_storage_test"), "verified", "record storage test")
        return
    if case in DEBUG_DELIVERY_CASES:
        if readiness_timeout <= 0:
            raise ValueError("readiness timeout must be positive")
        wait_local_ifl(shell)
        wait_ready(shell, "mass_storage_status", "mass storage")
        wait_ready(shell, "sensors_status", "sensors")
        source = "sensor" if case == DEBUG_DELIVERY_CASES[0] else "cloud"
        expect(shell.command(f"debug_delivery_test {source}"), "queued", "debug event")
        deadline = time.monotonic() + readiness_timeout
        time.sleep(min(2, readiness_timeout))
        while True:
            data = fields(shell.command("debug_delivery_status"))
            match = number(data, "match")
            if match == 1:
                check_status(data, {"source": 1 if source == "sensor" else 2,
                                    "peer": 1, "payload": 1, "peer_error": 0})
                return
            if match != 0:
                raise RuntimeError(f"invalid debug delivery status: {data}")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("simulated debug payload not acknowledged")
            time.sleep(min(5, remaining))
    if case in (CLOUD_POWER_ON_CASE, SENSOR_POWER_ON_CASE):
        if readiness_timeout <= 0:
            raise ValueError("readiness timeout must be positive")
        if case == CLOUD_POWER_ON_CASE:
            wait_local_ifl(shell)
        command = "cloud_power_on_status" if case == CLOUD_POWER_ON_CASE else "sensor_power_on_status"
        deadline = time.monotonic() + readiness_timeout
        while True:
            data = fields(shell.command(command))
            state = number(data, "state")
            if state == 2:
                return
            if state not in (0, 1):
                raise RuntimeError(f"invalid power-on state: {data}")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"power-on payload not acknowledged: {data}")
            time.sleep(min(5, remaining))
    if case == SENSOR_DELIVERY_CASE:
        if readiness_timeout <= 0:
            raise ValueError("readiness timeout must be positive")
        wait_ready(shell, "mass_storage_status", "mass storage")
        deadline = time.monotonic() + readiness_timeout
        while True:
            data = fields(shell.command("cloud_status"))
            state = number(data, "state")
            if not 0 <= state <= 6:
                raise RuntimeError(f"invalid cloud connectivity status: {data}")
            if state == 3:
                break
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"cloud not registered: {data}")
            time.sleep(min(5, remaining))
        expect(shell.command("record_delivery_test"), "verified", "record delivery test")
        return
    if case in ("easnfw-common-req-021-tc-001", "easnfw-common-req-021-tc-002"):
        target = "sensor" if case.endswith("-001") else "cloud"
        expect(shell.command(f"reset_policy_test {target}"), "verified", "reset policy test")
        return
    if case in DIAGNOSTIC_CONTEXT_CASES:
        target = ("sensor" if case == DIAGNOSTIC_CONTEXT_CASES[0] else
                  "cloud" if case == DIAGNOSTIC_CONTEXT_CASES[1] else "peer-sensor")
        if target != "cloud":
            wait_ready(shell, "mass_storage_status", "mass storage")
            wait_ready(shell, "sensors_status", "sensors")
        else:
            wait_local_ifl(shell)
        data = fields(shell.command(f"diagnostic_context {target}"))
        if target != "cloud":
            check_status(data, {"component": 1, "storage": 1, "sensors": 1, "stopped": 0})
            if number(data, "cloud_readiness") not in (0, 1, 2):
                raise RuntimeError(f"invalid cloud readiness: {data}")
        else:
            expect(number(data, "component"), 2, "diagnostic component")
            if number(data, "state") not in range(7) or number(data, "utc_valid") not in (0, 1):
                raise RuntimeError(f"invalid connectivity status: {data}")
            number(data, "error")
            expect(number(data, "status_error"), 0, "connectivity status error")
        return
    if case == SENSOR_PEER_STOP_CASE:
        wait_ready(shell, "mass_storage_status", "mass storage")
        wait_ready(shell, "sensors_status", "sensors")
        expect(shell.command("acquisition_status"), "ready", "initial acquisition state")
        try:
            expect(shell.command("peer_stop_test"), "verified", "peer stop request")
            expect(shell.command("acquisition_status"), "stopped", "acquisition stop latch")
            try:
                shell.command("record_capture_test")
            except RuntimeError as exc:
                if str(exc) != "shell command failed: record_capture_test":
                    raise
            else:
                raise RuntimeError("capture succeeded after peer stop")
        finally:
            shell.reset()
        wait_ready(shell, "mass_storage_status", "mass storage")
        wait_ready(shell, "sensors_status", "sensors")
        expect(shell.command("acquisition_status"), "ready", "acquisition state after reset")
        return
    if case in (SENSOR_CAPTURE_CASE, SENSOR_FULL_CAPTURE_CASE):
        wait_ready(shell, "mass_storage_status", "mass storage")
        wait_ready(shell, "sensors_status", "sensors")
        full = case == SENSOR_FULL_CAPTURE_CASE
        data = fields(shell.command("record_capture_test full" if full else "record_capture_test"))
        rate = number(data, "rate")
        duration = number(data, "duration")
        if (rate <= 0 or duration <= 0 or (not full and duration != 1) or
                number(data, "samples") != rate * duration):
            raise RuntimeError(f"invalid capture: {data}")
        return
    if case in (SENSOR_CLOUD_READINESS_CASE, SENSOR_PERIODIC_CASE):
        wait_sensor_cloud_ready(shell, readiness_timeout)
        if case == SENSOR_PERIODIC_CASE:
            data = fields(shell.command("periodic_capture_test"))
            rate, duration = number(data, "rate"), number(data, "duration")
            if (rate <= 0 or duration <= 0 or number(data, "utc_ms") <= 0 or
                    number(data, "samples") != rate * duration or
                    not 0 <= number(data, "source") <= 3 or
                    number(data, "algorithm") <= 0):
                raise RuntimeError(f"invalid periodic capture: {data}")
        return
    if case in CLOUD_STATUS_CASES:
        if readiness_timeout <= 0:
            raise ValueError("readiness timeout must be positive")
        deadline = time.monotonic() + readiness_timeout
        while True:
            data = fields(shell.command("cloud_status"))
            state = number(data, "state")
            error = number(data, "error")
            utc_valid = number(data, "utc_valid")
            utc_ms = number(data, "utc_ms")
            if not 0 <= state <= 6 or error > 0 or utc_valid not in (0, 1):
                raise RuntimeError("invalid cloud connectivity status")
            if utc_ms < 0 or (utc_valid == 0 and utc_ms != 0):
                raise RuntimeError("invalid cloud UTC status")
            if case == CLOUD_STATUS_CASES[0] or (state == 3 and utc_valid and utc_ms > 0):
                return
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"cloud LTE/UTC not ready: {data}")
            time.sleep(min(5, remaining))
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
    elif requirement == 20:
        reset_target(shell, target)
        expect(shell.command(f"nvs_status {target}"), "ready", "NVS status")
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
