"""Focused tests for the portable firmware build entry point."""

import contextlib
import io
import json
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build


class BuildTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.repo = self.root / "repository"
        self.sdk = self.root / "renamed sdk"
        for name in build.BOARDS:
            app = self.repo / "fw" / name / "app"
            app.mkdir(parents=True)
            for file in ("CMakeLists.txt", *filter(None, build.FRAGMENTS.values())):
                (app / file).touch()
        (self.repo / "fw/easnfw-sensor/app/console-flow-control.overlay").touch()
        for file in ("nrf/VERSION", "zephyr/zephyr-env.sh", ".west/config"):
            path = self.sdk / file
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        (self.sdk / "nrf/VERSION").write_text(
            "VERSION_MAJOR = 3\nVERSION_MINOR = 4\nPATCHLEVEL = 2\nEXTRAVERSION =\n")
        self.addCleanup(patch.stopall)
        patch.object(build, "REPO", self.repo).start()
        patch.object(build.shutil, "which", side_effect=lambda name: f"/bin/{name}").start()

    def arguments(self, *args):
        return build.parser().parse_args(["--ncs-path", str(self.sdk), *args])

    def test_defaults_and_each_image_mapping(self):
        for image, fragment in build.FRAGMENTS.items():
            with self.subTest(image=image):
                commands = build.build_commands(self.arguments("--build-type", image))
                self.assertEqual([item[0] for item in commands], list(build.BOARDS))
                for component, output, command in commands:
                    self.assertEqual(output, self.repo / "fw" / component / f"build_{image}")
                    self.assertIn("--pristine=always", command)
                    self.assertIn("v3.4.2", command)
                    self.assertIn(build.BOARDS[component], command)
                    self.assertNotIn("-Dapp_ZEPHYR_SCA_VARIANT=gcc", command)
                    self.assertNotIn("-Dapp_EASNFW_GCC_ANALYSIS=ON", command)
                    self.assertEqual([item for item in command if item.startswith("-DEXTRA_CONF_FILE=")],
                                     [f"-DEXTRA_CONF_FILE={fragment}"] if fragment else [])
        self.assertEqual(self.arguments().build_type, "development")
        self.assertEqual(self.arguments().component, "both")

    def test_component_outputs_signing_and_analysis(self):
        key = self.root / "signing key.pem"
        key.touch()
        for component in build.BOARDS:
            short = component.removeprefix("easnfw-")
            output = self.root / f"{short}-output"
            commands = build.build_commands(self.arguments(
                "--component", component, f"--out-dir-{short}", str(output),
                "--signing-key", str(key), "--static-analysis"))
            self.assertEqual(len(commands), 1)
            self.assertEqual(commands[0][1], output)
            self.assertIn(f'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="{key}"', commands[0][2])
            self.assertIn("-Dapp_EASNFW_GCC_ANALYSIS=ON", commands[0][2])
            self.assertFalse(any("ZEPHYR_SCA_VARIANT" in arg or "GCC_SCA_OPTS" in arg
                                 for arg in commands[0][2]))

    def test_console_flow_control_only_for_sensor_verification_images(self):
        overlay = self.repo / "fw/easnfw-sensor/app/console-flow-control.overlay"
        for image in build.FRAGMENTS:
            for component, _, command in build.build_commands(
                    self.arguments("--build-type", image)):
                with self.subTest(image=image, component=component):
                    options = [arg for arg in command if "EXTRA_DTC_OVERLAY_FILE=" in arg]
                    expected = ([f"-Dapp_EXTRA_DTC_OVERLAY_FILE={overlay}",
                                 f"-Dmcuboot_EXTRA_DTC_OVERLAY_FILE={overlay}"]
                                if component == "easnfw-sensor" and
                                image in ("verification", "natural") else [])
                    self.assertEqual(options, expected)

    def test_missing_verification_overlay_fails_before_build(self):
        (self.repo / "fw/easnfw-sensor/app/console-flow-control.overlay").unlink()
        with self.assertRaisesRegex(ValueError, "Console flow-control overlay is missing"):
            build.build_commands(self.arguments("--build-type", "verification"))

    def test_sdk_release_metadata_and_missing_installation(self):
        version_file = self.sdk / "nrf/VERSION"
        with version_file.open("a") as stream:
            stream.write("EXTRAVERSION = rc1\n")
        self.assertEqual(build.sdk_version(self.sdk), "v3.4.2-rc1")
        version_file.write_text("VERSION_MAJOR = nonsense\n")
        with self.assertRaisesRegex(ValueError, "metadata"):
            build.sdk_version(self.sdk)
        version_file.unlink()
        with self.assertRaisesRegex(ValueError, "initialized NCS"):
            build.sdk_version(self.sdk)

    def test_reject_unsafe_unrelated_and_overlapping_outputs(self):
        source = self.repo / "fw/easnfw-sensor/app"
        unrelated = self.root / "unrelated"
        unrelated.mkdir()
        (unrelated / "precious.txt").touch()
        alias = self.root / "source alias"
        alias.symlink_to(source, target_is_directory=True)
        for output in (self.repo, self.repo.parent, self.sdk, self.sdk / "new",
                       source, source / "new", self.repo / "fw/shared/new",
                       alias, unrelated, unrelated / "precious.txt"):
            with self.subTest(output=output), self.assertRaises(ValueError):
                build.build_commands(self.arguments("--out-dir-sensor", str(output)))
        for cloud in (self.root / "output", self.root / "output/cloud"):
            with self.assertRaisesRegex(ValueError, "overlap"):
                build.build_commands(self.arguments(
                    "--out-dir-sensor", str(self.root / "output"),
                    "--out-dir-cloud", str(cloud)))

    def test_allow_matching_build_but_reject_wrong_component(self):
        output = self.root / "previous-build"
        output.mkdir()
        (output / "CMakeCache.txt").write_text(
            f"APP_DIR:PATH={self.repo / 'fw/easnfw-sensor/app'}\n")
        build.build_commands(self.arguments("--component", "easnfw-sensor",
                                            "--out-dir-sensor", str(output)))
        with self.assertRaisesRegex(ValueError, "unrelated"):
            build.build_commands(self.arguments("--component", "easnfw-cloud",
                                                "--out-dir-cloud", str(output)))

    def test_reject_unselected_output_missing_key_and_key_inside_output(self):
        with self.assertRaisesRegex(ValueError, "unselected"):
            build.build_commands(self.arguments("--component", "easnfw-sensor",
                                                "--out-dir-cloud", str(self.root / "cloud")))
        with self.assertRaisesRegex(ValueError, "Signing key"):
            build.build_commands(self.arguments("--signing-key", str(self.root / "absent.pem")))
        key_dir = self.root / "keys"
        key_dir.mkdir()
        key = key_dir / "key.pem"
        key.touch()
        with self.assertRaisesRegex(ValueError, "protected"):
            build.build_commands(self.arguments("--signing-key", str(key),
                                                "--out-dir-sensor", str(key_dir)))

    def test_paths_expand_home_and_resolve_invocation_directory(self):
        with patch.dict(build.os.environ, {"HOME": str(self.root)}):
            self.assertEqual(build.resolved_path("~/output"), self.root / "output")
        self.assertEqual(build.resolved_path("output"), Path.cwd() / "output")

    def test_reject_sdk_unsupported_spaced_output_before_build(self):
        with self.assertRaisesRegex(ValueError, "whitespace"):
            build.build_commands(self.arguments("--out-dir-sensor", str(self.root / "with spaces")))

    def test_environment_and_fixed_shell_use_positional_arguments(self):
        with patch.object(build.subprocess, "run") as run, \
             patch.dict(build.os.environ, {"ZEPHYR_SCA_VARIANT": "clang",
                                           "app_ZEPHYR_SCA_VARIANT": "gcc",
                                           "EASNFW_GCC_ANALYSIS": "ON",
                                           "app_EASNFW_GCC_ANALYSIS": "ON"}), \
             contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(build.main(["--ncs-path", str(self.sdk)]), 0)
        self.assertEqual(run.call_count, 2)
        for call in run.call_args_list:
            command = call.args[0]
            self.assertIn(str(self.sdk), command)
            self.assertNotIn(str(self.sdk), build.SDK_SHELL)
            self.assertIn('exec west "$@"', build.SDK_SHELL)
            self.assertNotIn("ZEPHYR_SCA_VARIANT", call.kwargs["env"])
            self.assertNotIn("app_ZEPHYR_SCA_VARIANT", call.kwargs["env"])
            self.assertNotIn("EASNFW_GCC_ANALYSIS", call.kwargs["env"])
            self.assertNotIn("app_EASNFW_GCC_ANALYSIS", call.kwargs["env"])
            self.assertTrue(call.kwargs["check"])
            self.assertNotIn("shell", call.kwargs)

    def test_failures_stop_before_second_component(self):
        for failure, expected in ((subprocess.CalledProcessError(7, ["west"]), 7),
                                  (OSError("cannot execute"), 1), (KeyboardInterrupt(), 130)):
            with self.subTest(failure=failure), \
                 patch.object(build.subprocess, "run", side_effect=failure) as run, \
                 contextlib.redirect_stdout(io.StringIO()), \
                 contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(build.main(["--ncs-path", str(self.sdk)]), expected)
                self.assertEqual(run.call_count, 1)

    def test_validate_all_inputs_before_starting_any_build(self):
        with patch.object(build.subprocess, "run") as run, \
             contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as error:
                build.main(["--ncs-path", str(self.sdk), "--out-dir-cloud", str(self.repo)])
            self.assertEqual(error.exception.code, 2)
            run.assert_not_called()
        with patch.object(build.shutil, "which", return_value=None):
            with self.assertRaisesRegex(ValueError, "nrfutil"):
                build.build_commands(self.arguments())


