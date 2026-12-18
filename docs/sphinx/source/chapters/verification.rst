************
Verification
************

Verification Approaches
=======================

The :doc:`test_cases` chapter identifies each requirement-based case as either:

* **Board:** runs the firmware on the target hardware. EASNFW-CLI can automate
  interactions through EASNFW-SENSOR-SHELL and, where needed, IFL. Such cases
  exercise the hardware and firmware paths described in the case; simulated
  faults or backends do not establish the behavior of the real counterpart.
* **Native:** runs firmware code on the host using Zephyr's ``native_sim``
  target, with simulated hardware or substituted dependencies. Native cases
  can exercise internal states and failures that are difficult to reproduce on
  hardware, but do not validate physical devices or signal quality.

EASNFW-CLI's own Python unit tests are a third kind of test: they test the
tool's orchestration and response handling with test doubles, rather than
testing a board. EASNFW-CLI runs board cases, not the native cases.
After installing its dependencies as described below, run its unit tests from
the repository root with::

   python -m unittest discover -s tools/easnfwcli -p 'test_*.py'

The unit tests deliberately exercise failure reporting, so error messages in
their output do not by themselves indicate a failed test run.

.. _natural_verification_images:

Natural Verification Images
===========================

Build both applications with ``--build-type natural`` using the build helper,
or follow the direct ``west`` overlay instructions in
:doc:`developing_easnfw`. These images use debug logging and normal
automatic acquisition and delivery, without EASNFW-SENSOR-SHELL or automatic
firmware updates. EASNFW-CLOUD simulates the delivery backend and injects
transmission failures; no actual cloud delivery is exercised.
The kernel and particularly chatty storage and audio drivers are limited to
INFO to reduce serial log loss during acquisition.

For each valid online delivery attempt, the simulated backend selects a
failure with approximately 10% probability. A selected attempt fails once,
either before or after processing a begin, data block or finish operation.
The operation is chosen over the remaining payload byte positions plus the
begin and finish boundaries, so large records do not incur a failure
decision for every block. Repeated begins before progress retain the same
decision; a resumed attempt after progress gets a new decision. Cancellation
is not injected. A post-processing failure models an ambiguous acknowledgment
at the backend interface: it returns a temporary error, rather than physically
dropping an IFL response or reproducing a network timeout.

.. warning::

   Simulated acknowledgment allows product records to be deleted even though
   no cloud copy exists. Use only disposable data.

For acquisition and IFL observations, capture each board's USB serial output
separately at 115200 baud. Identify each port by its USB device identity, not
just a potentially changing ``/dev/ttyACM`` number. For example, with pyserial
installed, run each command in its own terminal, replacing the port and log
path as appropriate::

   python -m serial.tools.miniterm SENSOR_PORT 115200 --raw | tee sensor.log
   python -m serial.tools.miniterm CLOUD_PORT 115200 --raw | tee cloud.log

Start capture before resetting the boards, keep both captures running for the
whole observation, and exit each terminal with Ctrl+]. Keep the firmware
versions, effective configuration, board identities, reset times and both
complete logs with the results. Only one program can reliably consume each
port at a time.

``ACQUISITION_START`` reports a sequence number, monotonic milliseconds and
record ID after the audio device starts. Subtract successive timestamps on the
same boot to measure start-to-start periods. ``ACQUISITION_COMPLETE`` reports
the record ID, audio byte count and monotonic milliseconds after the record
has been committed and closed successfully. ``IFL_RX`` reports a boot ID,
report sequence, monotonic time, cumulative queue high-water mark, queue
drops and receive-loss events. The counters reset at UART initialization;
loss events include UART restarts, not only queue drops. A zero high-water
mark can occur when received chunks are handed directly to a waiting consumer.
``CONNECTIVITY`` and ``CLOUD_STATUS`` report changes observed while polling
EASNFW-CLOUD readiness, using ``cloud_connectivity_state`` and
``ifl_utc_source`` values. Brief transitions between polls may be
missed; EASNFW-SENSOR stops polling after readiness is reached.
``RECORD_DELIVERY_START`` identifies each product-record delivery attempt.
Full-record validation and new delivery attempts defer while a record writer
is active, preventing SD reads from blocking the audio consumer. The delivery
worker retries after the configured polling interval; expected storage-busy
deferrals are debug messages rather than errors.
EASNFW-SENSOR logs ``RESET_CAUSE`` using Zephyr's hardware reset-cause flags.
The flags are not cleared by this log and can accumulate across resets; they
are evidence to interpret with the boot history, not a per-boot diagnosis.
Sequence gaps, reported logger drops, missing boot output, or incomplete
capture invalidate affected measurements. Serial transport and host-side loss
are not always detectable; retain the raw logs and do not infer zero loss
solely from the absence of a warning.

The normal track duration and inter-track interval remain unchanged. A
shortened-interval build is suitable only for a smoke check, not for measuring
normal acquisition timing. See :ref:`limitation_acquisition_scheduling` and
:ref:`limitation_ifl_rx_queue`; the longer validation and its acceptance
criteria remain to be defined.

Resource Usage
--------------

Both natural verification images include the shared resource monitor
(``fw/shared/resource_monitor/resource_monitor.c``). Its lowest-priority
application thread waits 60 seconds before the first report and between
subsequent reports. Each ``RESOURCE_REPORT`` includes a sequence number and
monotonic milliseconds. It uses Zephyr's thread analyzer with interrupts
unlocked during stack scans; only short heap-counter snapshots mask
interrupts. Output uses the normal deferred logger, not an additional shell
or per-block logging.

Each report includes:

* Thread names, stack size, estimated peak stack use and remaining untouched
  stack space, including SDK workers and the reporting thread. Project-owned
  runtime-created workers are named through
  ``resource_monitor_name_thread()``. Threads that have already exited
  are not included.
* Per-thread cumulative CPU utilization and execution cycles from Zephyr's
  thread runtime statistics, plus the interrupt-stack high-water mark.
  CPU percentages are since statistics began, not the last minute's load;
  interrupt-stack entries do not have a meaningful thread CPU percentage.
* ``RESOURCE_HEAP`` allocated, free and peak-allocated bytes for each
  registered Zephyr ``sys_heap``, including the libc allocator and configured
  kernel heaps. An image without a kernel system heap does not gain one just
  for monitoring. The registry holds 16 heaps; a full registry produces a
  warning because additional heaps might be omitted.
* ``RESOURCE_SLAB`` block size, allocated, free and peak-allocated bytes for
  each statically defined memory slab, including the EASNFW-SENSOR audio RX
  buffers.

Heap and slab ``id`` fields are addresses, not thread identities. Resolve them
against the exact application's ``zephyr.elf`` symbol table, for example
with ``arm-zephyr-eabi-nm -an zephyr.elf``. Allocator accounting can include
alignment and metadata overhead. Stack and pool peaks are retained rather
than reset after each report. Stack fill-pattern scans estimate high-water
usage, not the instantaneous stack pointer, and are not an overflow proof.

Heaps are shared: these APIs do not attribute live allocations to individual
threads. Reports do not cover every static buffer, arbitrary dynamically
created slab, modem-internal memory or TF-M memory, and free heap bytes do not
establish the largest contiguous allocation available. Resource tracking,
stack initialization, context-switch accounting and serial output add
verification overhead; these are diagnostic observations rather than
production timing or memory guarantees.

.. _native_test_usage:

Running Native Tests
====================

The following commands use Linux and nRF Connect SDK v3.4.2 with its
toolchain, Zephyr environment and ``west`` available. See
:ref:`section_easnfwcli_usage_set_up_env` for toolchain setup. ``native_sim``
requires a supported native host toolchain; these commands have not been
validated on Windows or macOS.

From the repository root in the activated toolchain shell, choose a build
directory outside the repository and save the repository path::

   REPO="$PWD"
   BUILD_ROOT="$HOME/easnfw-native-builds"
   mkdir -p "$BUILD_ROOT"
   cd "$ZEPHYR_BASE/.."
   west build --no-sysbuild -b native_sim/native/64 \
     -s "$REPO/fw/shared/initialization/tests" -d "$BUILD_ROOT/initialization"
   (cd "$BUILD_ROOT/initialization" && ./zephyr/zephyr.exe -flash_in_ram)

The executable returns a nonzero status on test failure and prints
``PROJECT EXECUTION SUCCESSFUL`` when the suite passes. Error-level logs can
be expected when tests deliberately inject failures. The initialization suite
uses simulated flash: ``-flash_in_ram`` starts it erased on every run. Without
this option the simulator may create or reuse ``flash.bin`` in its current
working directory, causing tests to affect one another. Do not point it at
firmware images or other data.

To run another suite, substitute its source and build directory in the same
``west build`` command. Run its ``zephyr/zephyr.exe`` from its build directory.
The other suites below do not need ``-flash_in_ram``; options depend on the
drivers enabled by each executable.

