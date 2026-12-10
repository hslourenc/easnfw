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
  EASNFW-CLOUD counterparts; not implemented)
* ``all``: runs all test cases using the passed ``COMMON-OPTIONS`` for all of
  them, except for ``--common-prep``, which is only used on the first test case
  run. ``CASE-SPECIFIC-OPTIONS`` cannot be used with ``all``.

``COMMON-OPTIONS``:

* ``--port PORT``: EASNFW-SENSOR-SHELL serial port. If omitted, the EASNFW-CLI
  selects the port automatically if exactly one serial port is detected.
* ``--timeout SECONDS``: per-operation timeout, i.e. how long EASNFW-CLI waits
  for a response, prompt or event from EASNFW-SENSOR or EASNFW-SENSOR-SHELL;
  defaults to 30 seconds.
* ``--device-id ID``: debug probe serial number for EASNFW-SENSOR. Required
  when flashing; verify that it and ``--port`` identify the same EASNFW-SENSOR
  board.
* ``--common-prep``: build and flash the common EASNFW-SENSOR verification
  image before the case. This is not run by default. Only applies to the first
  test case run if ``CASE`` is ``all``.
* ``--skip-case-prep``: skip the case-specific preparation stage.
* ``--skip-post``: skip the post-execution, which currently checks
  EASNFW-SENSOR's version and restores it if needed.

The common preparation stage retains its sysbuild output in
``tools/easnfwcli/build/sensor/``. This build must already exist or be created
using ``--common-prep`` for post-execution and for automatic candidate-image
generation. Each case normally runs its own preparation stage before execution.
Case-specific preparation is described in the test cases themselves, e.g.
:ref:`easnfw_common_req_001_tc_001_tb_prep`. Afterwards, even if execution fails,
the common post-execution stage checks the running EASNFW-SENSOR version and
warns if its ``EXTRAVERSION`` is not ``official``. It skips restoration if the
version matches the retained build; otherwise, it flashes the retained build
and verifies the restored version. A failed version check does not prevent an
attempt to restore. This relies on versions uniquely identifying builds;
matching versions alone do not prove that the images are identical. Preparation
and post-execution currently support EASNFW-SENSOR only; flashing modifies the
board's firmware.

``CASE-SPECIFIC-OPTIONS``:

.. note::

   ``CASE-SPECIFIC-OPTIONS`` cannot be used if ``CASE`` is ``all``.

* ``--image PATH``: use this candidate image instead
  of the case's default image. Case preparation checks that a supplied image
  exists but does not overwrite it. The default generated image is stored at
  ``tools/easnfwcli/build/candidates/<CASE>.bin``. Supported on test cases:

   * ``easnfw-common-req-001-tc-001`` (:ref:`easnfw_common_req_001_tc_001`)
   * ``easnfw-common-req-001-tc-002`` (:ref:`easnfw_common_req_001_tc_002`)
   * ``easnfw-common-req-001-tc-003`` (:ref:`easnfw_common_req_001_tc_003`)
   * ``easnfw-common-req-001-tc-004`` (:ref:`easnfw_common_req_001_tc_004`)

* ``--candidate-version VERSION``: set the expected application version in the
  candidate image. Supported on test cases:

   * ``easnfw-common-req-001-tc-001`` (:ref:`easnfw_common_req_001_tc_001`)
   * ``easnfw-common-req-001-tc-002`` (:ref:`easnfw_common_req_001_tc_002`)
   * ``easnfw-common-req-001-tc-003`` (:ref:`easnfw_common_req_001_tc_003`)
   * ``easnfw-common-req-001-tc-004`` (:ref:`easnfw_common_req_001_tc_004`)

  The default is ``1.2.3-mcubootreq001``; this override is only needed when
  using a custom image whose version differs from that value. It validates the
  candidate image and, for EASNFW-COMMON-REQ-001-TC-004, the version reported after reboot.

The CLI returns a nonzero exit status on a preparation, test, communication,
or post-execution failure.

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

If ``CASE`` is ``all``, per-case output directories are placed inside a shared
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
* ``cloud``: prints the version of EASNFW-CLOUD.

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
* ``cloud``: EASNFW-CLOUD (not implemented)

``DATA``: up to 32 bytes encoded as hexadecimal. The length must be a multiple
of four bytes; pad the final fragment with ``ff`` if needed.

``OFFSET``: offset indicating where ``DATA`` should be placed in ``FW``'s
secondary slot.

The first fragment must have offset zero; it erases the secondary slot.
Subsequent fragments must be contiguous and must not overlap the MCUboot
trailer, which is supposed to be updated through Zephyr's mcuboot API.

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
* ``cloud``: EASNFW-CLOUD (not implemented)

The upgrade is requested as a test upgrade; the application confirms the
running image when it starts.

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
* ``cloud``: EASNFW-CLOUD (not implemented)

In case of a EASNFW-SENSOR reset, the response to this command needs to be sent
before EASNFW-SENSOR-SHELL requests the reset. In such case, EASNFW-CLI needs
to watch for a :ref:`sensor_log_evt_sensor_reset` event to know when the reset
is complete and only when the shell prompt is printed *after* that event,
EASNFW-CLI should issue a new command.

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
