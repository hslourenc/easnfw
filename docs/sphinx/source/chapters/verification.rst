************
Verification
************

Verification Strategy and Infrastructure
========================================

EASNFW-SENSOR exposes a command-line interface (CLI) through which a client
connected via USB can exchange data with EASNFW-SENSOR and trigger specific
code paths. The module of EASNFW-SENSOR that implements such CLI is denominated
EASNFW-SENSOR-CLI. EASNFW-SENSOR-CLI is only compiled in for verification
builds.

EASNFW-CLI-PC is a PC command-line tool that runs and serves as a client for
EASNFW-SENSOR-CLI that orchestrates the execution of test cases and provides a
friendlier way to interact with EASNFW-SENSOR. EASNFW-CLI-PC relies on
EASNFW-SENSOR to log relevant events through the same USB link on which it
receives the commands to coordinate the interaction. Responses to commands come
in the form of EASNFW-SENSOR-CLI logs.

.. note::

   Because the verification strategy relies on EASNFW-CLI-PC detecting specific
   events in EASNFW-SENSOR logs, some precautions should be taken to avoid
   losing important logs. With that in mind, the following is a list of design
   considerations to allow for the correct functioning of EASNFW-CLI-PC.

   * On verification builds, the log buffer should be configured with the
     largest possible size.
   * On verification builds, log runtime filtering may be enabled to allow
     dynamically changing log levels of specific modules, increasing the
     verbosity of relevant modules and decreasing the verbosity of unrelated
     modules according to the task in question. The default log level should
     allow the logging of all events that EASNFW-CLI-PC depends on.
   * Avoid putting high-severity logs in places of the code that are subject to
     being executed repeatedly in a very short period of time. That may not
     always be possible, hence "avoid".

This is how a typical interaction with EASNFW-SENSOR-CLI usually flows:

#. EASNFW-CLI-PC sends a command to EASNFW-SENSOR-CLI.
#. EASNFW-SENSOR-CLI interacts with EASNFW-SENSOR as needed according to the
   received command.
#. EASNFW-SENSOR-CLI returns a response to EASNFW-CLI-PC. If the command is
   synchronous, the command execution is considered to be finished at this
   point.
#. If the command is asynchronous, EASNFW-CLI-PC keeps watching for
   EASNFW-SENSOR logs for the relevant events and determine when the command is
   finished on its own.

Events that EASNFW-CLI-PC relies on should use a consistent format. This makes
them easier to parse and helps distinguish them from ordinary logs, reducing
the chance that they will be changed or removed as routine log messages. Use
the following format:

``EASNFW:EVT:BEGIN NAME=event_name> ID=<event_id> [DATA=<data>] EASNFW:EVT:END``

Where:

* ``<event_name>`` is a human-readable event name.
* ``<event_id>`` is a numeric identifier for the event.
* ``<data>`` is optional and contains relevant event data.

Similarly, EASNFW-SENSOR-CLI responses to commands have their own format:

``EASNFW:RSP:BEGIN CMD=<command> STATUS=OK|FAIL|NOEXIST [DATA=<data>] EASNFW:RSP:END``

.. note::

   EASNFW-SENSOR-CLI responses are only a special type of event.

EASNFW-SENSOR-CLI Commands
==========================

``<command> [--]``

Example Command 1
-----------------



Example Command 2
-----------------



EASNFW-SENSOR Logged Events
===========================

EASNFW-SENSOR-CLI Response
--------------------------

Event parameters
^^^^^^^^^^^^^^^^

* ``<event_name>``: ``EASNFW-SENSOR-CLI Response``
* ``<event_id>``: ``0``
* ``<data>``: ``CMD=<command>, RSP=OK|FAIL|NOEXIST, RSPDATA=<response_data>``

EASNFW-SENSOR-CLI Ready
-----------------------

This event indicates that EASNFW-SENSOR-CLI is ready to receive a command.

Event parameters
^^^^^^^^^^^^^^^^

* ``<event_name>``: ``EASNFW-SENSOR-CLI Ready``
* ``<event_id>``: ``1``
* ``<data>``: not applicable

Example Event 2
---------------



mcuboot Verification
====================

FUOTA
-----

MCUBOOT-REQ-001-TC-001: unsigned image
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""



Expected Results
""""""""""""""""



Dependencies
""""""""""""

EASNFW-SENSOR-CLI events:

* list item 1 (reference to)
* list item 2
* etc.

EASNFW-SENSOR-CLI commands:


EASNFW-SENSOR events:


EASNFW-SENSOR Verification
==========================



EASNFW-CLOUD Verification
=========================