.. list-table:: Native suite source directories
   :header-rows: 1

   * - Suite
     - Source directory relative to the repository root
   * - Initialization, IFL, storage, receiver and sensor interfaces
     - ``fw/shared/initialization/tests``
   * - Error handling
     - ``fw/shared/error_handling/tests``
   * - Record storage and acquisition
     - ``fw/easnfw-sensor/app/tests/record_store``
   * - Periodic acquisition
     - ``fw/easnfw-sensor/app/tests/periodic``
   * - Debug delivery
     - ``fw/easnfw-cloud/app/tests/debug``
   * - Update service
     - ``fw/easnfw-cloud/app/tests/update_service``
   * - Update activation
     - ``fw/easnfw-cloud/app/tests/update_activation``

For example, build and run the error-handling suite::

   west build --no-sysbuild -b native_sim/native/64 \
     -s "$REPO/fw/shared/error_handling/tests" -d "$BUILD_ROOT/error-handling"
   (cd "$BUILD_ROOT/error-handling" && ./zephyr/zephyr.exe)

Use the native executable's ``-test`` option to select a named test. For
example, the secondary-slot case is::

   (cd "$BUILD_ROOT/initialization" && ./zephyr/zephyr.exe -flash_in_ram \
     -test=fw_upgrade::test_pending_and_unconfirmed_images_preserve_secondary_slot)

For the two nonfatal logging cases, build the error-handling suite as above
and run::

   (cd "$BUILD_ROOT/error-handling" && ./zephyr/zephyr.exe \
     -test=error_handling::test_yx_nonfatal_error_is_logged)

Running one selected test does not run other tests in the suite. Check the
individual test result as well as the final result.

For :ref:`easnfw_cloud_req_002_tc_004`, the default initialization build
injects a modem timeout, a retryable update-deferred result, and then success.
The terminal-failure fixture is selected through a test-only Kconfig value.
For example::

   west build --no-sysbuild -b native_sim/native/64 \
     -s "$REPO/fw/shared/initialization/tests" -d "$BUILD_ROOT/modem-terminal" \
     -- -DCONFIG_EASNFW_TEST_MODEM_INIT_ERROR=-5
   (cd "$BUILD_ROOT/modem-terminal" && ./zephyr/zephyr.exe -flash_in_ram \
     -test=cloud_connectivity::test_modem_init_terminal_failure)

Repeat with ``-1``, ``-22`` and ``-1234`` in place of ``-5`` to cover
already-initialized, invalid-configuration and unexpected results. These
values refer to the Nordic error definitions in SDK v3.4.2, not host
``errno`` values. In the default build the terminal-failure test is skipped;
in a terminal build the successful-startup test is skipped. These fixtures
do not initialize a physical modem or exercise application upgrades.
To check the deliberate verification-image failure hook as well, repeat the
``-5`` build with ``-DCONFIG_EASNFW_VERIF_FAIL_MODEM_INIT=y`` and run the same
terminal test. Set that option back to ``n`` before testing other modem
results in the same build directory.

Two additional IFL codec and parser tests are ordinary host C programs, not
Zephyr suites. With a C11 compiler available, build and run them using the
same ``REPO`` and ``BUILD_ROOT`` variables::

   cc -std=c11 -Wall -Wextra -Werror \
     "$REPO/fw/shared/ifl/ifl.c" "$REPO/fw/shared/ifl/tests/ifl_codec_test.c" \
     -o "$BUILD_ROOT/ifl_codec_test"
   "$BUILD_ROOT/ifl_codec_test"
   cc -std=c11 -Wall -Wextra -Werror \
     "$REPO/fw/shared/ifl/ifl.c" "$REPO/fw/shared/ifl/ifl_parser.c" \
     "$REPO/fw/shared/ifl/tests/ifl_parser_test.c" -o "$BUILD_ROOT/ifl_parser_test"
   "$BUILD_ROOT/ifl_parser_test"

.. _board_fault_injection:

Board Fault Injection
=====================

Verification images expose controlled injection through EASNFW-SENSOR-SHELL
and, for EASNFW-CLOUD, IFL. EASNFW-CLI uses these controls where appropriate
to exercise production paths and observe their results. For example,
``ifl_fault`` discards selected replies after parsing, ``ifl_chunk_fault``
forces one receive chunk down the queue-full loss path, and ``ifl_uart_event``
simulates some UART events while the disabled event restarts actual reception.
These controls do not reproduce an electrical link fault or sustained queue
pressure.

The fatal-error controls exercise error-handling paths using isolated
verification NVS entries rather than product diagnostic and reset-history
entries. A recovery-reset injection can reset the target; a non-reset fatal
injection can latch acquisition stop until reset. Inspect test status before
retrying or clearing an uncertain injection. Some update cases instead use
separately built candidates that inject an initialization failure. See the
individual commands and cases below for required firmware, cleanup and
limitations. A successful simulated delivery is not a cloud copy.

Verification Infrastructure
===========================

On verification builds, EASNFW-SENSOR exposes a Unix-like shell using the
serial backend through UART at 115200 baud and routes application logs to that
shell. The shell is accessed using nRF5340 Audio DK's USB interface, which
integrates a USB-to-serial adapter, which in turn allows communicating with the
shell through UART. The shell exposed by EASNFW-SENSOR, denominated
EASNFW-SENSOR-SHELL, exposes a set of commands used to exchange data with
EASNFW-SENSOR and trigger specific code paths of the application.
EASNFW-CLI terminates commands with a carriage return.

EASNFW-CLI is a PC command-line tool that acts as a bridge between the user and
EASNFW-SENSOR-SHELL, orchestrating the execution of test cases and other tasks
that require interaction with EASNFW-SENSOR.

.. warning::

   The EASNFW-CLOUD simulated-delivery IFL endpoint is present only in
   instrumented and natural verification builds. Instrumented verification
   images do not automatically deliver product records; their cases use
   disposable records. Natural verification images do automatically deliver
   product records. The endpoint accepts bounded blocks only while LTE-M is
   registered and acknowledges a complete stream after checking its CRC32.
   The endpoint keeps its state and latest block in RAM, does not retain a
   complete payload and does not send it to a cloud platform. Its acknowledgment
   is not evidence of a real cloud copy. The native tests use the same endpoint
   implementation. Normal builds have no backend and retain product records.

The Nordic date-time library may query the SDK's public NTP servers
``ntp.uio.no`` and ``time.google.com`` over LTE-M when cellular time is
unavailable. These queries are not part of the simulated cloud backend.

The intended typical interaction between EASNFW-CLI and EASNFW-SENSOR-SHELL
flows as follows.

#. EASNFW-CLI issues a command to EASNFW-SENSOR-SHELL.
#. EASNFW-SENSOR-SHELL executes the command.
#. EASNFW-SENSOR-SHELL responds to EASNFW-CLI by printing the response.
#. EASNFW-SENSOR-SHELL prints the shell prompt to indicate to EASNFW-CLI that
   it is ready to receive a new command.

In some cases, EASNFW-SENSOR-SHELL's response may not contain the information
EASNFW-CLI is interested in, and EASNFW-CLI will need to search for it in
EASNFW-SENSOR's logs of relevant events. EASNFW-SENSOR's logs that EASNFW-CLI
depends on follow a pre-defined format to facilitate that task and avoid
having such logs modified, moved or removed accidentally:

``EASNFW-CLI:EVT:BEGIN EVTNAME=<event_name> [EVTDATA=<data>] EASNFW-CLI:EVT:END``,

where:

* ``<event_name>``: human-readable name for the event.
* ``<data>``: optional field containing relevant event data.

Similarly, EASNFW-SENSOR-SHELL's responses follow a pre-defined format:

``EASNFW-CLI:RSP:BEGIN CMD=<command> STATUS=<status> [RSPDATA=<data>] EASNFW-CLI:RSP:END``,

where:

* ``<command>``: command being responded to, i.e. what was actually typed in to
  EASNFW_SENSOR-SHELL with arguments stripped out (e.g. if ``print_fw_ver sensor``
  is entered in the shell, ``<command>`` is set to ``print_fw_ver``).
* ``<status>``: ``0`` on success, ``1`` on failure.
* ``<data>``: optional data returned by the command.

.. note::

   Because EASNFW-CLI depends on specific events in EASNFW-SENSOR's logs, some
   precautions should be taken to avoid losing important logs. With that in
   mind, the following is a list of design considerations to allow for the
   correct functioning of EASNFW-CLI.

   * On verification builds, the log buffer should be configured with a large
     size and the maximal log level should be "INFO".
   * Logs with verbosity equal or higher than the default log level should be
     avoided in places of the code that are subject to being executed
     repeatedly in a very short period of time. That may not always be
     possible, hence "should be avoided".
   * If a higher verbosity is needed to debug a given issue, the verification
     image may be temporarily compiled with the maximal log level and the log
     level of the relevant modules and subsystems set to "DEBUG", keeping in
     mind that this increases the risk of losing important logs.

