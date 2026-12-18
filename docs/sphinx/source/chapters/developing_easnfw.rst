.. _chapter_developing_easnfw:

*****************
Developing EASNFW
*****************

EASNFW uses nRF Connect SDK (NCS) v3.4.2. Install that SDK version and its
toolchain using Nordic Semiconductor's `nRF Connect SDK installation guide`_.
Use the matching SDK version when building or debugging; do not assume that
commands or configuration from another NCS release apply unchanged.

.. _nRF Connect SDK installation guide: https://nrfconnectdocs.nordicsemi.com/ncs/3.4.2/nrf/installation/install_ncs.html

Toolchain Environment
=====================

Launch a terminal configured for NCS v3.4.2. With the default nrfutil SDK
Manager installation, use:

**Linux and macOS:**

.. code-block:: console

   nrfutil sdk-manager toolchain launch --ncs-version v3.4.2 --shell

**Windows:**

.. code-block:: console

   nrfutil sdk-manager toolchain launch --ncs-version v3.4.2 --terminal

If the shell does not set the Zephyr environment automatically, load it from
the SDK installation directory. The default paths are shown below; use the
actual installation path if it differs.

**Linux:**

.. code-block:: console

   source ~/ncs/v3.4.2/zephyr/zephyr-env.sh

**macOS:**

.. code-block:: console

   source /opt/nordic/ncs/v3.4.2/zephyr/zephyr-env.sh

**Windows command prompt:**

.. code-block:: doscon

   call C:\ncs\v3.4.2\zephyr\zephyr-env.cmd

Run firmware commands from the repository root in that configured environment.
The targets are the nRF5340 Audio DK application core and the nRF9151 DK
non-secure image. The latter is required by the modem library and network
date-time service.

Building and Flashing the Firmware
==================================

Both applications enable ``CONFIG_COMPILER_WARNINGS_AS_ERRORS`` in
``prj.conf`` for every image type. The matching ``sysbuild/mcuboot.conf``
fragments enable the same policy for MCUboot; the EASNFW-CLOUD application
setting also propagates to TF-M. Compiler warnings fail the build rather
than being suppressed. This setting does not promote SDK configuration or
deprecation notices from Kconfig/CMake to compiler errors.

.. _firmware_build_script:

Python build entry point (Linux/macOS)
---------------------------------------

Use ``tools/build/build.py`` with Python 3.9 or newer. Install
``nrfutil`` with its ``sdk-manager`` command and the matching SDK/toolchain
beforehand. The script uses only the Python standard library: no host
virtual environment or additional Python requirements are needed.

From an ordinary terminal at the repository root:

.. code-block:: console

   python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2

The required path identifies the initialized SDK workspace containing
``nrf/VERSION``, ``zephyr/zephyr-env.sh`` and ``.west/config``. Its version
metadata selects the matching installed toolchain through ``nrfutil``;
the installation directory does not need to be named after the version.
The script sources that SDK's Zephyr environment and uses the toolchain's
``west`` and build-time Python, not the host interpreter used to start the
script. Dependencies are not installed automatically.

Run the build script's standard-library regression tests from the repository
root with:

.. code-block:: console

   python3 -m unittest discover -s tools/build/tests -p test_build.py

The source-scope regression also configures a small CMake fixture. Run tests
in the SDK toolchain environment to exercise it when CMake/GCC are not
available on the host PATH; it is skipped without CMake and GCC 10 or newer.

.. list-table:: Build options
   :header-rows: 1
   :widths: 30 70

   * - Option
     - Behavior
   * - ``--ncs-path PATH``
     - Required SDK workspace path.
   * - ``--component``
     - ``easnfw-sensor``, ``easnfw-cloud`` or ``both``; default ``both``.
   * - ``--build-type``
     - ``development`` (default), ``production``, ``debug``,
       ``verification`` or ``natural``.
   * - ``--signing-key PATH``
     - Optional ECDSA-P256 PEM signing key, applied consistently to
       application signing and MCUboot's embedded verification key.
   * - ``--static-analysis``
     - Enable GCC analysis for project-owned application/shared C sources;
       disabled by default.
   * - ``--out-dir-sensor PATH``
     - Override ``fw/easnfw-sensor/build_<build_type>``.
   * - ``--out-dir-cloud PATH``
     - Override ``fw/easnfw-cloud/build_<build_type>``.

Development uses the base application configuration. Production, debug,
verification and natural select ``prod.conf``, ``dbg.conf``, ``verif.conf``
and ``natural.conf``, respectively. All five types support both components.
For EASNFW-SENSOR, the helper enables UART0 console hardware flow control in
both the application and MCUboot only for verification and natural images.
Other images omit it so console backpressure cannot hold up boot. This does
not change the separate IFL UART's hardware flow control.

