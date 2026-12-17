import contextlib
import io
import os
import struct
import tempfile
import unittest
import wave
import zlib
from pathlib import Path
from unittest.mock import MagicMock, patch

import easnfwcli


class DownloadShell:
    def __init__(self, *, corrupt=False, bad_offset=False, version=2, chunk_size=256):
        self.rate = 200
        self.samples = bytes(range(200)) * 2
        header = bytearray({2: 60, 3: 100}[version])
        struct.pack_into("<4I", header, 0, 0x52534145, version, 42, self.rate)
        struct.pack_into("<I", header, 40, len(self.samples))
        record = bytes(header) + self.samples
        crc = zlib.crc32(record)
        if corrupt:
            crc ^= 1
        self.record = record + struct.pack("<III", 0x54494D43, len(self.samples), crc)
        self.bad_offset = bad_offset
        self.chunk_size = chunk_size

    def command(self, command):
        if command.startswith("special_capture"):
            return f"id:42,rate:{self.rate},audio:{len(self.samples)},length:{len(self.record)}"
        offset = int(command.split()[1])
        chunk = self.record[offset:offset + self.chunk_size]
        reported_offset = offset + 1 if self.bad_offset else offset
        return f"id:42,offset:{reported_offset},data:{chunk.hex()}"


class SpecialTests(unittest.TestCase):
    def test_download_writes_pcm_wave_and_preserves_existing_files(self):
        for version in (2, 3):
            with self.subTest(version=version), tempfile.TemporaryDirectory() as directory:
                shell = DownloadShell(version=version, chunk_size=17 if version == 3 else 256)
                old = os.getcwd()
                try:
                    os.chdir(directory)
                    Path("existing.wav").write_bytes(b"untouched")
                    with contextlib.redirect_stdout(io.StringIO()):
                        path = easnfwcli.download_audio(shell, 1, shell.rate, "a" * 32)
                    with wave.open(str(path), "rb") as wav:
                        self.assertEqual(
                            (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()),
                            (1, 2, shell.rate))
                        self.assertEqual(wav.readframes(wav.getnframes()), shell.samples)
                    self.assertEqual(Path("existing.wav").read_bytes(), b"untouched")
                    self.assertFalse(list(Path(".").glob("*.tmp")))
                finally:
                    os.chdir(old)

    def test_corruption_and_wrong_offset_never_publish_wave(self):
        for shell in (DownloadShell(corrupt=True, version=3),
                      DownloadShell(bad_offset=True, version=3)):
            with self.subTest(shell=shell), tempfile.TemporaryDirectory() as directory:
                old = os.getcwd()
                try:
                    os.chdir(directory)
                    with contextlib.redirect_stdout(io.StringIO()), self.assertRaises(RuntimeError):
                        easnfwcli.download_audio(shell, 1, shell.rate, "a" * 32)
                    self.assertEqual(list(Path(".").iterdir()), [])
                finally:
                    os.chdir(old)

    def test_subcommands_validate_arguments(self):
        with patch("easnfwcli.run_special", return_value=0) as run:
            self.assertEqual(easnfwcli.main(["special", "acquire-audio"]), 0)
            self.assertEqual(run.call_args.args[0].track_len, 30)
            self.assertEqual(easnfwcli.main(
                ["special", "--task", "store", "execute-task"]), 0)
        for args in (["special", "--track-len", "0", "acquire-audio"],
                     ["special", "execute-task"], [easnfwcli.CASES[0]]):
            with self.subTest(args=args), contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit):
                    easnfwcli.main(args)

    def test_wave_filename_collision_does_not_replace_existing_file(self):
        shell = DownloadShell()
        with tempfile.TemporaryDirectory() as directory:
            old = os.getcwd()
            try:
                os.chdir(directory)
                existing = Path("easnfw-audio-first.wav")
                existing.write_bytes(b"untouched")
                identifiers = [MagicMock(hex="first"), MagicMock(hex="second")]
                with patch("easnfwcli.uuid.uuid4", side_effect=identifiers), \
                     contextlib.redirect_stdout(io.StringIO()):
                    path = easnfwcli.download_audio(shell, 1, shell.rate, "a" * 32)
                self.assertEqual(existing.read_bytes(), b"untouched")
                self.assertEqual(path.name, "easnfw-audio-second.wav")
            finally:
                os.chdir(old)

    def test_failed_transfer_attempts_cleanup_and_reports_both_errors(self):
        shell = MagicMock()
        shell.command.side_effect = ["rate:48000,duration:60", RuntimeError("cleanup failed")]
        port = MagicMock()
        port.__enter__.return_value = port
        args = MagicMock(port="/dev/test", special_command="acquire-audio", track_len=1)
        with patch("easnfwcli.serial.Serial", return_value=port), \
             patch("easnfwcli.Shell", return_value=shell), \
             patch("easnfwcli.download_audio", side_effect=RuntimeError("bad CRC")), \
             patch("sys.stderr", new_callable=io.StringIO) as stderr:
            self.assertEqual(easnfwcli.run_special(args), 1)
        self.assertIn("bad CRC", stderr.getvalue())
        self.assertIn("cleanup is unconfirmed", stderr.getvalue())
        self.assertTrue(shell.command.call_args.args[0].startswith("special_cleanup "))

    def test_profiling_events_are_printed_before_the_response(self):
        events = (b"EASNFW-CLI:EVT:BEGIN EVTNAME=task_start EVTDATA=store EASNFW-CLI:EVT:END"
                  b"EASNFW-CLI:EVT:BEGIN EVTNAME=task_end EVTDATA=store EASNFW-CLI:EVT:END")
        response = b"EASNFW-CLI:RSP:BEGIN CMD=special_task STATUS=0 EASNFW-CLI:RSP:END"
        port = MagicMock(in_waiting=len(events + response + easnfwcli.PROMPT))
        port.read.return_value = events + response + easnfwcli.PROMPT
        shell = easnfwcli.Shell(port, show_task_events=True)
        with contextlib.redirect_stdout(io.StringIO()) as output:
            shell.command("special_task store token")
        self.assertIn("EVTNAME=task_start", output.getvalue())
        self.assertIn("EVTNAME=task_end", output.getvalue())


if __name__ == "__main__":
    unittest.main()
