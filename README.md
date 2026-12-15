# EASNFW

Firmware for the EASN (ecoacoustic sensing node), an ecoacoustic data
acquisition device. EASNFW controls the node hardware to acquire, process and
transmit ecoacoustic data to a cloud platform.

The Sphinx documentation under `docs/sphinx/source` is the authoritative
project documentation. This README is a repository entry point and quick
reference; consult the Sphinx [introduction](docs/sphinx/source/chapters/introduction.rst),
[development chapter](docs/sphinx/source/chapters/developing_easnfw.rst),
[verification chapter](docs/sphinx/source/chapters/verification.rst),
[common requirements](docs/sphinx/source/chapters/easnfw_common_requirements.rst), and
[open-items register](docs/sphinx/source/chapters/open_items.rst) for current
details.

> **Warning:** Normal builds have no cloud backend yet. Records are retained
> locally and firmware updates cannot be discovered. Verification builds use a
> simulated backend and disposable records; no cloud copy is created.

EASNFW is subdivided into two components:

- **EASNFW-SENSOR** — runs on the nRF5340 SoC (nRF5340 Audio DK) and is
  responsible for interfacing with the system sensors, and for processing,
  storing and retrieving the acquired data.
- **EASNFW-CLOUD** — runs on the nRF9151 SiP (nRF9151 SMA DK) and is
  responsible for LTE-M connectivity and cloud communication.

## Repository layout

- `docs/sphinx/source/` — source for requirements, architecture, design,
  verification, and cloud-backend documentation
- `docs/sphinx/build/html/` — locally generated documentation site
- `fw/easnfw-sensor/app/` — nRF5340 Audio DK firmware, including acquisition,
  processing, SD/NVS storage, and the inter-FW link
- `fw/easnfw-cloud/app/` — nRF9151 DK firmware, including LTE-M/cloud-facing
  functionality
- `fw/shared/` — protocol definitions shared by both firmware images
- `tools/easnfwcli/` — EASNFW-CLI for EASNFW-SENSOR-SHELL
- `tools/mic_testbed/` — known-good I2S microphone and SD-card capture example

## Building the documentation

Requirements include Python packages from
`env-cfg/docs-requirements.txt`, Doxygen, Java, and a PlantUML jar referenced
by `PLANTUML_JAR`.

Quick build:

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r env-cfg/docs-requirements.txt
bash build_docs.sh
```

The output is written to `docs/sphinx/build/html`.

## Building the firmware

1. Install the command line version of nRF Connect SDK v3.4.2 as per
   [Installing the nRF Connect
   SDK](https://nrfconnectdocs.nordicsemi.com/ncs/3.4.0/nrf/installation/install_ncs.html).
2. Start the toolchain environment with (also from [Installing the nRF Connect SDK](https://nrfconnectdocs.nordicsemi.com/ncs/latest/nrf/installation/install_ncs.html)):

    **Linux:**

    ```
    nrfutil sdk-manager toolchain launch --ncs-version v3.4.2 --shell

    ```

    **macOS:**

    ```
    nrfutil sdk-manager toolchain launch --ncs-version v3.4.2 --shell
    ```

    **Windows:**

    ```
    nrfutil sdk-manager toolchain launch --ncs-version v3.4.2 --terminal
    ```

3. Run the script to define the required environment variables (assuming the
   default locations were used to install nRF Connect SDK):

    **Linux:**

    ```
    source ~/ncs/v3.4.2/zephyr/zephyr-env.sh

    ```

    **macOS:**

    ```
    source /opt/nordic/ncs/v3.4.2/zephyr/zephyr-env.sh

    ```

    **Windows:**

    ```
    C:\ncs\v3.4.2\zephyr\zephyr-env.cmd
    ```

4. At the root of the repository, build EASNFW-SENSOR with:

    ```
    west build --sysbuild --pristine -b nrf5340_audio_dk/nrf5340/cpuapp fw/easnfw-sensor/app --build-dir fw/easnfw-sensor/app/build
    ```

    and EASNFW-CLOUD with:

    ```
    west build --sysbuild --pristine -b nrf9151dk/nrf9151/ns fw/easnfw-cloud/app --build-dir fw/easnfw-cloud/app/build
    ```

    EASNFW-CLOUD uses the non-secure nRF9151 target because the LTE modem
    library and network date-time service require non-secure execution.

    EASNFW-SENSOR defaults to a development image; EASNFW-CLOUD defaults to a
    non-verification image. To change the configuration, pass a Kconfig
    fragment using `-DEXTRA_CONF_FILE=/path/relative/to/the/application/fragment.conf`.
    For example, EASNFW-SENSOR and EASNFW-CLOUD verification images use
    `verif.conf`. EASNFW-SENSOR image choices are `PROD`, `DEV` (the
    default), `DBG`, and `VERIF`.

Both applications enable MCUboot with ECDSA-P256 image verification and
swap-based rollback. The SDK's development signing key is used by default;
never ship an image built with that key. Keep the production private key outside
the repository and select it at build time, for example:

```sh
west build --sysbuild --pristine -b nrf5340_audio_dk/nrf5340/cpuapp \
  fw/easnfw-sensor/app --build-dir fw/easnfw-sensor/app/build \
  -- -DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=/secure/path/easnfw-signing.pem
```

The EASNFW-CLOUD build uses the same `SB_CONFIG_BOOT_SIGNATURE_KEY_FILE`
override with its nRF9151 non-secure board target. EASNFW-SENSOR confirms the
running image after its local initialization succeeds; EASNFW-CLOUD confirms it
after local initialization and LTE connection setup succeed. Neither waits for
LTE registration or UTC. An unconfirmed candidate is eligible for MCUboot
rollback on a subsequent reset; selected fatal errors can trigger bounded
recovery resets. Initialization-failure rollback was verified on both boards
using isolated candidates with forced startup failures. Automatic update
discovery and download, update authorization, and coordinated rollout remain
unimplemented.

## Running EASNFW-SENSOR MCUboot test cases

Install and run EASNFW-CLI in an activated nRF Connect SDK environment (with
`ZEPHYR_BASE` set, as the requirements file includes the SDK's MCUboot
imgtool requirements), after identifying the EASNFW-SENSOR board's serial port
and debug probe ID:

```sh
python -m pip install -r env-cfg/easnfwcli-requirements.txt
python -m pip install -e tools/easnfwcli
easnfwcli --common-prep --port SENSOR_PORT --device-id SENSOR_SERIAL easnfw-common-req-001-tc-001
```

TC-001 through TC-004 are supported for EASNFW-SENSOR. The first run builds and
flashes the common verification image; subsequent runs can omit
`--common-prep`. Each case prepares its candidate by default. After each case,
EASNFW-CLI checks the running version and restores the retained verification
image if the versions differ or the running version cannot be checked.
Simulated-update cases are available as
`easnfw-cloud-req-007-tc-001` through `easnfw-cloud-req-007-tc-008`; they
require both board IDs, LTE-M and watchdog-enabled verification builds.
See the [verification chapter](docs/sphinx/source/chapters/verification.rst)
for dependencies, stage options, and restoration details.
