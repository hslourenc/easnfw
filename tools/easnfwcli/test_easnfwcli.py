import unittest
import importlib
import io
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from unittest.mock import MagicMock, patch

import candidate
import common_post
import common_prepare
import easnfwcli
import verification_cases


class FakeShell:
    def __init__(self, versions):
        self.versions = iter(versions)
        self.calls = []

    def reset(self):
        self.calls.append("reset")

    def version(self):
        self.calls.append("version")
        return next(self.versions)

    def upload(self, image):
        self.calls.append(("upload", image))

    def command(self, command):
        self.calls.append(command)


class TestCases(unittest.TestCase):
    def test_cloud_cases_use_remote_commands_and_expected_version(self):
        image = b"image 1.2.3-mcubootreq001"
        for index, case in enumerate(easnfwcli.CLOUD_CASES):
            with self.subTest(case=case):
                shell = MagicMock()
                after = easnfwcli.CANDIDATE_VERSION if index == 3 else "0.1.0-official"
                shell.version.side_effect = ["0.1.0-official", after]
                easnfwcli.run_case(shell, case, image, easnfwcli.CANDIDATE_VERSION)
                self.assertEqual(shell.mock_calls, [
                    unittest.mock.call.reset(),
                    unittest.mock.call.version("cloud"),
                    unittest.mock.call.upload(image, "cloud"),
                    unittest.mock.call.command("fw_upgrade cloud"),
                    unittest.mock.call.command("reset cloud"),
                    unittest.mock.call.version("cloud"),
                ])

    def test_cloud_valid_case_rejects_unchanged_version(self):
        shell = MagicMock()
        shell.version.return_value = "0.1.0-official"
        with self.assertRaisesRegex(RuntimeError, "expected version"):
            easnfwcli.run_case(shell, easnfwcli.CLOUD_CASES[3],
                              b"image 1.2.3-mcubootreq001", easnfwcli.CANDIDATE_VERSION)

    def test_rejected_images_preserve_original_version(self):
        image = b"image 1.2.3-mcubootreq001"
        for case in easnfwcli.CASES[:3]:
            with self.subTest(case=case):
                shell = FakeShell(["0.1.0-official", "0.1.0-official"])
                easnfwcli.run_case(shell, case, image, easnfwcli.CANDIDATE_VERSION)
                self.assertEqual(shell.calls, [
                    "reset", "version", ("upload", image), "fw_upgrade sensor",
                    "reset", "version",
                ])

    def test_valid_image_must_boot_candidate(self):
        image = b"image 1.2.3-mcubootreq001"
        shell = FakeShell(["0.1.0-official", easnfwcli.CANDIDATE_VERSION])
        easnfwcli.run_case(shell, easnfwcli.CASES[3], image, easnfwcli.CANDIDATE_VERSION)
        shell = FakeShell(["0.1.0-official", "0.1.0-official"])
        with self.assertRaisesRegex(RuntimeError, "expected version"):
            easnfwcli.run_case(shell, easnfwcli.CASES[3], image, easnfwcli.CANDIDATE_VERSION)

    def test_same_version_and_wrong_candidate_are_rejected(self):
        image = b"image 1.2.3-mcubootreq001"
        shell = FakeShell([easnfwcli.CANDIDATE_VERSION])
        with self.assertRaisesRegex(RuntimeError, "must differ"):
            easnfwcli.run_case(shell, easnfwcli.CASES[0], image, easnfwcli.CANDIDATE_VERSION)
        with self.assertRaisesRegex(ValueError, "expected version"):
            easnfwcli.run_case(FakeShell([]), easnfwcli.CASES[0], b"wrong", easnfwcli.CANDIDATE_VERSION)

    def test_chunk_padding_and_offsets(self):
        shell = easnfwcli.Shell(None)
        with patch.object(shell, "command") as command:
            shell.upload(bytes(range(35)))
        self.assertEqual(command.call_args_list[0].args[0],
                         f"fw_img_data sensor {bytes(range(32)).hex()} 0")
        self.assertEqual(command.call_args_list[1].args[0],
                         "fw_img_data sensor 202122ff 32")

    def test_cloud_chunk_padding_and_offsets(self):
        shell = easnfwcli.Shell(None)
        with patch.object(shell, "command") as command:
            shell.upload(bytes(range(35)), "cloud")
        self.assertEqual(command.call_args_list[0].args[0],
                         f"fw_img_data cloud {bytes(range(32)).hex()} 0")
        self.assertEqual(command.call_args_list[1].args[0],
                         "fw_img_data cloud 202122ff 32")

    def test_upload_reports_coarse_progress(self):
        shell = easnfwcli.Shell(None)
        with patch.object(shell, "command") as command, \
             patch("sys.stdout", new_callable=io.StringIO) as stdout:
            shell.upload(bytes(range(32)) * 20)
        self.assertEqual(command.call_count, 20)
        self.assertEqual(stdout.getvalue().splitlines(),
                         [f"Upload progress: {percent}%." for percent in range(10, 101, 10)])


