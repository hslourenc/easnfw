*************************
EASNFW-CLOUD Requirements
*************************

Requirements that also apply to EASNFW-SENSOR (e.g. image validation,
initialization and the Inter-Firmware Link) are specified in
:doc:`easnfw_common_requirements`.

Variables, constants and structures are described in :doc:`data_dictionary`,
and objects such as threads, queues and semaphores in :doc:`objects`.

The external API links below describe upstream facilities. Zephyr and MCUboot
links are not pinned to the SDK version; the project targets nRF Connect SDK
3.4.2 (see ``README.md``). They do not establish behavior on a particular
board or prove that a requirement has been verified.

Connectivity
============

.. _easnfw_cloud_req_002:

EASNFW-CLOUD-REQ-002: Connectivity Status
-----------------------------------------

Context
^^^^^^^

The Connectivity module maintains the cellular registration state from LTE
link-control events. UTC is supplied by the Nordic date-time library, using
cellular time or its NTP fallback. The SDK's NTP fallback contacts
``ntp.uio.no`` or ``time.google.com`` over LTE-M; this time service is
independent of application data delivery and is not authenticated. The
versioned status response contains the registration state, latest modem setup
error, UTC validity, UTC in milliseconds since the Unix epoch and the
best-effort synchronization source. UTC may remain valid after a registration
loss. Source attribution can race a clock update; see
:ref:`limitation_time_source`.

Modem-library initialization precedes power-on payload queueing and LTE
connection setup. Transient initialization failures are
``-NRF_ETIMEDOUT`` and ``-NRF_EAGAIN`` from the installed SDK; other nonzero
results are terminal. Retry delays use
``CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS``, without an application retry
limit. This classification does not apply to ordinary LTE registration loss.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When starting modem initialization, the Connectivity Thread shall:

#. on failure, retain the modem error and report the modem-error connectivity
   state
#. if the failure is transient, log the error and retry delay, wait for the
   configured retry interval, and retry initialization
#. otherwise, report ``ERR_MODEM_INIT_FAILED`` to the Error Handling module,
   log any reporting failure, and stop connectivity setup
#. only after modem initialization succeeds, proceed with power-on payload
   queueing and LTE connection setup
#. clear the setup error after the startup sequence succeeds

When the IFL Command RX Thread receives ``IFL_CMD_CLOUD_STATUS``, the
Connectivity module shall:

#. reject a request containing a payload
#. return the current registration state and latest modem setup error
#. if UTC is available, return it and the latest observed source and mark it
   valid; otherwise return zero, an unknown source and an invalid UTC flag

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/easnfw-cloud/app/src/connectivity.c`` - maintains LTE registration and
  UTC status, retries transient modem initialization failures and reports
  terminal failures.
* ``fw/shared/error_handling/error_policy.c`` - classifies terminal modem
  initialization failures as non-reset fatal errors.

**External dependencies**

* `nRF Connect SDK 3.4.2 modem-library integration API
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/include/modem/nrf_modem_lib.h>`__
  initializes the modem and returns modem-library errors.
* `nrfxlib 3.4.2 modem API
  <https://github.com/nrfconnect/sdk-nrfxlib/blob/v3.4.2/nrf_modem/include/nrf_modem.h>`__
  defines initialization results, including the retryable update-deferred result.
* `nRF Connect SDK 3.4.2 LTE link control
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/doc/nrf/libraries/modem/lte_lc.rst>`__
  provides LTE registration state and connection setup.