.. code-block:: console

   python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2 --component easnfw-sensor --build-type production
   python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2 --component easnfw-cloud --build-type verification
   python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2 --build-type debug --signing-key /secure/path/release.pem

Every invocation performs a pristine sysbuild, replacing previous build
outputs in the selected directories. This prevents stale configuration
when changing image types, signing keys or analysis mode. Default output
paths are relative to the repository, independent of the current directory.
User-supplied relative paths are relative to the invocation directory;
home-directory expansion is supported. Quote paths containing spaces.
Build output paths cannot contain whitespace: SDK v3.4.2 generates some
unquoted compiler flags for these paths. The script rejects such outputs
before building rather than attempting an SDK patch or silent relocation.
Outputs must be new/empty directories or identifiable prior sysbuild
directories for the matching application. Protected inputs, application
source trees, unrelated nonempty directories and overlapping component
outputs are rejected before either build begins. An output override for
an unselected component is an error.

Builds run sequentially when both components are selected. Failure stops
the invocation with a nonzero exit status. The script does not flash,
reset or recover devices. Use the actual selected output directory for
any subsequent flashing operation. A signing-key override changes which
images the newly built MCUboot accepts; it does not provision devices.
Without an override, existing signing configuration is unchanged, including
the SDK development-key warning. Never use the SDK development key as a
production release key.

Optional GCC static analysis
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Use ``--static-analysis`` with any build type. For example, retain natural
analysis outputs separately from ordinary builds:

.. code-block:: console

   python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2 --build-type natural --static-analysis --out-dir-sensor fw/easnfw-sensor/build_natural_analysis --out-dir-cloud fw/easnfw-cloud/build_natural_analysis

Repeat with ``development``, ``production``, ``debug``, ``verification`` and
``natural`` for the complete ten-configuration matrix. The script enables
``app_EASNFW_GCC_ANALYSIS=ON``; project CMake adds ``-fanalyzer`` only to
project-owned C sources in the application and shared modules, including
the application-side trial-watchdog library. This requires analyzer-enabled
GCC 10 or newer. The compiler warnings-as-errors policy remains enabled,
so analyzer diagnostics can stop a build.

Analyzed sources also receive ``-fno-tree-switch-conversion``.
With the installed GCC 14.3.0, conversion of the verification command switch
to a compiler-generated lookup table produced a spurious out-of-bounds
diagnostic. Recompiling the unchanged source with that conversion disabled
removed the diagnostic. This analysis-only optimization setting does not
disable any warning or change ordinary builds.

SDK and generated C sources are excluded, including SDK sources added
directly to the ``app`` target. Source ownership is checked rather than
assuming every source in that target belongs to the project. MCUboot and
EASNFW-CLOUD's TF-M remain ordinary builds, without analyzer flags.
Check actual compilation commands when reporting coverage.

Included SDK headers still need parsing, and inline definitions used by
application code can contribute analyzer findings. This is not a full SDK
analysis. Static analysis does not prove thread/interrupt synchronization
or real-time I2S/UART behavior, and does not replace requirement-linked tests
or hardware runs. See :ref:`limitation_gcc_analysis` for coverage boundaries.

Direct west builds
------------------

The following commands require the configured toolchain environment
described above; unlike ``tools/build/build.py``, they do not initialize it.

Use sysbuild to include MCUboot. These commands build the default
EASNFW-SENSOR development image and the default non-verification
EASNFW-CLOUD image:

.. code-block:: console

   west build --sysbuild --pristine -b nrf5340_audio_dk/nrf5340/cpuapp fw/easnfw-sensor/app -d fw/easnfw-sensor/app/build
   west build --sysbuild --pristine -b nrf9151dk/nrf9151/ns fw/easnfw-cloud/app -d fw/easnfw-cloud/app/build

Select an EASNFW-SENSOR image explicitly by setting ``EXTRA_CONF_FILE``:

**Production:**

.. code-block:: console

   west build --sysbuild --pristine -b nrf5340_audio_dk/nrf5340/cpuapp fw/easnfw-sensor/app -d fw/easnfw-sensor/app/build -- -DEXTRA_CONF_FILE=prod.conf

**Debug:**

.. code-block:: console

   west build --sysbuild --pristine -b nrf5340_audio_dk/nrf5340/cpuapp fw/easnfw-sensor/app -d fw/easnfw-sensor/app/build -- -DEXTRA_CONF_FILE=dbg.conf

**Verification:**

.. code-block:: console

   west build --sysbuild --pristine -b nrf5340_audio_dk/nrf5340/cpuapp fw/easnfw-sensor/app -d fw/easnfw-sensor/app/build -- -DEXTRA_CONF_FILE=verif.conf -Dapp_EXTRA_DTC_OVERLAY_FILE="$PWD/fw/easnfw-sensor/app/console-flow-control.overlay" -Dmcuboot_EXTRA_DTC_OVERLAY_FILE="$PWD/fw/easnfw-sensor/app/console-flow-control.overlay"

