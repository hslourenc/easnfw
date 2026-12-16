import struct
import tempfile
import unittest
from contextlib import redirect_stderr
from io import StringIO
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import MagicMock, patch

import automatic_update_cases
import common_prepare
import easnfwcli


VERSION = "1.2.3-mcubootreq001"
TOKEN = bytes([7]) * 16
IDENTITY = bytes([9]) * 16


class UpdateShell:
    def __init__(self, kind):
        self.kind = kind
        self.offered = False
        self.cleared = False
        self.reset_cloud = False
        self.image = bytearray()
        self.length = 0
        self.target = None

    def reset(self):
        pass

    def version(self, target):
        if self.offered and len(self.image) == self.length and self.kind == 0:
            return VERSION
        return "0.1.0-official"

    def sync(self):
        pass

    def command(self, command):
        if command == "cloud_status":
            return "state:3"
        if command == "cloud_update_status":
            return "phase:0"
        if command == "cloud_update_attempt":
            state = ("4" if self.reset_cloud else "5" if self.offered and self.kind == 3 else
                     "3" if self.offered and len(self.image) == self.length and self.kind == 0 else
                     "4" if self.offered and len(self.image) == self.length else "0")
            return f"id:{IDENTITY.hex()},state:{state}"
        if command in ("update_peer_status", "update_local_status"):
            return "phase:0,confirmed:1"
        if command == "reset cloud":
            self.reset_cloud = True
            return None
        request = bytes.fromhex(command.split()[1])
        if request[0] == 1:
            self.offered = True
            self.target = request[33]
            self.length = struct.unpack_from("<I", request, 42)[0]
        elif request[0] == 2:
            self.image.extend(request[37:])
        elif request[0] == 3:
            if request[17:33] != IDENTITY:
                raise ValueError("unexpected candidate")
            self.cleared = True
        return (f"error:0,active:{int(self.offered and not self.cleared)},token:{TOKEN.hex()},"
                f"id:{IDENTITY.hex()},offset:{len(self.image)}")