.. _easnfw_cli_usage:

EASNFW-CLI Usage
----------------

.. _section_easnfwcli_usage_set_up_env:

Setting Up the Environment
^^^^^^^^^^^^^^^^^^^^^^^^^^

The following instructions assume you have already installed ncs and the
respective toolchain as described in :ref:`chapter_developing_easnfw`.

#. Launch the ncs toolchain.

   On Linux and macOS::
   
      nrfutil sdk-manager toolchain launch --ncs-version v3.4.2 --shell
   
   On Windows::
   
      nrfutil sdk-manager toolchain launch --ncs-version v3.4.2 --terminal

#. Define the required environment variables:

   #. Navigate to the directory where the target version of ``ncs`` lives
      (defaults to ``~/ncs/v3.4.2`` on Linux, ``/opt/nordic/ncs/v3.4.2`` on
      macOS and ``C:/ncs/v3.4.2`` on Windows)
   #. Run the environment variables definition script.

      On Linux and macOS::

         source zephyr/zephyr-env.sh
      
      On Windows::

         zephyr\zephyr-env.cmd

      These instructions are also specified on ``ncs`` installation guide's
      `Set up the command-line build environment`_.

.. _Set up the command-line build environment: https://nrfconnectdocs.nordicsemi.com/ncs/3.4.2/nrf/installation/install_ncs.html#set-up-the-command-line-build-environment

#. Install EASNFW-CLI's Python dependencies and EASNFW-CLI itself::

      python -m pip install -r env-cfg/easnfwcli-requirements.txt
      python -m pip install -e tools/easnfwcli
      python -m pip install -r ${ZEPHYR_BASE}/../bootloader/mcuboot/scripts/requirements.txt

Running Test Cases
^^^^^^^^^^^^^^^^^^

To use EASNFW-CLI, from the repository root:

#. activate the ncs toolchain shell/terminal environment, where EASNFW-CLI and
   its dependencies are expected to have been installed;
#. define the required environment variables as indicated in
   :ref:`section_easnfwcli_usage_set_up_env`;
#. run the target test case with::

      easnfwcli case [COMMON-OPTIONS] [CASE-SPECIFIC-OPTIONS] CASE

   If it is the first time you are running a test case with ``easnfwcli``, or if
   there has been changes to the verification image of EASNFW-SENSOR, use
   ``--common-prep`` to properly build/flash the verification image and store the
   build output somewhere it can be used when firmware restoration is needed.

The ``case`` subcommand is required; the previous invocation without it is no
longer supported. For on-demand capture and profiling, see
:ref:`special_verification_commands`.

Currently supported ``CASE`` values:

* ``easnfw-common-req-001-tc-001`` (:ref:`easnfw_common_req_001_tc_001`)
* ``easnfw-common-req-001-tc-002`` (:ref:`easnfw_common_req_001_tc_002`)
* ``easnfw-common-req-001-tc-003`` (:ref:`easnfw_common_req_001_tc_003`)
* ``easnfw-common-req-001-tc-004`` (:ref:`easnfw_common_req_001_tc_004`)
* ``easnfw-common-req-001-tc-005`` through ``easnfw-common-req-001-tc-008``
  (:ref:`easnfw_common_req_001_tc_005` to :ref:`easnfw_common_req_001_tc_008`,
  EASNFW-CLOUD counterparts)
* ``all``: runs EASNFW-SENSOR cases 001 through 004 using the passed ``COMMON-OPTIONS`` for all of
  them, except for ``--common-prep``, which is only used on the first test case
  run. ``CASE-SPECIFIC-OPTIONS`` cannot be used with ``all``.
* ``all-cloud``: runs EASNFW-CLOUD cases 005 through 008 with the same option
  handling as ``all``.
* ``easnfw-common-req-024-tc-001`` through ``easnfw-common-req-024-tc-004``:
  :ref:`startup-failure rollback and healthy confirmation cases
  <easnfw_common_req_024_test_cases>` for each firmware.
  Their failure candidates enable ``CONFIG_EASNFW_VERIF_FAIL_READINESS_START``
  or ``CONFIG_EASNFW_VERIF_FAIL_MODEM_INIT`` respectively; these options depend
  on verification instrumentation.
* ``easnfw-cloud-req-007-tc-001`` through ``easnfw-cloud-req-007-tc-008``:
  the :ref:`simulated-update cases <easnfw_cloud_req_007_test_cases>`.
* The implemented non-MCUboot common, EASNFW-SENSOR and EASNFW-CLOUD
  board cases in :doc:`test_cases`. The native-only cases are run by their
  respective native test suites, not EASNFW-CLI.
* ``all-requirements``: runs the non-MCUboot cases; it does not run the
  image-installation cases above.
* ``ifl-faults``: exercises and checks reply loss, retry exhaustion, receive
  chunk loss and subsequent communication on both firmwares.

``COMMON-OPTIONS``:

* ``--port PORT``: EASNFW-SENSOR-SHELL serial port. If omitted, the EASNFW-CLI
  selects the port automatically if exactly one serial port is detected.
* ``--timeout SECONDS``: per-operation timeout, i.e. how long EASNFW-CLI waits
  for a response, prompt or event from EASNFW-SENSOR or EASNFW-SENSOR-SHELL;
  defaults to 30 seconds for EASNFW-SENSOR MCUboot cases and 120 seconds for
  EASNFW-CLOUD MCUboot and non-MCUboot cases.
* ``--device-id ID``: debug probe serial number for EASNFW-SENSOR. Required
  when flashing; verify that it and ``--port`` identify the same EASNFW-SENSOR
  board.
* ``--cloud-device-id ID``: debug probe serial number for EASNFW-CLOUD.
  Required for EASNFW-CLOUD preparation or MCUboot post-execution; verify the
  board identity before flashing. Also required for the debug-probe pin reset
  in :ref:`easnfw_common_req_014_tc_001`.
* ``--common-prep``: build and flash the selected firmware's common verification
  image before the case. For non-MCUboot cases it builds and flashes both
  verification images and requires both device IDs. The simulated-update
  cases additionally build and flash both watchdog-enabled update images.
  This is not run by default. For a suite, it runs only before the first case.
* ``--skip-case-prep``: skip the case-specific preparation stage. Non-MCUboot
  cases have no case-specific preparation.
* ``--skip-post``: skip the selected firmware's post-execution version check
  and restoration.

The common preparation stage retains its sysbuild output in
``tools/easnfwcli/build/sensor/`` or ``tools/easnfwcli/build/cloud/``. The
selected build must already exist or be created
using ``--common-prep`` for post-execution and for automatic candidate-image
generation. Each case normally runs its own preparation stage before execution.
Case-specific preparation is described in the test cases themselves, e.g.
:ref:`easnfw_common_req_001_tc_001_tb_prep`. Afterwards, even if execution fails,
the common post-execution stage checks the selected firmware's running version and
warns if its ``EXTRAVERSION`` is not ``official``. It skips restoration if the
version matches the retained build; otherwise, it flashes the retained build
and verifies the restored version. A failed version check does not prevent an
attempt to restore. This relies on versions uniquely identifying builds;
matching versions alone do not prove that the images are identical. Flashing
modifies the selected board's firmware. EASNFW-CLOUD cases also require a
working IFL connection and an EASNFW-SENSOR verification image. The
EASNFW-CLOUD REQ-001 cases have been verified end-to-end on hardware.

Non-MCUboot cases use the versions in both retained verification builds as
their expected versions. They reset EASNFW-SENSOR before each case and check
the selected firmware's version afterward, warning if it is not official.
They do not restore images because they do not install candidate images.
The pin-reset case uses ``nrfutil device reset --reset-kind RESET_PIN``; the
probe and board must support that operation.

The simulated-update cases require both probe IDs unless post-execution is
skipped. They use LTE-M, stream through the simulated source and build
watchdog-compatible candidates. Their post-execution stage flashes both
retained official verification builds even if the versions appear unchanged,
then verifies both versions. This is necessary because the update-test and
retained official builds can have the same version. ``--skip-post`` leaves the test
firmware installed. After an attempt resolves and the worker becomes idle, a
case clears its own simulated offer if it is still present. An unrelated or
unfinished offer is not cleared automatically.

``CASE-SPECIFIC-OPTIONS``:

.. note::

   ``CASE-SPECIFIC-OPTIONS`` cannot be used if ``CASE`` is ``all`` or
   ``all-cloud`` or ``all-requirements``. Image options only apply to
   individual MCUboot and simulated-update cases.