For a direct EASNFW-SENSOR natural build, substitute ``natural.conf`` and
retain both overlay options. The absolute overlay path is needed for each
sysbuild image; ``$PWD`` above assumes the repository root. Direct
development, debug and production builds do not pass these options.
Without them, direct verification builds also omit console flow control.

Both applications default to development images and support ``prod.conf``,
``dbg.conf``, ``verif.conf`` and ``natural.conf``. For example, build the
EASNFW-CLOUD natural verification image with:

.. code-block:: console

   west build --sysbuild --pristine -b nrf9151dk/nrf9151/ns fw/easnfw-cloud/app -d fw/easnfw-cloud/app/build -- -DEXTRA_CONF_FILE=natural.conf

Natural verification simulates delivery and can delete records without a
cloud copy. Use only disposable data and follow
:ref:`natural_verification_images`.

Build examples identify the current app paths and board targets; verify the
selected NCS environment and resulting build configuration before relying on
them.

Flashing overwrites firmware on the selected device. Identify both the build
directory and the unique debug-probe ID before flashing. EASNFW-CLI's current
flashing implementation passes ``--dev-id`` to west; a manual command using
the same pattern is:

.. code-block:: console

   west flash -d fw/easnfw-sensor/app/build --no-rebuild --dev-id SENSOR_PROBE_ID

Use the EASNFW-CLOUD build directory and its own probe ID for that board. Check
the installed NCS v3.4.2 ``west flash`` and runner help to confirm that the
selected runner accepts the option and that the ID identifies the intended
board. Do not rely on the first detected probe when multiple boards are
connected; do not flash if target identity is ambiguous. A serial-port name
alone does not identify a debug probe.

Building the Documentation
==========================

Install the Python packages pinned in ``env-cfg/docs-requirements.txt``. The
build also requires Java and a PlantUML jar; set ``PLANTUML_JAR`` to
that jar's path. Run Sphinx directly from the repository root; the generated
site is written to ``docs/sphinx/build/html``.

**Linux and macOS:**

.. code-block:: console

   python3 -m venv .venv
   source .venv/bin/activate
   python -m pip install -r env-cfg/docs-requirements.txt
   export PLANTUML_JAR=/path/to/plantuml.jar
   sphinx-build -b html docs/sphinx/source docs/sphinx/build/html

**Windows command prompt:**

.. code-block:: doscon

   py -m venv .venv
   .venv\Scripts\activate.bat
   python -m pip install -r env-cfg\docs-requirements.txt
   set PLANTUML_JAR=C:\path\to\plantuml.jar
   sphinx-build -b html docs\sphinx\source docs\sphinx\build\html

Working with AI Agents
======================

In Visual Studio Code, open the repository root and install GitHub Copilot,
Copilot Chat, and the nRF Connect for VS Code extension if those tools are part
of the workflow. Use Copilot Chat with the repository's ``AGENTS.md``
instructions enabled. Follow the extension's version-matched setup guidance
and select NCS v3.4.2.

The optional nRF Connect MCP integration is distinct from the VS Code
extension. When available in the agent host, it can provide SDK, build,
connected-board, flash and serial-output operations. The Nordic Semiconductor
MCP server is a separate optional integration for Nordic/Zephyr documentation,
Kconfig lookup and workflow guidance. Configure either using the host's
documented MCP setup; do not assume they are enabled or add machine-specific
server configuration to the repository.

Board identifiers are local hardware information. If needed for local board
selection, keep the workspace's ``agents/boards_info.txt`` file local and
untracked; its exact path is ignored by Git. Do not add its contents to source
control, prompts, or shared agent logs. Before authorizing any agent to flash,
review the board, build directory and probe ID in the proposed operation.
Never provide signing keys or other secrets to an agent.

Releasing EASNFW
================

.. _releasing_easnfw:

Image Signing
-------------

Both applications use MCUboot with ECDSA-P256 image verification and
swap-based rollback. The SDK development key is selected by default and is not
suitable for release. Keep the production private key in a controlled,
access-restricted location outside the repository. Supply it when configuring
the sysbuild; for example, for EASNFW-SENSOR:

.. code-block:: console

   west build --sysbuild --pristine -b nrf5340_audio_dk/nrf5340/cpuapp fw/easnfw-sensor/app -d fw/easnfw-sensor/app/build -- -DEXTRA_CONF_FILE=prod.conf -DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=/secure/path/easnfw-signing.pem

Apply the same ``SB_CONFIG_BOOT_SIGNATURE_KEY_FILE`` override to the
EASNFW-CLOUD non-verification build (which has no ``prod.conf``). Never
check in or distribute the private key, and do not ship images signed with
the SDK development key.