class TestVerificationCases(unittest.TestCase):
    def test_all_documented_diagnostic_cases_execute(self):
        class SimulatedShell:
            timeout = 1

            def __init__(self):
                self.order = {"sensor": 1, "cloud": 1}
                self.traffic = 1

            def reset(self):
                self.order["sensor"] += 1
                self.order["cloud"] += 1

            def version(self, target):
                if target != "cloud":
                    raise AssertionError(target)
                self.order["sensor"] += 1
                self.order["cloud"] += 1
                self.traffic += 1
                return "cloud-version"

            def command(self, command):
                parts = command.split()
                if parts[0] == "ifl_peer":
                    target = parts[1]
                    version = "cloud-version" if target == "sensor" else "sensor-version"
                    return f"valid:1,version:{version},reset_cause:0x1,order:{self.order[target]}"
                if parts[0] == "ifl_status":
                    return ("init:1,handshake:1,request:1,tx:0,ack_timeout:0,"
                            "acked:1,accepted:1,response_timeout:0")
                if parts[0] == "ifl_async_info":
                    receiver = "cloud" if parts[1] == "sensor" else "sensor"
                    self.order[receiver] += 1
                elif parts[0] == "reset":
                    self.order["sensor"] += 1
                elif parts[0] == "ifl_uart_buffers":
                    return f"given:{self.traffic},released:{self.traffic},reused:{self.traffic}"
                elif parts[0] == "error_handling_status":
                    return "ready"
                elif parts[0] != "ifl_uart_event":
                    raise AssertionError(command)
                return None

        for case in verification_cases.CASES:
            with self.subTest(case=case):
                shell = SimulatedShell()
                with patch("verification_cases.pin_reset",
                           side_effect=lambda _: shell.order.__setitem__(
                               "sensor", shell.order["sensor"] + 1)):
                    verification_cases.run(shell, case, "sensor-version", "cloud-version", "probe")

    def test_async_case_checks_updated_peer_and_version(self):
        shell = MagicMock(timeout=1)
        shell.version.return_value = "0.1.0-official"
        shell.command.side_effect = [
            "valid:1,version:0.1.0-official,reset_cause:0x1,order:4",
            None,
            "valid:1,version:0.1.0-official,reset_cause:0x1,order:5",
        ]
        verification_cases.run(shell, "easnfw-common-req-003-tc-001",
                               "0.1.0-official", "0.1.0-official")
        self.assertEqual(shell.command.call_args_list, [
            unittest.mock.call("ifl_peer cloud"),
            unittest.mock.call("ifl_async_info sensor"),
            unittest.mock.call("ifl_peer cloud"),
        ])

    def test_buffer_case_rejects_unchanged_counter(self):
        shell = MagicMock(timeout=1)
        shell.version.return_value = "0.1.0-official"
        shell.command.side_effect = [
            "given:1,released:1,reused:1",
            "given:2,released:2,reused:1",
        ]
        with self.assertRaisesRegex(RuntimeError, "reused did not change"):
            verification_cases.run(shell, "easnfw-common-req-008-tc-001",
                                   "0.1.0-official", "0.1.0-official")
        self.assertEqual(shell.version.call_count, 32)

    def test_handshake_case_checks_all_expected_fields(self):
        shell = MagicMock(timeout=1)
        shell.command.return_value = (
            "init:1,handshake:2,request:1,tx:0,ack_timeout:1,"
            "acked:0,accepted:0,response_timeout:1"
        )
        with self.assertRaisesRegex(RuntimeError, "handshake: expected 1"):
            verification_cases.run(shell, "easnfw-common-req-013-tc-001",
                                   "0.1.0-official", "0.1.0-official")

    def test_pin_reset_checks_reported_reset_cause(self):
        shell = MagicMock(timeout=1)
        shell.version.return_value = "0.1.0-official"
        shell.command.side_effect = [
            "valid:1,version:0.1.0-official,reset_cause:0x2,order:4",
            "valid:1,version:0.1.0-official,reset_cause:0x2,order:5",
        ]
        with patch("verification_cases.pin_reset") as reset:
            with self.assertRaisesRegex(RuntimeError, "does not include pin reset"):
                verification_cases.run(shell, "easnfw-common-req-014-tc-001",
                                       "0.1.0-official", "0.1.0-official", "probe")
        reset.assert_called_once_with("probe")

    def test_invalid_diagnostic_response_is_rejected(self):
        for value in ("", "valid", "valid:1,valid:0", ":1"):
            with self.subTest(value=value), self.assertRaises(RuntimeError):
                verification_cases.fields(value)

    def test_fault_checks_require_retry_and_reported_loss(self):
        shell = MagicMock(timeout=1)
        shell.command.return_value = (
            "attempts:1,dropped:1,ack_timeout:0,acked:1,accepted:1,response_timeout:0"
        )
        with self.assertRaisesRegex(RuntimeError, "did not retry"):
            verification_cases.run_fault_checks(shell, "0.1.0-official")

    def test_fault_checks_verify_both_firmwares(self):
        shell = MagicMock(timeout=1)
        shell.version.return_value = "0.1.0-official"

        def command(value):
            if value.endswith("-once"):
                return ("attempts:2,dropped:1,ack_timeout:0,acked:1,"
                        "accepted:1,response_timeout:0")
            if value.endswith("ack-all"):
                return ("attempts:5,dropped:5,ack_timeout:1,acked:0,"
                        "accepted:0,response_timeout:1")
            if value.endswith("response-all"):
                return ("attempts:5,dropped:5,ack_timeout:0,acked:1,"
                        "accepted:1,response_timeout:1")
            if value.endswith("arm"):
                return "armed:1"
            command.status_calls += 1
            return ("armed:0,dropped:0,loss:3" if command.status_calls % 2 else
                    "armed:0,dropped:1,loss:4")

        command.status_calls = 0
        shell.command.side_effect = command
        verification_cases.run_fault_checks(shell, "0.1.0-official")
        self.assertIn(unittest.mock.call("ifl_fault sensor ack-once"),
                      shell.command.call_args_list)
        self.assertIn(unittest.mock.call("ifl_chunk_fault cloud arm"),
                      shell.command.call_args_list)

    def test_case_resets_sensor_and_warns_after_failure(self):
        with tempfile.TemporaryDirectory() as output, \
             patch("easnfwcli.RUNS", Path(output)), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), \
             patch("easnfwcli.Shell") as shell_class, \
             patch("easnfwcli.common_prepare.baseline_version",
                   return_value="0.1.0-official"), \
             patch("easnfwcli.common_prepare.baseline_cloud_version",
                   return_value="0.1.0-official"), \
             patch("verification_cases.run", side_effect=RuntimeError("test failed")), \
             patch("sys.stderr", new_callable=io.StringIO) as stderr:
            shell = shell_class.return_value
            shell.version.return_value = "1.2.3-test"
            self.assertEqual(easnfwcli.main([
                "easnfw-common-req-009-tc-001", "--port", "/dev/test",
            ]), 1)
            shell.reset.assert_called_once_with()
            self.assertIn("WARNING: running image is likely a test image", stderr.getvalue())
            report = json.loads(next(Path(output).glob("*/result.json")).read_text())
            self.assertEqual(report["result"], "failed")
            self.assertEqual(report["post_execution"], "passed")