* ``--image PATH``: use this candidate image instead
  of the case's default image. Case preparation checks that a supplied image
  exists but does not overwrite it. The default generated image is stored at
  ``tools/easnfwcli/build/candidates/<CASE>.bin``. Supported on test cases:

   * ``easnfw-common-req-001-tc-001`` (:ref:`easnfw_common_req_001_tc_001`)
   * ``easnfw-common-req-001-tc-002`` (:ref:`easnfw_common_req_001_tc_002`)
   * ``easnfw-common-req-001-tc-003`` (:ref:`easnfw_common_req_001_tc_003`)
   * ``easnfw-common-req-001-tc-004`` (:ref:`easnfw_common_req_001_tc_004`)
   * ``easnfw-common-req-001-tc-005`` through ``easnfw-common-req-001-tc-008``
   * ``easnfw-common-req-024-tc-001`` through ``easnfw-common-req-024-tc-004``
   * ``easnfw-cloud-req-007-tc-001`` through ``easnfw-cloud-req-007-tc-008``

* ``--candidate-version VERSION``: set the expected application version in the
  candidate image. Supported on test cases:

   * ``easnfw-common-req-001-tc-001`` (:ref:`easnfw_common_req_001_tc_001`)
   * ``easnfw-common-req-001-tc-002`` (:ref:`easnfw_common_req_001_tc_002`)
   * ``easnfw-common-req-001-tc-003`` (:ref:`easnfw_common_req_001_tc_003`)
   * ``easnfw-common-req-001-tc-004`` (:ref:`easnfw_common_req_001_tc_004`)
   * ``easnfw-common-req-001-tc-005`` through ``easnfw-common-req-001-tc-008``
   * ``easnfw-common-req-024-tc-001`` through ``easnfw-common-req-024-tc-004``
   * ``easnfw-cloud-req-007-tc-001`` through ``easnfw-cloud-req-007-tc-008``

  The default is ``1.2.3-mcubootreq001``; this override is only needed when
  using a custom image whose version differs from that value. It validates the
  candidate image and the expected version after a successful test upgrade.

The CLI returns a nonzero exit status on a preparation, test, communication,
or post-execution failure.

.. _cloud_candidate_images:

EASNFW-CLOUD Candidate Images
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

EASNFW-CLI normally builds these candidates automatically. For the default
nRF Connect SDK v3.4.2 signing key and the current nRF9151 DK partition layout,
the following alternative Linux commands build their candidate images without
modifying the application source or existing images. Run them from the repository root in
the toolchain environment described above. First check that the retained
EASNFW-CLOUD verification build uses the same signing key and partition layout;
do not use these images with a different baseline.

::

   ROOT=$(mktemp -d)
   mkdir -p "$ROOT/fw/easnfw-cloud"
   tar -C fw/easnfw-cloud --exclude=app/build -cf - app |
       tar -C "$ROOT/fw/easnfw-cloud" -xf -
   cp -a fw/shared "$ROOT/fw/shared"
   cp tools/easnfwcli/VERSION.mcubootreq001 "$ROOT/fw/easnfw-cloud/app/VERSION"
   (cd "$ZEPHYR_BASE/.." && west build --sysbuild -b nrf9151dk/nrf9151/ns \
       "$ROOT/fw/easnfw-cloud/app" -d "$ROOT/build" -- -DEXTRA_CONF_FILE=verif.conf)
   IMGTOOL="$ZEPHYR_BASE/../bootloader/mcuboot/scripts/imgtool.py"
   python "$IMGTOOL" sign --version 1.2.3+4 --slot-size 0x70000 \
       --header-size 0x200 --pad-header --align 4 --rom-fixed 0x50000 \
       "$ROOT/build/app/zephyr/tfm_merged.hex" "$ROOT/unsigned.bin"
   python "$IMGTOOL" keygen -t ecdsa-p256 -k "$ROOT/wrong.pem"
   python "$IMGTOOL" sign --version 1.2.3+4 --slot-size 0x70000 \
       --header-size 0x200 --pad-header --align 4 --rom-fixed 0x50000 \
       -k "$ROOT/wrong.pem" "$ROOT/build/app/zephyr/tfm_merged.hex" "$ROOT/wrong-key.bin"
   cp "$ROOT/build/app/zephyr/zephyr.signed.bin" "$ROOT/valid.bin"
   cp "$ROOT/valid.bin" "$ROOT/bad-magic.bin"
   printf '\000' | dd of="$ROOT/bad-magic.bin" bs=1 count=1 conv=notrunc
   echo "$ROOT"

The images correspond respectively to
:ref:`easnfw_common_req_001_tc_005`, :ref:`easnfw_common_req_001_tc_006`,
:ref:`easnfw_common_req_001_tc_008`, and :ref:`easnfw_common_req_001_tc_007`.
The input to imgtool is the combined TF-M and application image, not the
application-only ``zephyr.bin``. These images have been checked with imgtool
but the EASNFW-CLOUD test cases and restoration remain unverified on hardware.

Run Output
^^^^^^^^^^

For each test case invocation, EASNFW-CLI prints its preparation, execution,
and upload progress and results. Raw EASNFW-SENSOR and EASNFW-SENSOR-SHELL
output is recorded in a log instead of printed. EASNFW-CLI creates a unique
directory under ``tools/easnfwcli/runs/`` containing:

* ``result.json``: the command, case result, overall result, stage statuses,
  errors, and restoration information. A stage marked ``not_run`` was skipped
  or not reached. ``restoration_needed`` compares the version observed before
  restoration with the retained build's version; ``null`` means it could not be
  determined. The ``restoration`` field records ``not_attempted``, ``skipped``
  (versions matched), ``attempted``, ``flashed``, or ``verified``.
  ``baseline_version`` is the retained verification build's version;
  ``version_before_restoration`` is the version read during post-execution
  before restoration, and ``version_after_restoration`` is the version read
  after restoration.
  Values are ``null`` if the corresponding check was not completed; in
  particular, ``version_after_restoration`` is ``null`` when restoration is
  skipped.
* ``easnfw-sensor.log``: bytes received from EASNFW-SENSOR-SHELL interleaved
  with attempted commands prefixed by ``>>>``. It includes received prompts,
  responses, events and logs, including terminal control sequences.
* ``common-build.log``, ``common-flash.log``, ``candidate-build.log``, and
  ``restoration-flash.log``: build and flash output for the operations that
  ran. EASNFW-CLI prints their paths at the end of the run, including on
  failure.

If ``CASE`` is ``all`` or ``all-cloud``, per-case output directories are placed inside a shared
unique directory, and a ``result.json`` containing a summary of the results of
all cases that ran is also created right under that unique directory. The
summary includes number of passed tests, number of failed tests and a list of the
failed tests with the paths for their outputs. Test failures do not prevent
subsequent cases from running. The suite stops if common preparation fails, a
shared prerequisite cannot be checked, post-execution fails, or the run is
interrupted; the summary also reports the number of cases not run. Its exit
status is nonzero if any case or the summary fails.

Verification builds disable EASNFW-SENSOR logging colors and
EASNFW-SENSOR-SHELL colors. Other terminal control sequences may still occur.

The log covers only periods when EASNFW-CLI has the serial port open; output
during builds, flashing, and other gaps may be missed. A forced termination
may leave the result file absent or incomplete. Uploads can produce large
logs and console output, which may slow a run. Run output can contain firmware
data, device identifiers, and other sensitive information; handle it
accordingly. Run directories are ignored by Git.

.. _special_verification_commands:

On-demand Audio and Power Profiling
-----------------------------------

With an EASNFW-SENSOR verification image running, initialized sensors, mounted
storage and the correct shell port, run for example::

   easnfwcli special --port /dev/ttyACM0 acquire-audio
   easnfwcli special --port /dev/ttyACM0 --track-len 5 acquire-audio
   easnfwcli special --port /dev/ttyACM0 --task acquire-sensor execute-task
   easnfwcli special --port /dev/ttyACM0 --task store execute-task
   easnfwcli special --port /dev/ttyACM0 --task acquire-store execute-task

The audio command defaults to 30 seconds; ``--track-len`` accepts a positive
integer number of seconds subject to record and WAV size limits and available
storage. Other capture settings come from the running image. Capture also reads
the environmental sensor. EASNFW-CLOUD connectivity and UTC are not needed:
the disposable record uses the test-only timestamp 123456 ms, not real UTC.
The output is a uniquely named mono PCM16 WAV in the current directory. It
contains the configured sample rate and no environmental metadata. The
current firmware passes audio through; it does not apply the pending scientific
algorithm.

The complete record is validated, downloaded in bounded hexadecimal chunks,
and checked for identity, length and CRC before the WAV is published. Download
progress is reported, but the 115200-baud serial link makes it slow: a
30-second track at 48 kHz is 2.88 MB before hex encoding and takes at least
about eight minutes even without command and logging overhead. Timeouts allow
for capture duration; free space is required on both the device and PC.