The sysbuild output includes the signed MCUboot image
``app/zephyr/zephyr.signed.bin``. EASNFW-CLI's verification candidate builder
uses that signed output for its candidate ``.bin`` files; for EASNFW-CLOUD,
the signing input is the combined TF-M/application image
``tfm_merged.hex``, not application-only ``zephyr.bin``. This describes the
current verification tooling, not a standardized production OTA package or
release pipeline.

Update and Release Outline
--------------------------

This is a release outline, not a description of an established automated
release pipeline:

#. Select and review the production configuration for each firmware component.
#. Build both images with the authorized release key in the approved signing
   environment. Verify the signed MCUboot artifacts with the version-matched
   SDK tooling and record their identities.
#. For any trial-watchdog-enabled image, confirm that the installed/rollback
   image and candidate use compatible watchdog settings. Each image declares
   its component and watchdog timeout in a protected MCUboot TLV; the receiver
   checks those declarations before requesting a trial. The check does not
   authenticate the image by itself, so trusted MCUboot signature verification
   and signing-key custody remain essential.
#. Run automated tests and board verification against the relevant requirements
   and test cases; record source revision, SDK/toolchain, configuration,
   artifact identities and results.
#. Distribute only through an approved release channel and retain the signing
   key separately under the applicable key-management policy.

EASNFW includes device-side update receiver, staging, trial and coordinator
logic. Verification builds exercise offer/discovery and block transfer through
a simulated source held in RAM; their coordinator and mock update source do
not contact a cloud service. The normal EASNFW-CLOUD build has no real update
source/backend, and the cloud payload backend is unavailable. Thus the
verification implementation does not provide production cloud discovery,
download, authorization, a deployed package format, or fleet rollout.

For simulated-update verification cases, EASNFW-CLI builds watchdog-enabled
trial images for both firmware components with matching declarations. The
currently running image that becomes the rollback image must also be
compatible; the separate retained verification build used for restoration is
not the trial image. A mismatched timeout, channels, sleep/debug configuration
or image declaration can prevent boot or cause repeated resets. See
:ref:`experimental_automatic_update` for the implemented mock/coordinator
behavior and its limitations.

Verification
============

See :ref:`easnfw_cli_usage` for the EASNFW-CLI environment, board cases,
preparation, output and restoration; :ref:`native_test_usage` for host tests;
and :ref:`board_fault_injection` for the board fault model. The
:doc:`verification` chapter also documents EASNFW-SENSOR-SHELL commands.
It describes :ref:`special_verification_commands` for on-demand WAV capture
and external power profiling on verification builds.
EASNFW-CLI uses ``env-cfg/easnfwcli-requirements.txt`` and the version-matched
SDK's MCUboot imgtool requirements. Cases that flash hardware require the
correct probe IDs and may replace firmware; read the preparation and
restoration notes before running them.

Debugging EASNFW
================

EASNFW-SENSOR and EASNFW-CLOUD development builds enable UART logging at the
default INFO level. The EASNFW-SENSOR ``dbg.conf`` raises the default level to
DEBUG, while ``prod.conf`` disables logging. Logs are exposed through the
boards' USB serial interfaces. On EASNFW-SENSOR verification builds,
EASNFW-SENSOR-SHELL and application logs share one serial port at 115200 baud;
the shell backend routes logs through the shell to avoid competing UART
writers. Do not open the same serial port concurrently in a terminal and
EASNFW-CLI. Verification logs can be noisy, and raising the log level can
increase the chance of losing output; see the logging precautions in
:doc:`verification`.

The verification shell provides these local diagnostic commands:

.. code-block:: console

   fatal_status
   diagnostic_status
   diagnostic_context sensor
   nvs_status sensor

``fatal_status`` reports the current boot's latched fatal error.
``diagnostic_status`` reads the last validated local fatal snapshot.
``diagnostic_context`` reports current context (use the component argument
documented in :doc:`verification` to query EASNFW-CLOUD or the peer).
``nvs_status`` reports whether the selected firmware mounted its NVS
partition; it is not an NVS or flash dump.

The verification-only ``debug_delivery_test FW`` queues a synthetic
diagnostic, and ``debug_delivery_status`` reports the simulated acknowledgment
for that boot. This exercises the local aggregation and mock delivery path; it
does not upload a real diagnostic to a cloud service. See the verification
chapter for the complete commands and response semantics.

There is no full-flash-dump capture procedure or raw-dump decoder in this
repository, and neither has been validated for these boards. The watchdog
parser described in :doc:`verification` recognizes a protected MCUboot TLV in
an image; it is not a decoder for a raw full-flash dump. Do not treat
``nvs_status`` or the diagnostic commands as a substitute for one.