* `nRF Connect SDK 3.4.2 date-time API
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/include/date_time.h>`__
  provides UTC validity and time.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_002_test_cases`. Native tests also exercise
registration loss, reconnection, setup retry, synchronization-source events
and malformed status payloads. :ref:`easnfw_cloud_req_002_tc_004` exercises
modem initialization retry, terminal error reporting and startup sequencing.
The source-to-clock update race is not
eliminated; see :ref:`limitation_time_source`.

Cloud Data Delivery
===================

.. _easnfw_cloud_req_004:

EASNFW-CLOUD-REQ-004: Deliver Records to the Cloud Platform
------------------------------------------------------------

Context
^^^^^^^

EASNFW-SENSOR sends record data and its persistent identity to EASNFW-CLOUD
over IFL. The cloud platform contract defines the external transport,
authentication, retry and deduplication semantics; see
:ref:`open_item_cloud_contract`. EASNFW-CLOUD shall report successful delivery
to EASNFW-SENSOR only after the cloud platform confirms durable storage.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL Command RX Thread receives a record-delivery request from
EASNFW-SENSOR, it shall:

#. reject malformed or conflicting requests
#. submit the record identity and content to the cloud platform when LTE-M is
   registered
#. report successful delivery to EASNFW-SENSOR only after the cloud platform
   confirms durable storage
#. otherwise report delivery failure to EASNFW-SENSOR

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/easnfw-cloud/app/src/mock_delivery_service.c`` - serializes and gates
  simulated delivery requests and injects failures in natural verification
  images.
* ``fw/easnfw-cloud/app/src/mock_delivery.c`` - implements simulated transfer
  identity, offsets and completion checks.
* ``fw/easnfw-cloud/app/src/connectivity.c`` - maintains LTE registration and
  UTC status.

**External dependencies**

* `nRF Connect SDK 3.4.2 LTE link control
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/doc/nrf/libraries/modem/lte_lc.rst>`__
  provides LTE registration state and connection setup.
* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr random API
  <https://docs.zephyrproject.org/latest/services/crypto/random/index.html>`__
  selects simulated failures in natural verification images.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_010_test_cases`. Native tests exercise
disconnection, retry, cancellation, checksum failure and conflicting requests.
Verification builds use an in-memory simulated delivery backend; its
acknowledgments create no cloud copy and do not establish durable storage.

.. _easnfw_cloud_req_005:

EASNFW-CLOUD-REQ-005: Queue the Power-on Payload
-------------------------------------------------

Context
^^^^^^^

The power-on payload contains a format version, the firmware component,
firmware version and hardware reset cause. It is queued in RAM until the cloud
platform acknowledges delivery. Its format is one byte each for version,
component and firmware version length, a four-byte little-endian hardware
reset-cause bitmask, then the non-terminated firmware-version bytes. The
current version and EASNFW-CLOUD component values are both ``1``.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After modem initialization succeeds, the Connectivity Thread shall:

#. queue the power-on payload before starting LTE connection setup
#. retry queueing after the configured connectivity retry interval if it fails
#. while registered, retry delivery at that interval until it is
   acknowledged by the cloud platform
#. log queueing and delivery failures, and log completion

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-cloud/app/src/connectivity.c`` - maintains LTE registration and
  UTC status.
* ``fw/easnfw-cloud/app/src/power_on.c`` - queues and retries the power-on
  payload.
* ``fw/shared/initialization/power_on_payload.c`` - encodes the power-on
  payload.
* ``fw/easnfw-cloud/app/src/mock_payload.c`` - simulates payload delivery in
  verification images.
* ``fw/easnfw-cloud/app/src/mock_delivery_service.c`` - serializes and gates
  simulated delivery requests.
* ``fw/easnfw-cloud/app/src/mock_delivery.c`` - implements simulated transfer
  identity, offsets and completion checks.
* ``fw/easnfw-cloud/app/src/backend_unavailable.c`` - returns unavailable for
  normal-image delivery and update discovery.

**External dependencies**

* `nRF Connect SDK 3.4.2 LTE link control
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/doc/nrf/libraries/modem/lte_lc.rst>`__
  provides LTE registration state and connection setup.
* `Zephyr random API
  <https://docs.zephyrproject.org/latest/services/crypto/random/index.html>`__
  provides the cryptographically secure random bytes requested by the project.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_005_test_cases`. Native tests exercise queueing
while disconnected and simulated completion after registration. Verification
uses a simulated delivery backend that creates no cloud copy.

.. _easnfw_cloud_req_006:

EASNFW-CLOUD-REQ-006: Aggregate and Deliver Debug Payloads
----------------------------------------------------------

Context
^^^^^^^

A fatal-event message contains the reporting component's snapshot,
persistence result and a random 128-bit event identity. The Debug Payload
Thread combines it with the other component's live diagnostic context from
:ref:`easnfw_common_req_022`. The aggregate is versioned and records whether
the peer context was available and its error if not. The queue holds two
messages and the four most recently accepted identities are remembered in RAM.
Queue contents and duplicate detection are lost on reset.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL Command RX Thread receives ``IFL_CMD_DIAGNOSTIC_PUBLISH``, it shall:

#. reject an invalid message or one not originating from EASNFW-SENSOR
#. accept an identical message with a recently accepted event identity without
   queueing it again
#. reject a different message with a recently accepted identity
#. otherwise queue the message or report that the queue is busy

After attempting to persist an EASNFW-CLOUD fatal snapshot, the Error Handling
Thread shall queue its snapshot and persistence result, or report failure.

When the Debug Payload Thread receives a fatal-event message, it shall:

#. collect the other component's diagnostic context or record its failure
#. retry the aggregated delivery at the configured connectivity retry
   interval until acknowledged by the cloud platform
#. log delivery failures and completion

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/shared/error_handling/diagnostic_message.c`` - encodes and decodes fatal
  publication messages.
* ``fw/shared/error_handling/thread_error_handling.c`` - consumes fatal signals
  and queued errors.
* ``fw/shared/error_handling/error_policy.c`` - selects fatal actions and
  initiates reset or snapshot handling.
* ``fw/shared/error_handling/diagnostic_store.c`` - encodes and persists
  diagnostic snapshots and context.
* ``fw/shared/nvs/nvs_store.c`` - wraps the NVS entry operations.
* ``fw/easnfw-cloud/app/src/debug_payload.c`` - queues, deduplicates, aggregates
  and retries fatal-event messages.
* ``fw/shared/error_handling/diagnostic_query.c`` - queries and decodes the peer
  diagnostic context over IFL.
* ``fw/easnfw-sensor/app/src/diagnostic_context.c`` - collects EASNFW-SENSOR
  diagnostic state.
* ``fw/easnfw-cloud/app/src/diagnostic_context.c`` - collects EASNFW-CLOUD
  diagnostic state.
* ``fw/easnfw-cloud/app/src/mock_payload.c`` - simulates payload delivery in
  verification images.
* ``fw/easnfw-cloud/app/src/mock_delivery_service.c`` - serializes and gates
  simulated delivery requests.
* ``fw/easnfw-cloud/app/src/mock_delivery.c`` - implements simulated transfer
  identity, offsets and completion checks.
* ``fw/easnfw-cloud/app/src/backend_unavailable.c`` - returns unavailable for
  normal-image delivery and update discovery.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr threads
  <https://docs.zephyrproject.org/latest/kernel/services/threads/index.html>`__
  provide worker scheduling and thread lifecycle.