EASNFW-CLI requests removal of its disposable record after saving or if
capture or transfer fails. If the device disconnects, resets, or cannot close
or remove the record, cleanup may be unconfirmed and is reported as an error.
Ownership is lost on reset. Do not delete other records; if cleanup is
unconfirmed, stop the firmware and inspect the verification-only ``EASNTST``
directory on the SD card with the filesystem safely unmounted. Remove only
the known disposable record after verifying its identity, or retain it if
uncertain. Product records are in a different directory.

For profiling, connect external current and voltage measurement equipment.
The shell emits ``task_start`` and ``task_end`` events, also printed by
EASNFW-CLI, around each workload:

* ``acquire-sensor`` reads the environmental sensor and acquires and discards a
  configured-length audio track without writing a record.
* ``store`` writes a complete representative record with dummy metadata and
  zero PCM samples, without reading the sensors.
* ``acquire-store`` reads the sensors and writes a disposable record using the
  normal combined acquisition/storage path.

The start event precedes resource setup and the end event follows workload
completion, including record sync and failure cleanup; removal of a successful
record occurs after the end event. Serial output, logging, scheduling and other
firmware activity affect measurements. Events delimit work but do not measure
power, and isolated workloads are approximations rather than an exact
decomposition of combined-operation energy. Processing and real cloud
transmission are not available for profiling; see
:ref:`open_item_audio_processing` and :ref:`open_item_cloud_contract`.

.. _verification_ifl_diagnostics:

IFL Diagnostics
---------------

Verification images provide ``IFL_CMD_VERIFICATION`` for inspection and test
actions. Production images do not handle it. The one-byte command payload
selects error handling readiness (``1``), IFL and handshake status (``2``),
peer information (``3``), or submission of an asynchronous firmware-information
command (``4``), receive-buffer counters (``5``), or one of the UART event
checks (``6`` through ``8``), a per-boot reset token (``9``), or a reset
request (``10``). EASNFW-CLOUD verification images additionally provide upload
status (``11``), fragment write (``12``) and test-upgrade (``13``) operations.
The response starts with the operation byte.
Readiness then
contains one boolean byte; IFL status contains the initialization status,
handshake status, request-made flag, transmission status, and acknowledgement
timeout, acknowledged, accepted and response-timeout flags, each in one byte.

The peer-information response contains a boolean validity byte. When valid,
it is followed by the eight-byte receive order, four-byte reset cause, one-byte
version length and the UTF-8 version. Multi-byte integers are little-endian.
An unsupported operation is rejected. The asynchronous operation returns a
one-byte ``ifl_tx_request_status``; repeated requests may produce
multiple firmware-information commands, which are safe to repeat.
The receive-buffer response contains three four-byte little-endian counters:
successful buffer handoffs, releases and handoffs reusing the latest released
buffer.
The UART event checks exercise a simulated ``UART_RX_STOPPED`` event (``6``),
an actual receive disable and restart (``7``), or a simulated active
``UART_TX_ABORTED`` event (``8``). A successful response contains the operation
byte followed by ``1``. Repeated checks may report additional errors or
interrupt reception again.
The reset-token response contains 16 randomly generated bytes, stable until
the firmware reboots. A reset request contains that token after the operation
byte and returns the operation byte followed by ``1``. Requests carrying a
token from an earlier boot are rejected. The receiver schedules the reset
after successfully transmitting the response; a lost response leaves the
outcome uncertain.

Upload status returns the boot token, a 16-byte upload session, a four-byte
little-endian next offset, a one-byte phase, and the last completed fragment's
four-byte offset, one-byte length and 32-byte data field. Unused data bytes are
zero. A fragment request contains the
boot token, expected previous session, new or current session, four-byte
little-endian offset and up to 32 fragment bytes. An upgrade request contains
the boot token and current session. Accepted write and upgrade requests return
the operation byte followed by ``1``; flash work occurs in a separate worker
and its result is obtained through upload status. Phases are idle (``0``),
busy (``1``), ready (``2``), failed (``3``) and upgrade pending (``4``).
Repeated requests for the
same queued or completed fragment do not repeat its flash operation. Stale boot
or session identifiers are rejected. A reset invalidates the upload session,
so an interrupted upload must be restarted from offset zero.

Operation ``40`` controls the IFL stress test on either verification image.
Its request contains the operation byte followed by an action byte: begin
(``0``), begin with load (``1``), send large frames (``2``), send small frames
(``3``), status (``4``), or end (``5``). The response contains the operation
byte, one-byte flags, and nine four-byte little-endian values: frames sent,
sender duration in milliseconds, signed sender error, frames received,
sequence errors, payload errors, parser errors, maximum dequeue delay in
microseconds and peak queue occupancy. These are followed by the eight-byte
receive-loss delta, four-byte load iteration count and eight-byte elapsed
busy-wait time in microseconds. The :ref:`ifl_stress_shell` command explains
the measurement procedure. If a control response is lost, inspect status
before retrying: the action may already have started.

.. _experimental_automatic_update:

Automatic-Update Receiver
-------------------------

The automatic-update receiver and coordinator are enabled by default. Normal
builds have no update source yet; verification builds use the simulated source
below.

The simulated EASNFW-CLOUD image source holds at most one candidate and one
unconsumed block in RAM. Discovery compares the offered candidate's numeric
MCUboot-style version against the supplied installed version and returns it
only for the matching component and a strictly newer version. A test producer
must choose the candidate to offer; the mock does not select among multiple
releases. The receiver checks the staged image header against that metadata
before requesting a test upgrade; this does not authenticate the image. Source
state is lost on EASNFW-CLOUD reset. These choices do not define the eventual cloud
backend's update, authorization or durability contract.

Verification builds expose ``cloud_mock_update HEX`` on EASNFW-SENSOR-SHELL.
``HEX`` encodes a producer operation forwarded to EASNFW-CLOUD; multibyte
integers are little-endian:

* ``00``: obtain producer status and its current 16-byte boot token.
* ``01`` + token + 16-byte candidate ID + one-byte target (``1`` for
  EASNFW-SENSOR, ``2`` for EASNFW-CLOUD) + numeric version (one-byte major,
  one-byte minor, two-byte revision, four-byte build) + four-byte image length
  + four-byte CRC32: offer a candidate.
* ``02`` + token + candidate ID + four-byte offset + one to 64 image bytes:
  supply a block. Non-final blocks have lengths divisible by four.
* ``03`` + token + candidate ID: clear the candidate.

The response reports ``active``, ``complete``, ``id``, ``offset``, ``queued``,
``error`` and ``token``. Command success means a producer response was
received; ``error`` is the signed operation result. A new boot invalidates the
token and all source state. The bounded transfer state machine is tested
natively. The EASNFW-CLOUD coordinator enables automatic activation by default.
While a fragment or receiver operation is temporarily
unavailable, it retries at 100 ms intervals. If the receiver reports a different installed
numeric version from the one used for discovery, the transfer fails before
beginning a receiver session.
The coordinator persists the target, candidate and receiver identities and
numeric versions before beginning a receiver session. The transfer-level
activation operation records its intent before requesting activation.
The ``CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION`` option requires the trial
watchdog. It renews an EASNFW-SENSOR pause,
waits for acquisition to finish and, unless a fatal stop is active, waits for
the product record cleanup and scan to succeed with no remaining files.
Valid undelivered and unsupported records can block activation. It then requests
a test upgrade, persists the pending state and requests a reboot. The pause
expires if it is not renewed; after an EASNFW-CLOUD reboot the coordinator
reconciles the persisted attempt. Its hardware cases use controlled verification
images. The shell interface for offering a simulated candidate is only
available in verification builds.

``update_peer_status`` queries the EASNFW-SENSOR receiver through
EASNFW-CLOUD and reports the running numeric image version, confirmation
status, phase, offset and worker error. With the coordinator enabled,
``update_local_status`` reports the same fields for the EASNFW-CLOUD receiver, and
``cloud_update_status`` reports its phase, target, cancellation state, candidate
ID, offset, length, latest signed error and last cancellation result.
``cloud_update_attempt`` reports the persisted attempt's target, candidate ID,
previous and candidate numeric versions, and state: none (``0``), prepared
(``1``), pending (``2``), confirmed (``3``), or not installed/rolled back
(``4``), or transferring (``5``). A storage error produces a failed command
status and is printed.
While reconciling an unresolved persisted attempt after a restart, its phase is
``13`` and its error reports the latest reconciliation result. It does not
start another transfer until the attempt is resolved. If the receiver has not
rebooted, a prepared attempt with a matching session and confirmed previous
version is cancelled and recorded as not installed. An activation in progress
or a pending upgrade is not cancelled. A matching pending upgrade observed
after an interrupted activation is recorded as pending.
An interrupted transfer is cancelled only when its receiver session matches;
if the receiver is idle or has rebooted, the old transfer can instead be
recorded as not installed without cancelling a different session.
Older EASNFW-CLOUD builds do not recognize the transferring state. Restore or
upgrade to a build that recognizes it to reconcile an interrupted transfer.
Older EASNFW-SENSOR verification builds also cannot decode that state.
``cloud_update_cancel TOKEN ID`` asks it to cancel the identified unfinished
transfer using the current source boot token and candidate ID. A successful
command means the request was accepted, not that cancellation has finished;
while cancellation is underway
``cancelling`` is ``1`` and ``cancel_result`` is ``-EINPROGRESS``. Afterwards
``cancel_result`` remains zero on success or a negative error on failure until
the next accepted request; it is initially zero. A pending MCUboot test upgrade
cannot be cancelled by this command. When a prepared activation is cancelled
before an upgrade is pending, the receiver and coordinator record it as not
installed. Storage errors leave cancellation incomplete so it can be retried.
If the receiver rebooted before an activation was prepared, cancellation
discards the matching mock candidate without changing the new receiver
session. A prepared attempt is not discarded on that basis.