class TestProtocol(unittest.TestCase):
    def test_logs_commands_responses_and_split_events_without_console_output(self):
        class Port:
            in_waiting = 256

            def __init__(self):
                self.chunks = iter([
                    b"boot\r\nEASNFW-CLI:EVT:BEGIN EVTNAME=EASNFW-",
                    b"SENSOR_Reset EASNFW-CLI:EVT:END\r\n",
                    b"EASNFW-CLI:RSP:BEGIN CMD=print_fw_ver STATUS=0 "
                    b"RSPDATA=0.1.0-official EASNFW-CLI:RSP:END\r\nuart:~$ ",
                ])

            def write(self, data):
                self.written = data

            def read(self, size):
                return next(self.chunks, b"")

        transcript = io.BytesIO()
        output = io.StringIO()
        with patch("sys.stdout", output):
            shell = easnfwcli.Shell(Port(), transcript=transcript)
            self.assertEqual(shell.command("print_fw_ver sensor"), "0.1.0-official")
        self.assertIn(b">>> print_fw_ver sensor\n", transcript.getvalue())
        self.assertIn(easnfwcli.RESET_EVENT, transcript.getvalue())
        self.assertIn(b"RSPDATA=0.1.0-official", transcript.getvalue())
        self.assertEqual(output.getvalue(), "")

    def test_response_and_prompt_with_interleaved_logs(self):
        class Port:
            in_waiting = 256

            def __init__(self):
                self.chunks = iter([
                    b"log\r\nEASNFW-CLI:RSP:BEGIN CMD=print_fw_",
                    b"ver STATUS=0 RSPDATA=0.1.0-official EASNFW-CLI:RSP:END\r\n",
                    b"\x1b[32muart:~$ \x1b[0m",
                ])

            def write(self, data):
                self.written = data

            def read(self, size):
                return next(self.chunks, b"")

        port = Port()
        self.assertEqual(easnfwcli.Shell(port).command("print_fw_ver sensor"),
                         "0.1.0-official")
        self.assertEqual(port.written, b"print_fw_ver sensor\r")

    def test_failed_response_is_not_success(self):
        class Port:
            in_waiting = 256

            def write(self, data):
                pass

            def read(self, size):
                return (b"EASNFW-CLI:RSP:BEGIN CMD=fw_upgrade STATUS=1 "
                        b"EASNFW-CLI:RSP:END\r\nuart:~$ ")

        with self.assertRaisesRegex(RuntimeError, "shell command failed"):
            easnfwcli.Shell(Port()).command("fw_upgrade sensor")

    def test_reset_waits_for_event_before_prompt(self):
        shell = easnfwcli.Shell(None)
        with patch.object(shell, "command") as command, \
             patch.object(shell, "_wait") as wait, \
             patch.object(shell, "sync") as sync:
            shell.reset()
        command.assert_called_once_with("reset sensor", wait_prompt=False)
        self.assertIsNotNone(wait.call_args.args[0].search(easnfwcli.RESET_EVENT))
        sync.assert_called_once()


