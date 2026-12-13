************
Verification
************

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

      easnfwcli [COMMON-OPTIONS] [CASE-SPECIFIC-OPTIONS] CASE

   If it is the first time you are running a test case with ``easnfwcli``, or if
   there has been changes to the verification image of EASNFW-SENSOR, use
   ``--common-prep`` to properly build/flash the verification image and store the
   build output somewhere it can be used when firmware restoration is needed.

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
* ``easnfw-common-req-002-tc-001`` through
  ``easnfw-common-req-019-tc-002``: the non-MCUboot common requirement cases.
* ``all-requirements``: runs those non-MCUboot cases in requirement order.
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
  verification images and requires both device IDs. This is not run by
  default. For a suite, it runs only before the first case.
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
working IFL connection and an EASNFW-SENSOR verification image. EASNFW-CLOUD
execution and restoration have not yet been verified on hardware.

Non-MCUboot cases use the versions in both retained verification builds as
their expected versions. They reset EASNFW-SENSOR before each case and check
the selected firmware's version afterward, warning if it is not official.
They do not restore images because they do not install candidate images.
The pin-reset case uses ``nrfutil device reset --reset-kind RESET_PIN``; the
probe and board must support that operation.

``CASE-SPECIFIC-OPTIONS``:

.. note::

   ``CASE-SPECIFIC-OPTIONS`` cannot be used if ``CASE`` is ``all`` or
   ``all-cloud`` or ``all-requirements``. Image options only apply to
   individual MCUboot cases.

* ``--image PATH``: use this candidate image instead
  of the case's default image. Case preparation checks that a supplied image
  exists but does not overwrite it. The default generated image is stored at
  ``tools/easnfwcli/build/candidates/<CASE>.bin``. Supported on test cases:

   * ``easnfw-common-req-001-tc-001`` (:ref:`easnfw_common_req_001_tc_001`)
   * ``easnfw-common-req-001-tc-002`` (:ref:`easnfw_common_req_001_tc_002`)
   * ``easnfw-common-req-001-tc-003`` (:ref:`easnfw_common_req_001_tc_003`)
   * ``easnfw-common-req-001-tc-004`` (:ref:`easnfw_common_req_001_tc_004`)
   * ``easnfw-common-req-001-tc-005`` through ``easnfw-common-req-001-tc-008``

* ``--candidate-version VERSION``: set the expected application version in the
  candidate image. Supported on test cases:

   * ``easnfw-common-req-001-tc-001`` (:ref:`easnfw_common_req_001_tc_001`)
   * ``easnfw-common-req-001-tc-002`` (:ref:`easnfw_common_req_001_tc_002`)
   * ``easnfw-common-req-001-tc-003`` (:ref:`easnfw_common_req_001_tc_003`)
   * ``easnfw-common-req-001-tc-004`` (:ref:`easnfw_common_req_001_tc_004`)
   * ``easnfw-common-req-001-tc-005`` through ``easnfw-common-req-001-tc-008``

  The default is ``1.2.3-mcubootreq001``; this override is only needed when
  using a custom image whose version differs from that value. It validates the
  candidate image and, for EASNFW-COMMON-REQ-001-TC-004, the version reported after reboot.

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
one-byte :c:enum:`ifl_tx_request_status`; repeated requests may produce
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

The upgrade is requested as a test upgrade; the application confirms the
running image when it starts.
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