``IFL_CMD_FW_RECEIVER`` supports status (``0``), begin (``1``), write (``2``),
finish (``3``), cancel (``4``), activate (``5``), trial status (``6``), and
reboot (``7``).
All multibyte integers are little-endian.
Status and trial status have no payload after the operation byte. Operations
``1`` through ``5`` and ``7`` carry the 16-byte boot identifier and 16-byte
session identifier after that byte.
Begin instead carries the boot identifier, previous session identifier, new
session identifier, four-byte image length, four-byte image CRC32 and numeric
image version (one-byte major, one-byte minor, two-byte revision, four-byte
build). Write
adds a four-byte offset and one to 128 image bytes. All non-final fragments
must have a length divisible by four; the receiver pads the last fragment
with erased bytes for flash but excludes padding from the length and CRC.

Responses to operations ``0`` through ``5`` and ``7`` contain the operation, boot
identifier, session identifier, one-byte phase, four-byte next offset,
four-byte signed worker error and four-byte signed operation error, followed
by the running image's numeric version in the same format and one byte
indicating whether it is confirmed.
Phases are idle (``0``), ready (``1``),
busy (``2``), failed (``3``), upgrade pending (``4``) and staged (``5``). Flash work is
asynchronous. The sender polls status before proceeding; exact retries of the
current or most recently written fragment do not repeat the write. A reset
invalidates the session. Finish checks the length, CRC and image-header
version without authenticating the image. Activate first requires a compatible
running trial watchdog and matching watchdog contracts in both image slots.
It then records the session and previous and candidate numeric versions in NVS
before requesting an MCUboot test upgrade. A different unresolved trial
cannot overwrite that record.
On a subsequent boot, firmware with this trial-record support records a
confirmed result when the confirmed image has the candidate's numeric version.
A confirmed previous version records that the candidate was not installed or
was rolled back; these two outcomes are not distinguished. Numeric versions do
not uniquely identify image contents. A corrupt or unreadable record prevents
a new activation or image confirmation. After a different receiver boot, the
coordinator resolves its persisted attempt only when the trial
record, session and numeric versions agree with two consistent receiver-status
observations. Missing or inconclusive records leave the attempt unresolved.
MCUboot validates the image after reset. Finish and activate do not reset the
board. Reboot accepts only the matching pending session and schedules a delayed
reset so the response can be sent; retries do not delay it further. At reset
time, EASNFW-SENSOR also requires the matching unexpired pause, quiescent
acquisition, no open record operations, and, except after a fatal stop, a
successful scan with no pending product records. If these conditions are not
met the reset is deferred, the worker error reports the reason, and the
request can be retried. EASNFW-CLOUD's receiver declines the delayed reset;
its coordinator resets EASNFW-CLOUD directly after its own pause checks.
The default sysbuild configuration enables the trial watchdog to recover a
trial image that hangs.

Trial status has no payload after the operation byte. Its fixed-length response
contains the operation, one-byte trial result (none ``0``, pending ``1``,
confirmed version ``2``, or not installed/rolled back ``3``), 16-byte session
identifier, previous and candidate numeric versions, and a four-byte signed
storage error, followed by 17 reserved zero bytes. When the storage operation
fails, the result, identifier and versions are zero.

Trial Watchdog
--------------

``SB_CONFIG_EASNFW_TRIAL_WATCHDOG`` is enabled by default in sysbuild.
MCUboot starts the watchdog and feeds it during its work. The application feeds
it only after its image is confirmed, and does not confirm an image if the
running watchdog's timeout, channels or sleep and debug behavior are
incompatible. The timeout is
configured by ``SB_CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS`` (30000 to 600000
milliseconds, default 180000). The watchdog sysbuild configuration requires
MCUboot signature verification and enables primary-slot validation.

.. warning::

   Every image used with a watchdog-enabled bootloader, including the rollback
   image, must support the same watchdog configuration. A confirmed image that
   cannot feed it will repeatedly reset. The compatibility check cannot prove
   that images honor their signed declarations. The watchdog does not protect
   failures before its initialization in MCUboot,
   and its independent feeder does not detect a hung confirmed application.
   MCUboot halts if watchdog setup or compatibility checks fail; without an
   already-running watchdog, that halt does not automatically recover.

A flash parser recognizes a watchdog contract in protected
MCUboot TLV type ``0x00a0``. Its eight-byte value contains a format version
(``1``), a component (``1`` for EASNFW-SENSOR or ``2`` for EASNFW-CLOUD),
two zero reserved bytes and the watchdog timeout in milliseconds as a
little-endian 32-bit integer. Missing, malformed and duplicate contracts are
rejected. A compatibility check also compares both image declarations with
the expected component and timeout. These checks do not authenticate either
image, check the running watchdog or establish that the firmware honors its
declaration; signing must enforce that trust separately. Watchdog-enabled
sysbuild images signed through the supported
Nordic signing path include this contract; existing imgtool arguments are
preserved. The receiver checks the declarations before requesting a trial,
but depends on a trusted MCUboot configuration and signing process for their
authenticity and accuracy. The SDK's default signing key is for development only.

Update Pause
------------

The EASNFW-SENSOR automatic-update receiver configuration also enables an
``IFL_CMD_UPDATE_QUIESCE`` endpoint. The activation path uses it to coordinate
updates.

Each request contains an operation and a nonzero 16-byte session identifier.
Acquire or renew (``0``) adds a four-byte little-endian lease duration in
milliseconds, from 1000 to 60000. Status (``1``), release (``2``), and queue
record scan (``3``) contain no additional bytes. Only the lease owner may
renew, query, scan or release it. A lease expires without renewal, allowing
acquisition to resume; a fatal acquisition stop remains latched.

On verification images, ``update_pause HEX`` sends these encoded request bytes
through EASNFW-CLOUD to EASNFW-SENSOR. The response reports ``result``, ``flags``
and ``scan_error``; a successful shell response does not itself imply that the
remote operation succeeded. The shell obtains an EASNFW-CLOUD boot token before
the request, preventing it from being applied after an EASNFW-CLOUD reset.

The response contains the operation, a four-byte signed operation result, one
byte of flags, and a four-byte signed scan result. Flag bits ``0`` and ``1``
indicate acquisition quiescence and a fatal stop. Bits ``2`` and ``3`` report
that a scan completed and that record files were found. A scan is queued only
after acquisition is quiescent and runs outside the IFL and system workqueue
threads. Its result belongs to the current lease and is discarded when that
lease expires or is released. Before counting recognized product record files,
the worker removes definitively invalid records using the cleanup described in
:ref:`record_storage_objects`. Valid and unsupported records remain. A storage
error is reported instead of treating an unavailable filesystem as empty.

EASNFW-SENSOR-SHELL Commands
============================

In the commands' definitions below, ``RSPDATA`` is assumed to be abscent from
the command response unless explicitely specified.

.. _shell_cmd_print_fw_ver:

``print_fw_ver``
----------------

Name
^^^^

``print_fw_ver`` - print firmware version

Synopsis
^^^^^^^^

``print_fw_ver FW``

Description
^^^^^^^^^^^

Prints ``FW``'s ``APP_VERSION_STRING`` in the ``RSPDATA`` field of the
response. ``APP_VERSION_STRING`` is derived from the application-root
``VERSION`` file, see `Application version management`_ for more information.

.. _Application version management: https://docs.zephyrproject.org/4.4.2/build/version/index.html

Possible values for ``FW``:

* ``sensor``: prints the version of EASNFW-SENSOR.
* ``cloud``: requests and prints the current version of EASNFW-CLOUD over IFL.

``ifl_status``
--------------

``ifl_status FW`` reports ``FW``'s IFL initialization and peer handshake
status, request status, and acknowledgement and response flags. The status
values are the numeric values of their corresponding enumerations. ``FW``
is ``sensor`` or ``cloud``.