* `Zephyr NVS
  <https://docs.zephyrproject.org/latest/services/storage/nvs/nvs.html>`__
  stores the project's flash-backed entries.
* `Zephyr random API
  <https://docs.zephyrproject.org/latest/services/crypto/random/index.html>`__
  provides the cryptographically secure random bytes requested by the project.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_006_test_cases`. Native tests exercise queue
capacity, duplicate detection, offline retry and an unavailable peer context.
Verification delivery uses an in-memory mock whose acknowledgments create no
cloud copy. The board cases use synthetic events; they do not inject a fatal
error or write the product diagnostic entry.

Firmware Updates
================

.. _easnfw_cloud_req_007:

EASNFW-CLOUD-REQ-007: Coordinate Cloud-Platform Firmware Updates
----------------------------------------------------------------

Context
^^^^^^^

The product update source is the cloud platform; discovery, authorization and
download are part of the external contract in :ref:`open_item_cloud_contract`.
Verification builds use a simulated source that offers one candidate for
either firmware and retains no image across an EASNFW-CLOUD reset. Candidates
carry a numeric version, identity, length and CRC32. The receiver checks the
watchdog contracts in both slots before requesting an MCUboot test upgrade.
MCUboot authenticates the candidate at boot; the verification source does not
provide production authorization.

The EASNFW-SENSOR pause is a renewable lease. Before counting product records,
EASNFW-SENSOR removes definitively invalid records and retains valid and
unsupported records. The persistent
attempt identifies the target, receiver boot, session, candidate and numeric
versions. See :ref:`experimental_automatic_update` for protocol details and
watchdog limitations.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the cloud platform offers a newer candidate and LTE-M is registered,
the Update Service Thread shall:

#. persist the transfer identity and stream the candidate to its target
#. acquire and renew an EASNFW-SENSOR pause and wait for acquisition to finish
#. unless EASNFW-SENSOR has a fatal stop, wait until the product record scan
   succeeds and finds no records
#. persist the activation intent, request a test upgrade, and persist the
   pending state before requesting a target reboot
#. report errors and retry operations whose outcome is not yet known

After an EASNFW-CLOUD restart, if an update attempt is unresolved, the Update
Service Thread shall reconcile the receiver boot, session, trial record and
versions before recording the outcome or starting another transfer.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-cloud/app/src/update_service.c`` - coordinates discovery, pause,
  activation and reconciliation; activation is configuration-gated.
* ``fw/easnfw-cloud/app/src/update_transfer.c`` - streams the candidate and
  coordinates receiver operations.
* ``fw/easnfw-cloud/app/src/update_attempt.c`` - persists and reconciles attempt
  identity and state.
* ``fw/easnfw-cloud/app/src/update_peer.c`` - exchanges receiver and pause
  commands with EASNFW-SENSOR.
* ``fw/easnfw-cloud/app/src/mock_update_service.c`` - gates access to the
  simulated update source.
* ``fw/easnfw-cloud/app/src/mock_update.c`` - stores and serves simulated
  candidate data.
* ``fw/easnfw-cloud/app/src/backend_unavailable.c`` - returns unavailable for
  normal-image delivery and update discovery.
* ``fw/easnfw-cloud/app/src/connectivity.c`` - maintains LTE registration and
  UTC status.
* ``fw/shared/fw_upgrade/receiver_protocol.c`` - decodes receiver operations and
  encodes responses.
* ``fw/shared/fw_upgrade/receiver.c`` - manages target reception and activation.
* ``fw/shared/fw_upgrade/thread_receiver.c`` - defines the receiver worker
  thread.
* ``fw/shared/fw_upgrade/fw_upgrade.c`` - guards and writes the secondary image
  slot.
* ``fw/shared/fw_upgrade/trial.c`` - records and reports trial outcomes.
* ``fw/easnfw-sensor/app/src/update_quiesce.c`` - leases the sensor pause and
  scans product records.
* ``fw/easnfw-sensor/app/src/acquisition.c`` - coordinates sampling, block
  writes, commit and stop handling.
* ``fw/easnfw-sensor/app/src/record_store.c`` - writes, validates, scans and
  removes record files.
* ``fw/shared/nvs/nvs_store.c`` - wraps the NVS entry operations.

**External dependencies**

* `Zephyr NVS
  <https://docs.zephyrproject.org/latest/services/storage/nvs/nvs.html>`__
  stores the project's flash-backed entries.