@unittest.skipUnless(shutil.which("cmake") and shutil.which("cc"),
                     "CMake and a host C compiler are needed for source-scope tests")
class AnalysisScopeTests(unittest.TestCase):
    def test_project_sources_only_even_when_sdk_source_shares_app_target(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name in ("fw/app/main.c", "fw/trial/worker.c", "sdk/vendor.c"):
                source = root / name
                source.parent.mkdir(parents=True, exist_ok=True)
                source.write_text("int example(void) { return 0; }\n")
            helper = root / "fw/shared/gcc_analysis.cmake"
            helper.parent.mkdir()
            shutil.copyfile(build.REPO / "fw/shared/gcc_analysis.cmake", helper)
            (root / "CMakeLists.txt").write_text("""
cmake_minimum_required(VERSION 3.20)
project(AnalysisScope C)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_VERSION VERSION_LESS 10)
  message(STATUS "SKIP: GCC 10 or newer is required")
  return()
endif()
function(zephyr_get variable)
  set(${variable} ${ANALYSIS} PARENT_SCOPE)
endfunction()
include(fw/shared/gcc_analysis.cmake)
add_subdirectory(fw/app)
add_subdirectory(fw/trial)
""")
            (root / "fw/app/CMakeLists.txt").write_text("""
add_library(app OBJECT main.c ../../sdk/vendor.c)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/generated.c "int generated;")
target_sources(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated.c)
easnfw_enable_gcc_analysis(app)
""")
            (root / "fw/trial/CMakeLists.txt").write_text("""
add_library(trial OBJECT worker.c)
easnfw_enable_gcc_analysis(trial)
""")
            for enabled in (False, True):
                with self.subTest(enabled=enabled):
                    output = root / "fw" / ("build_enabled" if enabled else "build_disabled")
                    result = subprocess.run(
                        ["cmake", "-S", str(root), "-B", str(output),
                         f"-DANALYSIS={'ON' if enabled else 'OFF'}",
                         f"-DCMAKE_C_COMPILER={shutil.which('cc')}"],
                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                    self.assertEqual(result.returncode, 0, result.stdout)
                    if "SKIP: GCC" in result.stdout:
                        self.skipTest("Host compiler is not GCC 10 or newer")
                    commands = json.loads((output / "compile_commands.json").read_text())
                    self.assertEqual(len(commands), 4)
                    for entry in commands:
                        source = Path(entry["file"]).resolve()
                        project = source in (root / "fw/app/main.c", root / "fw/trial/worker.c")
                        flags = shlex.split(entry["command"])
                        self.assertEqual("-fanalyzer" in flags, enabled and project, source)
                        self.assertEqual("-fno-tree-switch-conversion" in flags,
                                         enabled and project, source)


if __name__ == "__main__":
    unittest.main()