``ifl_peer``
------------

``ifl_peer FW`` reports whether ``FW``'s peer information snapshot is valid
and, if so, its firmware version, reset-cause bitmask and receive order.
``FW`` is ``sensor`` or ``cloud``. It reports the latest snapshot; it does not
prove that the peer has not reset since sending that information.

The ``cloud`` variants of ``ifl_status`` and ``ifl_peer`` require a working
IFL connection and an EASNFW-CLOUD verification image built with
``verif.conf``. They cannot diagnose an IFL initialization failure that
prevents that connection.

``ifl_async_info``
------------------

``ifl_async_info FW`` queues an asynchronous firmware-information command on
``FW``, where ``FW`` is ``sensor`` or ``cloud``. A successful response means
that the request was queued, not that it was delivered. The ``cloud`` option
requires a working IFL connection and an EASNFW-CLOUD verification image.

``ifl_uart_buffers``
--------------------

``ifl_uart_buffers FW`` reports ``given``, ``released`` and ``reused`` receive
buffer counters for ``FW``, where ``FW`` is ``sensor`` or ``cloud``. Counters
are reset on IFL initialization and wrap at 32 bits. The ``cloud`` option
requires a working IFL connection and an EASNFW-CLOUD verification image.

``ifl_uart_event``
------------------

``ifl_uart_event FW EVENT`` exercises a UART event path on ``FW``, where
``FW`` is ``sensor`` or ``cloud``. ``EVENT`` is ``stopped``, ``disabled`` or
``aborted``. The command succeeds only if the effects described in the
corresponding requirement are observed by the verification check. The
``stopped`` and ``aborted`` events are simulated; ``disabled`` stops and
restarts the actual UART reception. The ``cloud`` option requires a working
IFL connection and an EASNFW-CLOUD verification image.

``ifl_fault``
-------------

``ifl_fault FW FAULT`` sends a firmware-information request from ``FW`` and
discards matching replies inside its command TX thread. ``FW`` is ``sensor`` or
``cloud``; ``FAULT`` is ``ack-once``, ``response-once``, ``ack-all`` or
``response-all``. The response reports attempts, dropped replies and the final
acknowledgement and response timeout flags. This simulates reply loss after
frame parsing; it does not interrupt the physical link. The ``cloud`` option
requires a working IFL connection.

``ifl_chunk_fault``
-------------------

``ifl_chunk_fault FW arm`` makes the next received UART chunk on ``FW`` follow
the receive queue-full loss path. ``ifl_chunk_fault FW status`` reports whether
the injection remains armed, whether it occurred, and the loss counter.
``FW`` is ``sensor`` or ``cloud``. This simulates one queue-full loss without
actually filling the queue. An armed injection remains active until a chunk is
received or the firmware resets. A dropped chunk may make the next command fail
or require retries; later frames exercise parser resynchronization.

.. _ifl_stress_shell:

``ifl_stress``
--------------

``ifl_stress FW ACTION`` controls a bounded receive-queue measurement on
``FW``, either ``sensor`` or ``cloud``. Both firmwares must be verification
images. This test reserves an IFL command for unacknowledged test frames and
intercepts those frames before normal command routing; do not run it during a
test that depends on uninterrupted normal IFL traffic.

* ``begin`` starts a receiver measurement. ``begin-load`` also runs a
  preemptive priority-2 worker, above the priority-3 IFL parser, which busy-waits
  for 5 ms and sleeps for 15 ms per iteration. The worker stops after 25 seconds
  or on ``end``; interrupts remain enabled.
* ``send`` starts a 15-second stream of 1,024-byte payloads; ``send-small``
  uses 64-byte payloads. The sender waits 500 ms before starting. Frames carry
  a sequence number and deterministic data, and use the normal IFL encoding
  and CRC. They receive no acknowledgements.
* ``status`` reports the state and measurements; ``end`` stops a receiver
  measurement. Before ending, wait until the sender's ``flags`` has bit 1
  clear, then allow time for queued data to drain. Bit 0 indicates an active
  receiver measurement and bit 2 an active load worker.

For example, to test EASNFW-SENSOR to EASNFW-CLOUD with the load worker, run
``ifl_stress cloud begin-load``, then ``ifl_stress sensor send``. After the
sender finishes and the queue drains, record ``ifl_stress sensor status`` and
``ifl_stress cloud end``. Reverse the firmware names to test the other
direction. Compare ``sent`` with ``received`` and check ``send_err``,
``sequence_err``, ``payload_err``, ``parser_err`` and ``loss`` are zero.
``send_ms`` is the sender's measured duration; ``load_runs`` and ``load_us``
record the interference iterations and their elapsed busy-wait time.
``peak`` is the maximum queued event count, not a byte count. ``delay_us`` is
the largest observed delay between the UART callback's cycle sample and parser
dequeue; it excludes earlier driver or interrupt latency. Direct delivery to a
waiting parser does not increase ``peak``. Delay resolution depends on the
cycle clock, and a single delay must be shorter than its 32-bit wrap period.
These measurements are specific to the workload and do not establish
worst-case bounds.

``record_storage_test``
-----------------------

``record_storage_test`` writes, scans, reads and removes a disposable record in
the verification namespace described in :ref:`record_storage_objects`. It
reports ``verified`` only if those operations succeed. Files from previous
boots are not removed.

``record_delivery_test``
------------------------

``record_delivery_test`` sends a disposable verification record to the
simulated backend over IFL, checks that the record remains locally, then
repeats delivery with removal after acknowledgment. EASNFW-CLOUD must be
registered on LTE-M. A successful response does not indicate a real cloud
delivery.

``cloud_power_on_status``
-------------------------

``cloud_power_on_status`` reports the EASNFW-CLOUD simulated power-on payload
state: ``0`` not queued, ``1`` pending or ``2`` acknowledged. Acknowledgment
does not indicate a real cloud delivery.

``sensor_power_on_status``
--------------------------

``sensor_power_on_status`` reports the EASNFW-SENSOR power-on payload state
using the same values. It remains not queued until LTE-M and UTC readiness
have been observed.

``record_capture_test``
-----------------------

``record_capture_test`` captures and validates a one-second disposable
record in the verification namespace. ``record_capture_test full`` uses
``CONFIG_EASNFW_TRACK_LEN_SECONDS`` instead. The timestamp is synthetic; these
commands do not check UTC readiness. They report the sample count, sample rate
and duration, and remove the record after successful capture. Increase
``--timeout`` if the configured duration exceeds the EASNFW-CLI timeout.

``periodic_capture_test``
-------------------------

``periodic_capture_test`` uses the periodic acquisition path and current
EASNFW-CLOUD UTC to capture one full-length disposable record, then removes
it. It checks the stored source, configuration fingerprint and algorithm
revision against the capture metadata and reports the source and revision.
Automatic product acquisition is disabled in verification images.

``cloud_readiness_status``
--------------------------

``cloud_readiness_status`` reports ``not_started``, ``waiting`` or ``ready``
for the initial EASNFW-CLOUD readiness milestone. ``ready`` remains latched
until reset and does not indicate current connectivity or completed startup.
The startup-failure candidate reports ``start_failed`` after injecting its
verification-only readiness-start error.
The corresponding EASNFW-CLI case uses ``--readiness-timeout``.

``error_handling_status``
-------------------------

Name
^^^^

``error_handling_status`` - check error handling initialization

Synopsis
^^^^^^^^

``error_handling_status FW``

Description
^^^^^^^^^^^

Checks the Error Handling Queue configuration and whether the Error Handling
Thread is running. On success, the response contains ``ready`` in ``RSPDATA``.

``FW``:

* ``sensor``: EASNFW-SENSOR
* ``cloud``: EASNFW-CLOUD

The ``cloud`` option requires a working IFL connection and an EASNFW-CLOUD
verification image built with ``verif.conf``.

``fatal_status`` and ``diagnostic_status``
------------------------------------------

``fatal_status`` reports the EASNFW-SENSOR error latched during the current
boot, or ``none``. ``diagnostic_status`` reads the last validated local
diagnostic snapshot, reporting its error, uptime, IFL initialization and
component states, or ``none`` if no snapshot exists. A legacy snapshot has
component ``0`` and no component state. An NVS read or integrity failure
makes the command fail. These commands do not inspect EASNFW-CLOUD.

``diagnostic_context FW``
-------------------------

Reports the current state used when collecting a fatal diagnostic snapshot;
it does not read or write NVS or inject a fatal error. ``FW`` is ``sensor``,
``cloud`` or ``peer-sensor``. The ``cloud`` option requests EASNFW-CLOUD's
state over IFL. The ``peer-sensor`` option asks an EASNFW-CLOUD verification
image to request EASNFW-SENSOR's state over IFL.

``reset_policy_test``
---------------------