class TestMain(unittest.TestCase):
    def setUp(self):
        self.runs = tempfile.TemporaryDirectory()
        self.addCleanup(self.runs.cleanup)
        patcher = patch("easnfwcli.RUNS", Path(self.runs.name))
        patcher.start()
        self.addCleanup(patcher.stop)

    def report(self):
        return json.loads(next(Path(self.runs.name).glob("*/result.json")).read_text())

    def suite(self):
        return next(Path(self.runs.name).glob("*-all-*"))

    def test_cloud_requires_correct_device_id(self):
        with patch("easnfwcli.select_port") as select:
            result = easnfwcli.main(["--device-id", "123", easnfwcli.CLOUD_CASES[0]])
        self.assertEqual(result, 1)
        select.assert_not_called()
        self.assertIn("--cloud-device-id", self.report()["error"])

    def test_cloud_timeout_default_accounts_for_image_swap(self):
        with patch("easnfwcli.run_single", return_value=(0, None, {})) as run:
            self.assertEqual(easnfwcli.main([easnfwcli.CLOUD_CASES[0]]), 0)
        self.assertEqual(run.call_args.args[0].timeout, 120)

    def test_cloud_suite_runs_valid_case_last(self):
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_cloud_version"), \
             patch("easnfwcli.common_prepare.prepare_cloud") as common, \
             patch("easnfwcli.run_case") as run, \
             patch("easnfwcli.common_post.run_cloud") as post, \
             patch("easnfwcli.candidate.prepare") as prepare:
            result = easnfwcli.main(["--common-prep", "--cloud-device-id", "456",
                                     "all-cloud"])
        self.assertEqual(result, 0)
        self.assertEqual([call.args[1] for call in run.call_args_list],
                         list(easnfwcli.CLOUD_CASES))
        self.assertEqual([call.args[0] for call in prepare.call_args_list],
                         list(easnfwcli.CLOUD_KINDS))
        self.assertEqual(post.call_count, 4)
        common.assert_called_once()

    def test_cloud_case_prepares_and_restores_cloud_on_failure(self):
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_cloud_version"), \
             patch("easnfwcli.candidate.prepare") as prepare, \
             patch("easnfwcli.run_case", side_effect=RuntimeError("test failed")), \
             patch("easnfwcli.common_post.run_cloud") as post:
            result = easnfwcli.main(["--cloud-device-id", "456", easnfwcli.CLOUD_CASES[3]])
        self.assertEqual(result, 1)
        self.assertEqual(prepare.call_args.args[0], "valid")
        self.assertEqual(prepare.call_args.kwargs["component"], "cloud")
        self.assertEqual(post.call_args.args[1], "456")
        self.assertEqual(self.report()["case_error"], "test failed")

    def test_cloud_valid_case_restores_after_remote_upgrade(self):
        class Port:
            version = "0.1.0-official"
            commands = []

            def __init__(self, *args, **kwargs):
                self.pending = b""

            def __enter__(self):
                return self

            def __exit__(self, *args):
                pass

            @property
            def in_waiting(self):
                return len(self.pending)

            def write(self, data):
                command = data.decode("ascii").strip()
                if not command:
                    self.pending += b"uart:~$ "
                    return
                self.commands.append(command)
                name = command.split()[0]
                if command == "reset cloud":
                    Port.version = easnfwcli.CANDIDATE_VERSION
                response = f"EASNFW-CLI:RSP:BEGIN CMD={name} STATUS=0"
                if name == "print_fw_ver":
                    response += f" RSPDATA={Port.version}"
                self.pending += (response + " EASNFW-CLI:RSP:END\r\n").encode("ascii")
                if command == "reset sensor":
                    self.pending += easnfwcli.RESET_EVENT + b"\r\n"
                self.pending += b"uart:~$ "

            def read(self, size):
                data, self.pending = self.pending[:size], self.pending[size:]
                return data

        def flash(device, log_path):
            self.assertEqual(device, "456")
            Port.version = "0.1.0-official"

        image = Path(self.runs.name) / "candidate.bin"
        image.write_bytes(b"image 1.2.3-mcubootreq001")
        with patch("easnfwcli.serial.Serial", Port), \
             patch("easnfwcli.common_prepare.baseline_cloud_version",
                   return_value="0.1.0-official"), \
             patch("easnfwcli.common_prepare.flash_cloud", side_effect=flash) as restore:
            result = easnfwcli.main(["--port", "/dev/test", "--cloud-device-id", "456",
                                     "--skip-case-prep", "--image", str(image),
                                     easnfwcli.CLOUD_CASES[3]])
        self.assertEqual(result, 0)
        restore.assert_called_once()
        self.assertIn("reset sensor", Port.commands)
        self.assertIn("fw_upgrade cloud", Port.commands)
        self.assertIn("reset cloud", Port.commands)
        self.assertTrue(any(command.startswith("fw_img_data cloud ") for command in Port.commands))
        report = self.report()
        self.assertEqual(report["restoration"], "verified")
        self.assertEqual(report["version_before_restoration"], easnfwcli.CANDIDATE_VERSION)
        self.assertEqual(report["version_after_restoration"], "0.1.0-official")

    def test_all_runs_all_cases_and_summarizes_failures(self):
        def execute(shell, case, image, version):
            if case == easnfwcli.CASES[1]:
                raise RuntimeError("case failed")

        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_version"), \
             patch("easnfwcli.common_prepare.prepare") as common, \
             patch("easnfwcli.run_case", side_effect=execute) as run, \
             patch("easnfwcli.common_post.run") as post, \
             patch("easnfwcli.importlib.import_module") as module:
            result = easnfwcli.main(["--common-prep", "--port", "/dev/test",
                                     "--device-id", "123", "all"])
        self.assertEqual(result, 1)
        self.assertEqual([call.args[1] for call in run.call_args_list], list(easnfwcli.CASES))
        common.assert_called_once()
        self.assertEqual(module.call_count, 4)
        self.assertEqual(post.call_count, 4)
        suite = self.suite()
        summary = json.loads((suite / "result.json").read_text())
        self.assertEqual((summary["passed"], summary["failed"], summary["not_run"]), (3, 1, 0))
        self.assertEqual(summary["failed_cases"][0]["case"], easnfwcli.CASES[1])
        failed_dir = Path(summary["failed_cases"][0]["output"])
        self.assertEqual(failed_dir.parent, suite)
        self.assertEqual(json.loads((failed_dir / "result.json").read_text())["case_error"],
                         "case failed")
        reports = [json.loads(p.read_text()) for p in suite.glob("*/result.json")]
        self.assertEqual(len(reports), 4)
        self.assertEqual(sum(r["common_preparation"] == "passed" for r in reports), 1)
        self.assertTrue(all(r["command"].endswith(" all") for r in reports))

    def test_all_applies_skip_options_to_every_case(self):
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_version") as baseline, \
             patch("easnfwcli.run_case") as run, \
             patch("easnfwcli.common_post.run") as post, \
             patch("easnfwcli.importlib.import_module") as module:
            result = easnfwcli.main(["--skip-case-prep", "--skip-post", "all"])
        self.assertEqual(result, 0)
        self.assertEqual(run.call_count, 4)
        baseline.assert_not_called()
        post.assert_not_called()
        module.assert_not_called()
        summary = json.loads((self.suite() / "result.json").read_text())
        self.assertEqual((summary["passed"], summary["failed"], summary["not_run"]), (4, 0, 0))

    def test_all_rejects_case_specific_options(self):
        for option in (["--image", "image.bin"],
                       ["--candidate-version", easnfwcli.CANDIDATE_VERSION]):
            with self.subTest(option=option), patch("sys.stderr", new_callable=io.StringIO) as stderr:
                with self.assertRaises(SystemExit) as exc:
                    easnfwcli.main([*option, "all"])
                self.assertEqual(exc.exception.code, 2)
                self.assertIn("cannot be used with all", stderr.getvalue())
        self.assertEqual(list(Path(self.runs.name).iterdir()), [])

    def test_all_stops_after_common_preparation_failure(self):
        with patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.common_prepare.prepare", side_effect=RuntimeError("build failed")), \
             patch("easnfwcli.run_case") as run:
            result = easnfwcli.main(["--common-prep", "--device-id", "123", "all"])
        self.assertEqual(result, 1)
        run.assert_not_called()
        summary = json.loads((self.suite() / "result.json").read_text())
        self.assertEqual((summary["passed"], summary["failed"], summary["not_run"]), (0, 1, 3))

    def test_all_stops_after_post_execution_failure(self):
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_version"), \
             patch("easnfwcli.run_case") as run, \
             patch("easnfwcli.common_post.run",
                   side_effect=[None, RuntimeError("restoration failed")]), \
             patch("easnfwcli.importlib.import_module"):
            result = easnfwcli.main(["--device-id", "123", "all"])
        self.assertEqual(result, 1)
        self.assertEqual(run.call_count, 2)
        summary = json.loads((self.suite() / "result.json").read_text())
        self.assertEqual((summary["passed"], summary["failed"], summary["not_run"]), (1, 1, 2))
        self.assertEqual(summary["failed_cases"][0]["case"], easnfwcli.CASES[1])

    def test_all_records_interruption_and_stops(self):
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_version"), \
             patch("easnfwcli.run_case", side_effect=KeyboardInterrupt) as run, \
             patch("easnfwcli.common_post.run") as post, \
             patch("easnfwcli.importlib.import_module"):
            result = easnfwcli.main(["--device-id", "123", "all"])
        self.assertEqual(result, 130)
        run.assert_called_once()
        post.assert_called_once()
        summary = json.loads((self.suite() / "result.json").read_text())
        self.assertEqual((summary["passed"], summary["failed"], summary["not_run"]), (0, 1, 3))
        case_dir = Path(summary["failed_cases"][0]["output"])
        self.assertEqual(json.loads((case_dir / "result.json").read_text())["result"],
                         "interrupted")

    def test_default_stages_run_and_post_runs_on_failure(self):
        module = MagicMock()
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_version"), \
             patch("easnfwcli.common_prepare.prepare") as common, \
             patch("easnfwcli.run_case", side_effect=RuntimeError("test failed")), \
             patch("easnfwcli.common_post.run") as post, \
             patch("easnfwcli.importlib.import_module", return_value=module):
            result = easnfwcli.main(["--device-id", "123", easnfwcli.CASES[0]])
        self.assertEqual(result, 1)
        common.assert_not_called()
        module.prepare.assert_called_once()
        post.assert_called_once()
        report = self.report()
        self.assertEqual(report["result"], "failed")
        self.assertEqual(report["case_error"], "test failed")
        self.assertEqual(report["case_preparation"], "passed")
        self.assertEqual(report["post_execution"], "passed")
        self.assertEqual(report["common_preparation"], "not_run")
        self.assertEqual(report["overall_result"], "failed")
        self.assertTrue(next(Path(self.runs.name).glob("*/easnfw-sensor.log")).exists())

    def test_stage_options_control_execution(self):
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.prepare") as common, \
             patch("easnfwcli.run_case") as run, \
             patch("easnfwcli.common_post.run") as post, \
             patch("easnfwcli.importlib.import_module") as module:
            result = easnfwcli.main(["--common-prep", "--skip-case-prep", "--skip-post",
                                     "--device-id", "123", easnfwcli.CASES[0]])
        self.assertEqual(result, 0)
        self.assertEqual(common.call_args.args, ("123",))
        self.assertEqual(common.call_args.kwargs["log_dir"].parent, Path(self.runs.name))
        module.assert_not_called()
        run.assert_called_once()
        post.assert_not_called()
        report = self.report()
        self.assertEqual(report["result"], "passed")
        self.assertEqual(report["overall_result"], "passed")
        self.assertEqual(report["common_preparation"], "passed")
        self.assertEqual(report["case_preparation"], "not_run")
        self.assertEqual(report["post_execution"], "not_run")
        self.assertIsNone(report["restoration_needed"])
        self.assertIn("--common-prep", report["command"])

    def test_device_id_required_before_flash_or_test(self):
        with patch("easnfwcli.select_port") as select, patch("easnfwcli.run_case") as run:
            result = easnfwcli.main([easnfwcli.CASES[0]])
        self.assertEqual(result, 1)
        select.assert_not_called()
        run.assert_not_called()

    def test_preparation_failure_prevents_case(self):
        module = MagicMock()
        module.prepare.side_effect = RuntimeError("preparation failed")
        with patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.common_prepare.baseline_version"), \
             patch("easnfwcli.run_case") as run, \
             patch("easnfwcli.importlib.import_module", return_value=module):
            result = easnfwcli.main(["--device-id", "123", easnfwcli.CASES[0]])
        self.assertEqual(result, 1)
        run.assert_not_called()
        report = self.report()
        self.assertEqual(report["result"], "not_run")
        self.assertEqual(report["case_preparation"], "failed")
        self.assertEqual(report["post_execution"], "not_run")
        self.assertEqual(report["error"], "preparation failed")

    def test_post_failure_preserves_case_failure(self):
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_version"), \
             patch("easnfwcli.run_case", side_effect=RuntimeError("case failed")), \
             patch("easnfwcli.common_post.run", side_effect=RuntimeError("restore failed")), \
             patch("easnfwcli.importlib.import_module"):
            result = easnfwcli.main(["--device-id", "123", easnfwcli.CASES[0]])
        self.assertEqual(result, 1)
        report = self.report()
        self.assertEqual(report["case_error"], "case failed")
        self.assertEqual(report["post_error"], "restore failed")
        self.assertEqual(report["post_execution"], "failed")

    def test_run_records_real_protocol_and_skipped_restoration(self):
        class Port:
            def __init__(self, *args, **kwargs):
                self.pending = b"boot message\r\n"

            def __enter__(self):
                return self

            def __exit__(self, *args):
                pass

            @property
            def in_waiting(self):
                return len(self.pending)

            def write(self, data):
                command = data.decode("ascii").strip()
                if not command:
                    self.pending += b"uart:~$ "
                    return
                name = command.split()[0]
                response = f"EASNFW-CLI:RSP:BEGIN CMD={name} STATUS=0"
                if name == "print_fw_ver":
                    response += " RSPDATA=0.1.0-official"
                self.pending += (response + " EASNFW-CLI:RSP:END\r\n").encode("ascii")
                if name == "reset":
                    self.pending += easnfwcli.RESET_EVENT + b"\r\n"
                self.pending += b"uart:~$ "

            def read(self, size):
                data, self.pending = self.pending[:size], self.pending[size:]
                return data

        image = Path(self.runs.name) / "candidate.bin"
        image.write_bytes(b"image 1.2.3-mcubootreq001")
        with patch("easnfwcli.serial.Serial", Port), \
             patch("easnfwcli.common_prepare.baseline_version", return_value="0.1.0-official"), \
             patch("easnfwcli.common_prepare.flash") as flash, \
             patch("sys.stdout", new_callable=io.StringIO) as stdout:
            result = easnfwcli.main(["--port", "/dev/test", "--device-id", "123",
                                     "--skip-case-prep", "--image", str(image),
                                     easnfwcli.CASES[0]])
        self.assertEqual(result, 0)
        flash.assert_not_called()
        report = self.report()
        self.assertEqual(report["result"], "passed")
        self.assertEqual(report["post_execution"], "passed")
        self.assertFalse(report["restoration_needed"])
        self.assertEqual(report["restoration"], "skipped")
        self.assertEqual(report["version_before_restoration"], "0.1.0-official")
        self.assertIsNone(report["version_after_restoration"])
        self.assertNotIn("version_before", report)
        self.assertNotIn("version_after", report)
        log = next(Path(self.runs.name).glob("*/easnfw-sensor.log")).read_bytes()
        self.assertIn(b"boot message", log)
        self.assertIn(b">>> fw_img_data sensor ", log)
        self.assertIn(easnfwcli.RESET_EVENT, log)
        self.assertIn(b"RSPDATA=0.1.0-official", log)
        console = stdout.getvalue()
        self.assertIn("Running easnfw-common-req-001-tc-001", console)
        self.assertIn("Uploading", console)
        self.assertIn("Running post-execution.", console)
        self.assertIn("PASS easnfw-common-req-001-tc-001", console)
        self.assertNotIn("boot message", console)
        self.assertNotIn("EASNFW-CLI:RSP:", console)
        self.assertNotIn("EASNFW-CLI:EVT:", console)
        self.assertNotIn("fw_img_data sensor", console)

    def test_interrupted_case_runs_post_and_records_interruption(self):
        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.baseline_version"), \
             patch("easnfwcli.run_case", side_effect=KeyboardInterrupt), \
             patch("easnfwcli.common_post.run") as post, \
             patch("easnfwcli.importlib.import_module"):
            result = easnfwcli.main(["--device-id", "123", easnfwcli.CASES[0]])
        self.assertEqual(result, 130)
        post.assert_called_once()
        report = self.report()
        self.assertEqual(report["result"], "interrupted")
        self.assertEqual(report["overall_result"], "interrupted")

    def test_run_output_creation_failure_prevents_case(self):
        with patch("easnfwcli.tempfile.mkdtemp", side_effect=OSError("disk full")), \
             patch("easnfwcli.run_case") as run, \
             patch("sys.stderr", new_callable=io.StringIO) as stderr:
            result = easnfwcli.main(["--skip-post", easnfwcli.CASES[0]])
        self.assertEqual(result, 1)
        run.assert_not_called()
        self.assertIn("cannot create run output: disk full", stderr.getvalue())

    def test_build_failure_reports_log_at_end(self):
        def fail_prepare(device, log_dir):
            (log_dir / "common-build.log").write_text("build diagnostics")
            raise subprocess.CalledProcessError(1, ["west", "build"])

        with patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.common_prepare.prepare", side_effect=fail_prepare), \
             patch("sys.stdout", new_callable=io.StringIO) as stdout:
            result = easnfwcli.main(["--common-prep", "--device-id", "123",
                                     easnfwcli.CASES[0]])
        self.assertEqual(result, 1)
        path = next(Path(self.runs.name).glob("*/common-build.log"))
        self.assertEqual(path.read_text(), "build diagnostics")
        self.assertIn(str(path), stdout.getvalue())
        self.assertEqual(self.report()["common_preparation"], "failed")

    def test_completed_build_and_flash_logs_are_reported(self):
        def prepare(device, log_dir):
            (log_dir / "common-build.log").write_text("build")
            (log_dir / "common-flash.log").write_text("flash")

        with patch("easnfwcli.Path.read_bytes", return_value=b"image"), \
             patch("easnfwcli.select_port", return_value="/dev/test"), \
             patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell"), \
             patch("easnfwcli.common_prepare.prepare", side_effect=prepare), \
             patch("easnfwcli.run_case"), \
             patch("sys.stdout", new_callable=io.StringIO) as stdout:
            result = easnfwcli.main(["--common-prep", "--skip-case-prep", "--skip-post",
                                     "--device-id", "123", easnfwcli.CASES[0]])
        self.assertEqual(result, 0)
        for name in ("common-build.log", "common-flash.log"):
            path = next(Path(self.runs.name).glob(f"*/{name}"))
            self.assertIn(str(path), stdout.getvalue())


