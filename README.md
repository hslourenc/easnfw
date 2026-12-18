# EASNFW

Firmware for the Ecoacoustic Sensing Node (EASN), a data-acquisition device.
Sphinx documentation under `docs/sphinx/source` is authoritative; this README
is a practical project and hardware entry point.

> **Current cloud status:** Normal builds have no production cloud backend.
> Verification builds use in-memory simulated delivery/update sources and
> disposable data; they do not create a cloud copy.

## Components and documentation

- **EASNFW-SENSOR** — nRF5340 Audio DK firmware for audio/environmental
  acquisition, processing, storage and the inter-firmware link;
  `fw/easnfw-sensor/app/`.
- **EASNFW-CLOUD** — nRF9151 SMA DK firmware for LTE-M connectivity, update
  coordination and cloud-facing services. The real cloud backend is not
  implemented; `fw/easnfw-cloud/app/`.
- `fw/shared/` — protocol and common modules
- `tools/easnfwcli/` — EASNFW-CLI for EASNFW-SENSOR-SHELL and test orchestration
- `docs/sphinx/source/` — documentation source

See the [introduction](docs/sphinx/source/chapters/introduction.rst), the
[development guide](docs/sphinx/source/chapters/developing_easnfw.rst),
[verification](docs/sphinx/source/chapters/verification.rst),
[requirements](docs/sphinx/source/chapters/easnfw_common_requirements.rst),
[test cases](docs/sphinx/source/chapters/test_cases.rst), and
[open items](docs/sphinx/source/chapters/open_items.rst).

## Hardware connections

Both `app.overlay` files configure IFL UART2 at 1 Mbaud with RTS/CTS hardware
flow control. Connect the boards signal-to-signal as follows:

| IFL signal | nRF5340 Audio DK (EASNFW-SENSOR) | nRF9151 SMA DK (EASNFW-CLOUD) |
|---|---|---|
| TX to RX | P1.09 (TX) | P0.03 (RX) |
| RX from TX | P1.08 (RX) | P0.02 (TX) |
| RTS to CTS | P1.11 (RTS) | P0.07 (CTS) |
| CTS from RTS | P1.10 (CTS) | P0.06 (RTS) |

Use a common ground between boards.

The external PUI Audio DMM-4026-B-I2S-R microphone connects to the
nRF5340 Audio DK P10 codec header:

| Microphone pin | P10 signal / nRF5340 pin |
|---|---|
| 3, VDD | Compatible 1.8 V or 3.3 V supply |
| 4, GND | Ground |
| 6, SCK/BCLK | BCLK / P0.14 |
| 5, WS/LRCLK | FSYNC / P0.16 |
| 7, SD | DOUT / P0.15 (microphone output to I2S SDIN) |
| 1, L/R | Ground (left slot) |
| 2, CONFIG | Ground (normal single-microphone mode) |

Do not hot-plug the microphone while powered; keep signal voltage within the
Audio DK I/O limits.

For the external BME688-compatible sensor, connect SDA to EASNFW-SENSOR I2C1
P1.02 and SCL to P1.03; the configured I2C address is `0x76`. Connect
compatible power and common ground. The firmware reports temperature,
pressure, relative humidity and gas resistance; gas resistance is not a VOC
concentration.