* `Zephyr MCUboot image control API
  <https://docs.zephyrproject.org/latest/doxygen/html/group__mcuboot__api.html>`__
  provides image state and upgrade/confirmation operations.
* `MCUboot design <https://docs.mcuboot.com/design.html>`__ describes boot image
  validation, swap and revert behavior.
* `nRF Connect SDK 3.4.2 LTE link control
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/doc/nrf/libraries/modem/lte_lc.rst>`__
  provides LTE registration state and connection setup.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_007_test_cases`. Native tests exercise pause
failures, retained records, fatal stop, lost responses and attempt recovery.
Verification uses a simulated update source; board cases do not discover or
download candidates from a cloud platform.

Error Handling
==============

.. _easnfw_cloud_req_003:

EASNFW-CLOUD-REQ-003: Request Acquisition Stop on Fatal Error
-------------------------------------------------------------

Context
^^^^^^^

The request uses the IFL retry and response timeouts. EASNFW-SENSOR latches
the stop as described in :ref:`easnfw_sensor_req_009`. A failed or unavailable
IFL can prevent the peer from receiving the request.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After latching a fatal error, the Error Handling Thread shall, before applying
the reset policy or saving the diagnostic snapshot:

#. if IFL initialization succeeded, request that EASNFW-SENSOR stop
   acquisition
#. if IFL is unavailable or the request fails, log the failure

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.
* ``fw/shared/error_handling/thread_error_handling.c`` - consumes fatal signals
  and queued errors.
* ``fw/shared/error_handling/error_policy.c`` - selects fatal actions and
  initiates reset or snapshot handling.
* ``fw/easnfw-cloud/app/src/main.c`` - starts EASNFW-CLOUD services and supplies
  the fatal peer-stop hook.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.
* ``fw/easnfw-sensor/app/src/main.c`` - runs local startup and supplies the
  acquisition-stop hooks.
* ``fw/easnfw-sensor/app/src/acquisition.c`` - coordinates sampling, block
  writes, commit and stop handling.
* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

:ref:`easnfw_sensor_req_009_test_cases` exercises the peer request. Native
tests exercise unavailable IFL and unsuccessful acknowledgement paths; the
hardware case does not inject a fatal error.

.. _easnfw_cloud_req_001:

EASNFW-CLOUD-REQ-001: Error Handling Thread
-------------------------------------------

Context
^^^^^^^

IFL queue-drop errors are nonfatal and use the Error Handling Queue; see
:ref:`easnfw_common_req_006` and :ref:`easnfw_common_req_015`. Fatal errors
use a separate signal; see :ref:`easnfw_common_req_021`.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a nonfatal error is received from the Error Handling Queue, the Error
Handling Thread shall report it through the logging facility at error
severity.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/error_handling/thread_error_handling.c`` - consumes fatal signals
  and queued errors.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr logging
  <https://docs.zephyrproject.org/latest/services/logging/index.html>`__
  provides the logging API and configured backend.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_001_test_cases`. The native test exercises the
shared Error Handling Thread and logging backend with one nonfatal error; it
does not inspect a hardware logging transport.