class AutomaticUpdateCasesTest(unittest.TestCase):
    def test_update_outcomes_and_interruption_for_both_targets(self):
        image = bytearray(256)
        struct.pack_into("<H", image, 8, 32)
        struct.pack_into("<BBHI", image, 20, 1, 2, 3, 4)
        image[150:150 + len(VERSION)] = VERSION.encode("ascii")
        for index, case in enumerate(automatic_update_cases.CASES):
            with self.subTest(case=case):
                shell = UpdateShell(index % 4)
                with patch("automatic_update_cases.os.urandom", return_value=IDENTITY), \
                     patch("automatic_update_cases.time.sleep"):
                    automatic_update_cases.run(shell, case, image, VERSION, 10)
                self.assertEqual(shell.target, 1 if index < 4 else 2)
                self.assertTrue(shell.cleared)
                if index % 4 == 3:
                    self.assertTrue(shell.reset_cloud)
                    self.assertEqual(bytes(shell.image), bytes(image[:64]))
                else:
                    expected = bytearray(image)
                    if index % 4 == 1:
                        expected[132] ^= 1
                    self.assertEqual(shell.image, expected)

    def test_missing_status_fields_fail_explicitly(self):
        shell = UpdateShell(0)
        shell.command = lambda command: "state:3" if command == "cloud_status" else "error:0"
        image = bytearray(256)
        image[150:150 + len(VERSION)] = VERSION.encode("ascii")
        with self.assertRaisesRegex(RuntimeError, "missing update status fields"):
            automatic_update_cases.run(shell, automatic_update_cases.CASES[0], image, VERSION, 10)

    def test_does_not_clear_another_candidates_offer(self):
        image = bytearray(256)
        struct.pack_into("<H", image, 8, 32)
        image[150:150 + len(VERSION)] = VERSION.encode("ascii")
        shell = UpdateShell(0)
        command = shell.command

        def changed_source(request):
            result = command(request)
            if request == "cloud_mock_update 00" and len(shell.image) == len(image):
                result = result.replace(IDENTITY.hex(), (bytes([8]) * 16).hex())
            return result

        shell.command = changed_source
        with patch("automatic_update_cases.os.urandom", return_value=IDENTITY), \
             patch("automatic_update_cases.time.sleep"):
            with self.assertRaisesRegex(RuntimeError, "different candidate"):
                automatic_update_cases.run(shell, automatic_update_cases.CASES[0], image, VERSION, 10)
        self.assertFalse(shell.cleared)

    def test_failed_case_restores_both_boards_even_when_versions_match(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "candidate.bin"
            image.write_bytes(b"candidate")
            args = SimpleNamespace(
                case=automatic_update_cases.CASES[0], timeout=10, readiness_timeout=10,
                common_prep=False, skip_post=False, skip_case_prep=True, image=image,
                candidate_version=VERSION, device_id="sensor-id", cloud_device_id="cloud-id",
                port="/dev/test",
            )
            shell = MagicMock()
            shell.version.return_value = "0.1.0-official"
            with patch("easnfwcli.serial.Serial"), patch("easnfwcli.Shell", return_value=shell), \
                 patch("easnfwcli.common_prepare.baseline_version", return_value="0.1.0-official"), \
                 patch("easnfwcli.common_prepare.baseline_cloud_version", return_value="0.1.0-official"), \
                 patch("easnfwcli.common_prepare.flash") as sensor_flash, \
                 patch("easnfwcli.common_prepare.flash_cloud") as cloud_flash, \
                 patch("easnfwcli.automatic_update_cases.run", side_effect=RuntimeError("test failure")):
                status, _, report = easnfwcli.run_automatic_single(args, ["test"], directory)
            self.assertEqual(status, 1)
            self.assertEqual(report["post_execution"], "passed")
            self.assertIn("test failure", report["case_error"])
            sensor_flash.assert_called_once()
            cloud_flash.assert_called_once()

    def test_cli_dispatches_automatic_case(self):
        with patch("easnfwcli.run_automatic_single", return_value=(0, None, {})) as run:
            result = easnfwcli.main(["case", automatic_update_cases.CASES[0], "--image", "/tmp/image",
                                     "--skip-case-prep", "--skip-post"])
        self.assertEqual(result, 0)
        run.assert_called_once()

    def test_skip_post_still_warns_about_test_images(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "candidate.bin"
            image.write_bytes(b"candidate")
            args = SimpleNamespace(
                case=automatic_update_cases.CASES[0], timeout=10, readiness_timeout=10,
                common_prep=False, skip_post=True, skip_case_prep=True, image=image,
                candidate_version=VERSION, device_id=None, cloud_device_id=None,
                port="/dev/test",
            )
            shell = MagicMock()
            shell.version.side_effect = ("0.1.0-official", VERSION)
            output = StringIO()
            with redirect_stderr(output), patch("easnfwcli.serial.Serial"), \
                 patch("easnfwcli.Shell", return_value=shell), \
                 patch("easnfwcli.automatic_update_cases.run"), \
                 patch("easnfwcli.common_prepare.flash") as flash:
                status, _, _ = easnfwcli.run_automatic_single(args, ["test"], directory)
            self.assertEqual(status, 0)
            self.assertIn("WARNING: running image is likely a test image", output.getvalue())
            flash.assert_not_called()

    def test_restoration_failure_is_reported_even_if_case_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "candidate.bin"
            image.write_bytes(b"candidate")
            args = SimpleNamespace(
                case=automatic_update_cases.CASES[0], timeout=10, readiness_timeout=10,
                common_prep=False, skip_post=False, skip_case_prep=True, image=image,
                candidate_version=VERSION, device_id="sensor-id", cloud_device_id="cloud-id",
                port="/dev/test",
            )
            shell = MagicMock()
            shell.version.return_value = "0.1.0-official"
            output = StringIO()
            with redirect_stderr(output), patch("easnfwcli.serial.Serial"), \
                 patch("easnfwcli.Shell", return_value=shell), \
                 patch("easnfwcli.common_prepare.baseline_version"), \
                 patch("easnfwcli.common_prepare.baseline_cloud_version"), \
                 patch("easnfwcli.common_prepare.flash_cloud", side_effect=RuntimeError("flash failed")), \
                 patch("easnfwcli.common_prepare.flash") as sensor_flash, \
                 patch("easnfwcli.automatic_update_cases.run", side_effect=RuntimeError("case failed")):
                status, _, report = easnfwcli.run_automatic_single(args, ["test"], directory)
            self.assertEqual(status, 1)
            self.assertIn("case failed", report["error"])
            self.assertIn("cloud restoration failed: flash failed", output.getvalue())
            sensor_flash.assert_called_once()

    def test_build_failure_before_flash_does_not_restore(self):
        with tempfile.TemporaryDirectory() as directory:
            args = SimpleNamespace(
                case=automatic_update_cases.CASES[0], timeout=10, readiness_timeout=10,
                common_prep=True, skip_post=False, skip_case_prep=True, image=None,
                candidate_version=VERSION, device_id="sensor-id", cloud_device_id="cloud-id",
                port="/dev/test",
            )
            with patch("easnfwcli.common_prepare.prepare_automatic",
                       side_effect=RuntimeError("build failed")), \
                 patch("easnfwcli.common_prepare.flash") as sensor_flash, \
                 patch("easnfwcli.common_prepare.flash_cloud") as cloud_flash:
                status, _, report = easnfwcli.run_automatic_single(args, ["test"], directory)
            self.assertEqual(status, 1)
            self.assertEqual(report["post_execution"], "not_run")
            sensor_flash.assert_not_called()
            cloud_flash.assert_not_called()

    def test_preparation_builds_all_images_before_flashing(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            key = root / "key.pem"
            key.write_text("test", encoding="ascii")
            sensor = root / "sensor"
            cloud = root / "cloud"
            operations = []

            def west(*arguments, **kwargs):
                operations.append(arguments)
                if arguments[0] == "build":
                    build = Path(arguments[arguments.index("-d") + 1])
                    if build in (sensor, cloud):
                        config = build / "app/zephyr/.config"
                        config.parent.mkdir(parents=True)
                        config.write_text(f'CONFIG_MCUBOOT_SIGNATURE_KEY_FILE="{key}"\n')

            with patch.object(common_prepare, "CLI_DIR", root), \
                 patch.object(common_prepare, "BUILD", sensor), \
                 patch.object(common_prepare, "CLOUD_BUILD", cloud), \
                 patch.object(common_prepare, "AUTOMATIC_SENSOR_BUILD", root / "auto-sensor"), \
                 patch.object(common_prepare, "AUTOMATIC_CLOUD_BUILD", root / "auto-cloud"), \
                 patch.object(common_prepare, "west", side_effect=west):
                common_prepare.prepare_automatic("sensor-id", "cloud-id", root,
                                                 lambda: operations.append(("mark",)))
            self.assertEqual([operation[0] for operation in operations],
                             ["build", "build", "build", "build", "mark", "flash", "flash"])
            for operation in operations[2:4]:
                self.assertIn("-DSB_CONFIG_EASNFW_TRIAL_WATCHDOG=y", operation)


if __name__ == "__main__":
    unittest.main()