The nRF5340 Audio DK microSD holder uses SPI4: SCK P0.08, MOSI P0.09,
MISO P0.10 and CS P0.11. See the introduction's
[microSD signal pinout and record path](docs/sphinx/source/chapters/introduction.rst#mass-storage).

## Build and flash

Install nRF Connect SDK v3.4.2, its matching toolchain, and `nrfutil` with
`sdk-manager` available on `PATH`. On Linux/macOS, build with Python 3.9+
from an ordinary terminal; no host Python packages or activated virtual
environment are required:

```sh
python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2
```

This builds both development images. The script launches the matching
toolchain, sources the selected SDK's Zephyr environment, and uses that
environment's `west` and build-time Python. It does not install dependencies
or flash boards. Every build is **pristine**, replacing the selected build
directory's previous build outputs.

| Option | Values / default |
|---|---|
| `--ncs-path PATH` | Required initialized SDK workspace |
| `--component` | `easnfw-sensor`, `easnfw-cloud`, `both` (default) |
| `--build-type` | `development` (default), `production`, `debug`, `verification`, `natural` |
| `--signing-key PATH` | Optional ECDSA-P256 PEM key for application signing and matching MCUboot |
| `--static-analysis` | Optional GCC analyzer for project-owned application/shared C sources; off by default |
| `--out-dir-sensor PATH` | Override `fw/easnfw-sensor/build_<build_type>` |
| `--out-dir-cloud PATH` | Override `fw/easnfw-cloud/build_<build_type>` |

Defaults are relative to the repository; supplied relative paths are relative
to the invocation directory. Quote arguments containing spaces, but use build
output paths **without whitespace**: SDK v3.4.2 has unquoted generated compiler
flags for those paths, so the script rejects them before building. Output overrides
must identify new/empty directories or matching prior sysbuild directories;
source trees, unrelated nonempty directories, and overlapping outputs are
rejected.

```sh
python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2 --component easnfw-sensor --build-type debug
python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2 --build-type natural --static-analysis \
  --out-dir-sensor fw/easnfw-sensor/build_natural_analysis \
  --out-dir-cloud fw/easnfw-cloud/build_natural_analysis
```

Analysis excludes SDK and generated C sources, including SDK sources added
directly to the application target. MCUboot and TF-M are also excluded.
Included SDK headers must still be parsed and can contribute diagnostics.
See the [build and analysis workflow](docs/sphinx/source/chapters/developing_easnfw.rst#firmware-build-script).
Analysis builds disable switch-table conversion to avoid a reproduced GCC 14
analyzer false positive; ordinary builds retain their original optimization.

For EASNFW-SENSOR, the helper enables console UART flow control only for
verification and natural images, in both the application and MCUboot. See
the development guide for equivalent direct `west` overlay options.

For direct `west` builds, first launch a configured toolchain terminal;
the [development guide](docs/sphinx/source/chapters/developing_easnfw.rst)
has Linux, macOS and Windows setup details and direct commands.
Confirm the SDK version and inspect the resulting build configuration.
All image types treat compiler warnings as errors by default, including
MCUboot and EASNFW-CLOUD's TF-M secure firmware.

The natural verification images simulate delivery and inject failures: records
may be deleted without a cloud copy. Use disposable data only; see the
[verification guide](docs/sphinx/source/chapters/verification.rst).
They also report thread stack/CPU usage and shared heap/slab usage once per
minute.
The normal images have no real cloud backend. Both applications use MCUboot and
ECDSA-P256 image signing. Use the authorized release key for production, not
the SDK development key; see the development guide for signing and update
artifact constraints.

Before flashing, verify the board, build directory and unique debug-probe ID.
The repository's EASNFW-CLI uses `west flash -d BUILD --no-rebuild --dev-id
ID`; check the installed NCS v3.4.2 runner help before using these options
manually. Do not rely on the first detected probe when multiple boards are
connected. Flash only the matching build:

```sh
west flash -d fw/easnfw-sensor/build_development --no-rebuild --dev-id SENSOR_PROBE_ID
```

```sh
west flash -d fw/easnfw-cloud/build_development --no-rebuild --dev-id CLOUD_PROBE_ID
```

Flashing replaces the selected board's firmware.

## Logging and debugging

Development builds log through the board's USB serial interface. Both
applications use the default INFO log level; `dbg.conf` raises it to DEBUG,
and `prod.conf` disables logging. Verification
EASNFW-SENSOR routes shell output and application logs through the same serial
shell at 115200 baud. Use one terminal at a time on that serial port, or use
EASNFW-CLI as described in the [verification chapter](docs/sphinx/source/chapters/verification.rst).

From EASNFW-SENSOR-SHELL on a verification image, the diagnostic commands
include:

```text
fatal_status
diagnostic_status
diagnostic_context sensor
nvs_status sensor
debug_delivery_test sensor
debug_delivery_status
```

`nvs_status` reports whether the NVS partition mounted; it does not dump NVS
or flash. `debug_delivery_test` queues a synthetic diagnostic and its status
reports simulated delivery only, not a cloud upload. The repository has no
full-flash-dump decoder or validated dump procedure. The watchdog-contract
parser described in the verification guide only interprets protected MCUboot
image metadata; it is not a raw flash-dump decoder.

## Verification and dependencies

The verification chapter covers EASNFW-CLI setup, supported cases, board
preparation, test dependencies and result interpretation. For EASNFW-CLI,
install its Python dependencies and editable package in the configured NCS
environment:

```sh
python -m pip install -r env-cfg/easnfwcli-requirements.txt
python -m pip install -e tools/easnfwcli
```

For documentation, install `env-cfg/docs-requirements.txt` and Java,
and set `PLANTUML_JAR` to an installed PlantUML jar. Then build directly:

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r env-cfg/docs-requirements.txt
export PLANTUML_JAR=/path/to/plantuml.jar
sphinx-build -b html docs/sphinx/source docs/sphinx/build/html
```

The generated site is written to `docs/sphinx/build/html`.
