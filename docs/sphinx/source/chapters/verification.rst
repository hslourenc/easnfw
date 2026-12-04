************
Verification
************

Verification Infrastructure
===========================

On verification builds, EASNFW-SENSOR exposes a Unix-like shell using the
serial backend through UART and routes application logs to that shell. The
shell is accessed using nRF5340 Audio DK's USB interface, which integrates a
USB-to-serial adapter, which in turn allows communicating with the shell
through UART. The shell exposed by EASNFW-SENSOR, denominated
EASNFW-SENSOR-SHELL, exposes a set of commands used to exchange data with
EASNFW-SENSOR and trigger specific code paths of the application.

EASNFW-CLI is a PC command-line tool that acts as a bridge between the user and
EASNFW-SENSOR-SHELL, orchestrating the execution of test cases and other tasks
that require interaction with EASNFW-SENSOR.

A typical interaction between EASNFW-CLI and EASNFW-SENSOR-SHELL flows as
follows.

#. EASNFW-CLI issues a command to EASNFW-SENSOR-SHELL.
#. EASNFW-SENSOR-SHELL interacts with EASNFW-SENSOR as required by the specific
   issued command. For asynchronous work, EASNFW-SENSOR-SHELL blocks for a
   certain period of time or until it receives a notification from
   EASNFW-SENSOR indicating the occurrence of some event.
#. EASNFW-SENSOR-SHELL pauses all EASNFW-SENSOR threads except its own to avoid
   unwanted interaction between EASNFW-SENSOR and EASNFW-SENSOR-SHELL, like
   EASNFW-SENSOR's logs being mixed into the shell output.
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

Similarly, EASNFW-CLI's responses also follow a pre-defined format:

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

EASNFW-SENSOR-SHELL Commands
============================

In the commands' definitions below, ``RSPDATA`` is assumed to be abscent from
the command response unless it is explicitely specified.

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

Prints the version of ``FW`` in the ``RSPDATA`` field of the response formatted
as ``<MAJOR>.<MINOR>.<PATCH>``, where:

* ``<MAJOR>`` is the value of ``CONFIG_BINDESC_APP_VERSION_MAJOR``,
* ``<MINOR>`` is the value of ``CONFIG_BINDESC_APP_VERSION_MINOR``, and
* ``<PATCH>`` is the value of ``CONFIG_BINDESC_APP_VERSION_PATCH``.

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

``fwsensor_img_data FW DATA OFFSET``

Description
^^^^^^^^^^^

Transfers firmware application image data to be put in ``FW``'s secondary slot
for firmware upgrades.

``FW``:

* ``sensor``: EASNFW-SENSOR
* ``cloud``: EASNFW-CLOUD

``DATA``: fixed-length binary data of the firmware application image with a
fixed number

``OFFSET``: offset indicating where ``DATA`` should be placed in ``FW``'s
secondary slot.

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

mcuboot Verification
====================

FUOTA
-----

.. _mcuboot_verif_req001_tc001:

MCUBOOT-REQ-001-TC-001: unsigned image
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Get EASNFW-SENSOR's version
#. Populate EASNFW-SENSOR's secondary slot with an unsigned image with a known
   version that is different than the currently running image's one
#. Request an EASNFW-SENSOR upgrade by marking the image in the secondary slot
   as pending
#. Reset EASNFW-SENSOR
#. Get EASNFW-SENSOR's version

Expected Results
""""""""""""""""

EASNFW-SENSOR's version reported in the last step is the same as the one
reported in the first step.

Comments
""""""""

The expectation for the implementation of this test case is that
EASNFW-SENSOR's verification image will have a known version, such that
EASNFW-CLI does not need to dynamically modify the target candidate image's
version, and will instead use static pre-created images whose versions are also
known.

.. _mcuboot_verif_req001_tc002:

MCUBOOT-REQ-001-TC-002: image signed with the wrong key
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`mcuboot_verif_req001_tc001`, but use an image
signed with the wrong key instead of an unsigned image.

Expected Results
""""""""""""""""

The expected result is the same as in :ref:`mcuboot_verif_req001_tc001`.

.. _mcuboot_verif_req001_tc003:

MCUBOOT-REQ-001-TC-003: image integrity compromised
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`mcuboot_verif_req001_tc001`, but use an image
signed with the correct key and with an incorrect magic number instead of an
unsigned image.

Expected Results
""""""""""""""""

The expected result is the same as in :ref:`mcuboot_verif_req001_tc001`.

.. _mcuboot_verif_req001_tc004:

MCUBOOT-REQ-001-TC-004: valid image
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`mcuboot_verif_req001_tc001`, but use a valid
image (integrity and security uncompromised) instead of an unsigned image.

Expected Results
""""""""""""""""

EASNFW-SENSOR's version reported in the last step is different than the one
reported in the first step and equal to the version of the image put in the
secondary slot.

EASNFW-SENSOR Verification
==========================



EASNFW-CLOUD Verification
=========================