``reset_policy_test FW`` tests reset-history boundaries and corrupted history
handling in RAM, without writing NVS or triggering a reset. ``FW`` is
``sensor`` or ``cloud``. The ``cloud`` option requires a working IFL and an
EASNFW-CLOUD verification image.

``fatal_reset_test``
--------------------

``fatal_reset_test FW ACTION`` accepts ``sensor`` or ``cloud`` for ``FW`` and
``inject``, ``status`` or ``clear`` for ``ACTION``. Injection reports a
reset-recoverable fatal error through the normal error-handling path, but uses
an isolated NVS reset history. Status reports the phase, per-boot token, history
count and either the last error or an injection failure. Phases ``0`` through
``3`` mean idle, history present, pending and failed, respectively. Cleanup is
rejected while injection is pending. A pre-existing test history is not
overwritten; investigate it before clearing it. If an injection response is
lost, inspect the test status before retrying or clearing it. A genuine fatal
error takes precedence if observed before the recovery-reset decision.

``peer_stop_test`` and ``acquisition_status``
---------------------------------------------

``peer_stop_test`` asks EASNFW-CLOUD to issue its acquisition-stop request.
``acquisition_status`` reports ``ready`` or ``stopped`` on EASNFW-SENSOR.
The stop is latched until EASNFW-SENSOR resets; the EASNFW-CLI case resets it
after the check. The peer test requires a working IFL and an EASNFW-CLOUD
verification image.

``debug_delivery_test FW`` and ``debug_delivery_status``
--------------------------------------------------------

``debug_delivery_test`` queues a synthetic fatal snapshot originating from
``sensor`` or ``cloud``. It does not report a real error, stop acquisition,
reset either firmware or write NVS. It uses the production debug aggregation
and simulated delivery path. ``debug_delivery_status`` reports whether the
synthetic event has been acknowledged and, if so, its source, peer-context
availability, payload check and peer error. Both commands require working IFL
and an EASNFW-CLOUD verification image; simulated acknowledgment also requires
LTE-M registration. No cloud copy is created.

``fatal_test FW ACTION`` and ``fatal_delivery_status``
-------------------------------------------------------

``fatal_test`` accepts ``sensor`` or ``cloud`` for ``FW`` and ``inject``,
``status`` or ``clear`` for ``ACTION``. Injection reports the non-reset
``ERR_ACQUISITION_BLOCKED`` through the real fatal handling path and stores
its snapshot in a separate verification NVS entry. It does not write the
product diagnostic entry or reset history. A genuine fatal error takes
precedence over the injection. Status reports ``none``, ``pending`` or the
stored error, component, uptime and acquisition-stop state. Cleanup is
rejected while the injected diagnostic is still being handled.

``fatal_delivery_status`` reports whether EASNFW-CLOUD acknowledged the
injected event through the simulated backend and whether peer context and
persistence succeeded. Both firmwares need verification images and a working
IFL; simulated delivery also requires LTE-M registration. The fatal stop
remains latched until the affected firmware resets. Reset EASNFW-SENSOR after
an EASNFW-CLOUD injection because the peer-stop request also stops acquisition.

``nvs_status``
--------------

``nvs_status FW`` checks whether the NVS partition was mounted on ``FW``,
which is ``sensor`` or ``cloud``. On success, the response contains ``ready``
in ``RSPDATA``. The ``cloud`` option requires a working IFL connection and an
EASNFW-CLOUD verification image.

``mass_storage_status``
-----------------------

``mass_storage_status`` checks whether EASNFW-SENSOR mounted the existing
SD filesystem. On success, the response contains ``ready`` in ``RSPDATA``.
It reports ``pending`` before the mount attempt finishes and fails if mounting
fails. The firmware does not format the SD card.

``sensors_status``
------------------

``sensors_status`` reports ``pending`` before sensor initialization finishes
and ``ready`` on success. It fails if initialization fails. It checks I2S
configuration, not whether the microphone is producing a signal.

``environment_sample``
----------------------

``environment_sample`` fetches temperature in milli-degrees Celsius, pressure
in pascals, relative humidity in milli-percent and gas resistance in ohms.
Gas resistance is not a VOC concentration.

``audio_sample``
----------------

``audio_sample`` captures one PCM16 microphone block after discarding the
startup blocks, then stops capture. It reports the sample count, expected
block size and absolute peak; it does not write an SD record.

``cloud_status``
----------------

``cloud_status`` requests EASNFW-CLOUD's current connectivity status over IFL.
``state`` is 0 for not started, 1 for starting, 2 for searching, 3 for
registered, 4 for denied, 5 for disconnected and 6 for modem setup error.
``error`` is the most recent setup error or zero. ``utc_valid`` indicates
whether ``utc_ms`` contains a Unix-epoch UTC timestamp in milliseconds.
``source`` reports the best-effort UTC source: 0 unknown, 1 modem, 2 NTP or
3 external; see :ref:`limitation_time_source`.
The connectivity command is available in normal firmware; this shell command
is available in verification images only. The EASNFW-CLI readiness case
waits up to 900 seconds by default; ``--readiness-timeout`` overrides this.

``fw_img_data``
---------------

Name
^^^^

``fw_img_data`` - send firmware image data

Synoposis
^^^^^^^^^

``fw_img_data FW DATA OFFSET``

Description
^^^^^^^^^^^

Transfers firmware application image data to be put in ``FW``'s secondary slot
for firmware upgrades.

``FW``:

* ``sensor``: EASNFW-SENSOR
* ``cloud``: EASNFW-CLOUD

``DATA``: up to 32 bytes encoded as hexadecimal. The length must be a multiple
of four bytes; pad the final fragment with ``ff`` if needed.

``OFFSET``: offset indicating where ``DATA`` should be placed in ``FW``'s
secondary slot.

The first fragment must have offset zero; it erases the secondary slot.
Subsequent fragments must be contiguous and must not overlap the MCUboot
trailer, which is supposed to be updated through Zephyr's mcuboot API.
Writes are rejected while the running image is unconfirmed or a swap is
pending, so they cannot overwrite a rollback or pending image.
The ``cloud`` option requires a working IFL connection and an EASNFW-CLOUD
verification image. If either firmware resets during an upload, restart it
from offset zero. An error may mean that a flash operation completed but its
status could not be retrieved.

``fw_upgrade``
--------------

Name
^^^^

``fw_upgrade`` - request firmware upgrade

Synoposis
^^^^^^^^^

``fw_upgrade FW``

Description
^^^^^^^^^^^

Requests ``FW``'s upgrade based on the image that is in ``FW``'s secondary
slot. In practice, this marks the image in ``FW``'s secondary slot as pending,
such that mcuboot will try to upgrade ``FW`` using that image at the next
reset.

``FW``:

* ``sensor``: EASNFW-SENSOR
* ``cloud``: EASNFW-CLOUD

The upgrade is requested as a test upgrade. Image confirmation follows local
initialization as described in :ref:`easnfw_common_req_024`. A request is
rejected if the running image is unconfirmed or another swap is pending.
The ``cloud`` option requires the current upload session and a working IFL
connection to an EASNFW-CLOUD verification image.

``reset``
---------

Name
^^^^

``reset FW`` - request a firmware reset

Synoposis
^^^^^^^^^

``reset FW``

Description
^^^^^^^^^^^

Requests a ``FW``'s reset.

``FW``:

* ``sensor``: EASNFW-SENSOR
* ``cloud``: EASNFW-CLOUD

In case of a EASNFW-SENSOR reset, the response to this command needs to be sent
before EASNFW-SENSOR-SHELL requests the reset. In such case, EASNFW-CLI needs
to watch for a :ref:`sensor_log_evt_sensor_reset` event to know when the reset
is complete and only when the shell prompt is printed *after* that event,
EASNFW-CLI should issue a new command.
If a boot event arrives before the reset response, EASNFW-CLI resynchronizes
and retries the reset, up to three attempts. A successful attempt still
requires both the command response and a subsequent reset event.

For ``cloud``, the command requires a working IFL connection and an
EASNFW-CLOUD verification image. It waits until a different reset token is
observed after reboot. A failure can mean that the reset occurred but its
response or the subsequent reconnection was lost.

EASNFW-SENSOR Logged Events
===========================

.. _sensor_log_evt_sensor_reset:

EASNFW-SENSOR Reset
-------------------

This event indicates that EASNFW-SENSOR has been reset, it is the first thing
logged by EASNFW-SENSOR's application code.

Evemt parameters:

* ``EVTNAME``: ``EASNFW-SENSOR_Reset``
* ``EVTDATA``: not applicable

EASNFW-CLOUD Reset
-------------------

This event indicates that EASNFW-CLOUD has been reset, it is the first thing
logged by EASNFW-CLOUD's application code.

Evemt parameters:

* ``EVTNAME``: ``EASNFW-CLOUD_Reset``
* ``EVTDATA``: not applicable