class TestPreparation(unittest.TestCase):
    def test_cloud_candidate_signs_combined_image_with_padding(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline = root / "baseline"
            config = baseline / "app/zephyr/.config"
            config.parent.mkdir(parents=True)
            key = root / "baseline.pem"
            key.touch()
            config.write_text(f'CONFIG_MCUBOOT_SIGNATURE_KEY_FILE="{key}"\n')
            imgtool = root / "bootloader/mcuboot/scripts/imgtool.py"
            imgtool.parent.mkdir(parents=True)
            imgtool.touch()

            def build(*args, **kwargs):
                build_dir = Path(args[args.index("-d") + 1])
                signed = build_dir / "app/zephyr/zephyr.signed.bin"
                signed.parent.mkdir(parents=True)
                header = struct.pack("<IIHHIIBBHII", 0x96F3B83D, 0x50000, 0x200,
                                     0, 0, 0x100, 1, 2, 3, 4, 0)
                signed.write_bytes(header + candidate.VERSION.encode("ascii"))

            with patch.object(common_prepare, "CLOUD_BUILD", baseline), \
                 patch.object(common_prepare, "baseline_cloud_version"), \
                 patch.object(common_prepare, "workspace", return_value=root), \
                 patch.object(common_prepare, "west", side_effect=build), \
                 patch.object(candidate.subprocess, "run") as run:
                candidate.prepare("wrong-key", root / "output.bin", candidate.VERSION,
                                  component="cloud")
            sign = run.call_args_list[-1].args[0]
            self.assertIn("--pad-header", sign)
            self.assertEqual(sign[sign.index("--slot-size") + 1], str(0x70000))
            self.assertEqual(Path(sign[-2]).name, "tfm_merged.hex")
            self.assertEqual(Path(sign[-1]), root / "output.bin")

    def test_cloud_source_copy_includes_shared_firmware(self):
        with tempfile.TemporaryDirectory() as directory:
            source = candidate._copy_sources(Path(directory), "cloud")
            self.assertEqual(source.relative_to(directory), Path("fw/easnfw-cloud/app"))
            self.assertEqual((source / "VERSION").read_text(),
                             (common_prepare.CLI_DIR / "VERSION.mcubootreq001").read_text())
            self.assertTrue((Path(directory) / "fw/shared/ifl/ifl.c").is_file())

    def test_cloud_post_restores_on_unknown_version(self):
        read = MagicMock(side_effect=[RuntimeError("no response"), "0.1.0-official"])
        report = {}
        with patch.object(common_prepare, "baseline_cloud_version", return_value="0.1.0-official"), \
             patch.object(common_prepare, "flash_cloud") as flash:
            with self.assertRaisesRegex(RuntimeError, "could not check running version"):
                common_post.run_cloud(read, "456", report)
        flash.assert_called_once_with("456", log_path=None)
        self.assertEqual(report["restoration"], "verified")

    def test_cloud_post_warns_and_restores_candidate(self):
        read = MagicMock(side_effect=["1.2.3-mcubootreq001", "0.1.0-official"])
        report = {}
        with patch.object(common_prepare, "baseline_cloud_version", return_value="0.1.0-official"), \
             patch.object(common_prepare, "flash_cloud") as flash, \
             patch("sys.stderr", new_callable=io.StringIO) as stderr:
            common_post.run_cloud(read, "456", report)
        self.assertIn("WARNING", stderr.getvalue())
        flash.assert_called_once_with("456", log_path=None)
        self.assertEqual(report["restoration"], "verified")

    def test_documented_case_identifiers(self):
        self.assertEqual(easnfwcli.CASES, tuple(
            f"easnfw-common-req-001-tc-{number:03d}" for number in range(1, 5)
        ))

    def test_common_preparation_builds_then_flashes_selected_device(self):
        events = []
        log_dir = Path("/run-logs")
        with patch.object(common_prepare, "west", side_effect=lambda *args, **kwargs: events.append(("build", args, kwargs))), \
             patch.object(common_prepare, "flash", side_effect=lambda device, **kwargs: events.append(("flash", device, kwargs))):
            common_prepare.prepare("123", log_dir=log_dir)
        self.assertEqual([event[0] for event in events], ["build", "flash"])
        self.assertIn("-DEXTRA_CONF_FILE=verif.conf", events[0][1])
        self.assertEqual(events[1][1], "123")
        self.assertEqual(events[0][2]["log_path"], log_dir / "common-build.log")
        self.assertEqual(events[1][2]["log_path"], log_dir / "common-flash.log")

    def test_west_redirects_output_and_reports_success_and_failure(self):
        real_run = subprocess.run
        with tempfile.TemporaryDirectory() as directory:
            for exit_code in (0, 7):
                with self.subTest(exit_code=exit_code):
                    path = Path(directory) / f"{exit_code}.log"
                    code = ("import sys; print('build stdout'); "
                            "print('build stderr', file=sys.stderr); "
                            f"sys.exit({exit_code})")
                    def run_process(command, **kwargs):
                        return real_run([sys.executable, "-c", code], **kwargs)

                    output = io.StringIO()
                    with patch.object(common_prepare, "workspace", return_value=Path(directory)), \
                         patch.object(common_prepare.subprocess, "run", side_effect=run_process), \
                         patch("sys.stdout", output):
                        if exit_code:
                            with self.assertRaises(subprocess.CalledProcessError):
                                common_prepare.west("build", log_path=path,
                                                    description="Building test image")
                        else:
                            common_prepare.west("build", log_path=path,
                                                description="Building test image")
                    self.assertIn("build stdout", path.read_text())
                    self.assertIn("build stderr", path.read_text())
                    self.assertNotIn("build stdout", output.getvalue())
                    self.assertIn("failed" if exit_code else "succeeded", output.getvalue())

    def test_cases_prepare_only_their_own_candidate_type(self):
        kinds = ["unsigned", "wrong-key", "bad-magic", "valid"]
        for case, kind in zip(easnfwcli.CASES, kinds):
            with self.subTest(case=case), patch.object(candidate, "prepare") as prepare:
                module = importlib.import_module(case.replace("-", "_"))
                module.prepare(Path("candidate.bin"), candidate.VERSION, log_dir=Path("/run-logs"))
                prepare.assert_called_once_with(kind, Path("candidate.bin"), candidate.VERSION, False,
                                                log_dir=Path("/run-logs"))

    def test_custom_image_is_preserved_and_missing_image_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "custom.bin"
            path.write_bytes(b"custom")
            candidate.prepare("valid", path, "custom-version", custom_image=True)
            self.assertEqual(path.read_bytes(), b"custom")
            with self.assertRaises(FileNotFoundError):
                candidate.prepare("valid", path.with_name("missing.bin"),
                                  "custom-version", custom_image=True)

    def test_candidate_source_copy_includes_shared_firmware(self):
        with tempfile.TemporaryDirectory() as directory:
            source = candidate._copy_sources(Path(directory))
            self.assertEqual(source.relative_to(directory), Path("fw/easnfw-sensor/app"))
            self.assertEqual((source / "VERSION").read_text(),
                             (common_prepare.CLI_DIR / "VERSION.mcubootreq001").read_text())
            self.assertTrue((source / "../../shared/ifl/ifl.c").is_file())
            self.assertTrue((source / "../../shared/initialization/initialization.c").is_file())
            self.assertFalse((source / "build").exists())


class TestPost(unittest.TestCase):
    def test_restoration_flash_uses_run_log(self):
        read = MagicMock(side_effect=["1.2.3-mcubootreq001", "0.1.0-official"])
        log_dir = Path("/run-logs")
        with patch.object(common_prepare, "baseline_version", return_value="0.1.0-official"), \
             patch.object(common_prepare, "west") as west:
            common_post.run(read, "123", log_dir=log_dir)
        self.assertEqual(west.call_args.kwargs["log_path"], log_dir / "restoration-flash.log")

    def test_warns_and_restores_candidate(self):
        read = MagicMock(side_effect=["1.2.3-mcubootreq001", "0.1.0-official"])
        report = {"restoration_needed": None, "restoration": "not_attempted"}
        with patch.object(common_prepare, "baseline_version", return_value="0.1.0-official"), \
             patch.object(common_prepare, "flash") as flash, patch("sys.stderr") as stderr:
            common_post.run(read, "123", report)
        flash.assert_called_once_with("123", log_path=None)
        self.assertEqual(read.call_count, 2)
        self.assertIn("likely a test image", "".join(call.args[0] for call in stderr.write.call_args_list))
        self.assertTrue(report["restoration_needed"])
        self.assertEqual(report["restoration"], "verified")
        self.assertEqual(report["version_before_restoration"], "1.2.3-mcubootreq001")
        self.assertEqual(report["version_after_restoration"], "0.1.0-official")

    def test_matching_version_skips_restoration(self):
        for version in ("0.1.0-official", "1.2.3-mcubootreq001"):
            with self.subTest(version=version):
                report = {"restoration_needed": None, "restoration": "not_attempted"}
                read = MagicMock(return_value=version)
                with patch.object(common_prepare, "baseline_version", return_value=version), \
                     patch.object(common_prepare, "flash") as flash, \
                     patch("sys.stderr", new_callable=io.StringIO) as stderr:
                    common_post.run(read, "123", report)
                self.assertFalse(report["restoration_needed"])
                self.assertEqual(report["restoration"], "skipped")
                flash.assert_not_called()
                read.assert_called_once()
                self.assertEqual("likely a test image" in stderr.getvalue(),
                                 not version.endswith("-official"))

    def test_restore_attempted_even_when_version_check_fails(self):
        for error in (TimeoutError("no response"), ValueError("invalid version")):
            with self.subTest(error=error):
                read = MagicMock(side_effect=[error, "0.1.0-official"])
                report = {"restoration_needed": None, "restoration": "not_attempted"}
                with patch.object(common_prepare, "baseline_version", return_value="0.1.0-official"), \
                     patch.object(common_prepare, "flash") as flash:
                    with self.assertRaisesRegex(RuntimeError, "could not check running version"):
                        common_post.run(read, "123", report)
                flash.assert_called_once_with("123", log_path=None)
                self.assertIsNone(report["restoration_needed"])
                self.assertEqual(report["restoration"], "verified")

    def test_failed_restore_is_reported(self):
        read = MagicMock(side_effect=["1.2.3-mcubootreq001", "1.2.3-mcubootreq001"])
        report = {"restoration_needed": None, "restoration": "not_attempted"}
        with patch.object(common_prepare, "baseline_version", return_value="0.1.0-official"), \
             patch.object(common_prepare, "flash"):
            with self.assertRaisesRegex(RuntimeError, "expected restored version"):
                common_post.run(read, "123", report)
        self.assertTrue(report["restoration_needed"])
        self.assertEqual(report["restoration"], "flashed")


if __name__ == "__main__":
    unittest.main()
