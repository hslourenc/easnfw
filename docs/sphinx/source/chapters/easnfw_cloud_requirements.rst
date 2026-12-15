*************************
EASNFW-CLOUD Requirements
*************************

Requirements that also apply to EASNFW-SENSOR (e.g. image validation,
initialization and the Inter-Firmware Link) are specified in
:doc:`easnfw_common_requirements`.

Variables, constants and structures are described in :doc:`data_dictionary`,
and objects such as threads, queues and semaphores in :doc:`objects`.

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
separate from the simulated cloud backend and is not authenticated. The
versioned status response contains the registration state, latest modem setup
error, UTC validity and UTC in milliseconds since the Unix epoch. UTC may
remain valid after a registration loss.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL Command RX Thread receives ``IFL_CMD_CLOUD_STATUS``, the
Connectivity module shall:

#. reject a request containing a payload
#. return the current registration state and latest modem setup error
#. if UTC is available, return it and mark it valid; otherwise return zero and
   mark UTC invalid

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_002_test_cases`. Native tests also exercise
registration loss, reconnection, setup retry and malformed status payloads.

Simulated Delivery
==================

.. _easnfw_cloud_req_004:

EASNFW-CLOUD-REQ-004: Accept Simulated Delivery
------------------------------------------------

Context
^^^^^^^

The simulated backend accepts one transfer at a time and retains no complete
payload or cloud copy. The delivery protocol uses an identifier, a length,
a CRC32 and bounded blocks. Only the most recent block is retained in RAM and
can be retried. State is lost on EASNFW-CLOUD reset.
Consequently, a retried delivery can be acknowledged again after a reset;
the mock cannot deduplicate across resets.
An incomplete transfer can be replaced after 120 seconds without a successful
request.
The simulated backend is available only in verification builds. Normal builds
report that no backend is available.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL Command RX Thread receives a simulated delivery request, it shall:

#. permit cancellation while disconnected and reject other operations unless
   LTE-M is registered
#. accept a new transfer or resume a matching transfer, permitting replacement
   of an inactive incomplete transfer after the stated interval
#. accept the next block or an identical retry of the latest block
#. acknowledge completion only when the expected length and CRC32 match
#. reject invalid or conflicting requests

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_010_test_cases`. Native tests exercise
disconnection, retry, cancellation, checksum failure and conflicting requests.
The board case uses a simulated backend and does not create a cloud copy.

.. _easnfw_cloud_req_005:

EASNFW-CLOUD-REQ-005: Queue the Power-on Payload
-------------------------------------------------

Context
^^^^^^^

The power-on payload contains a format version, the firmware component,
firmware version and hardware reset cause. It is queued in RAM. Verification
builds use the simulated backend described in :ref:`easnfw_cloud_req_004`;
normal builds have no backend and delivery remains pending. Its format is one
byte each for version, component and firmware
version length, a four-byte little-endian hardware reset-cause bitmask, then
the non-terminated firmware-version bytes. The current version and
EASNFW-CLOUD component values are both ``1``.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After modem initialization succeeds, the Connectivity Thread shall:

#. queue the power-on payload before starting LTE connection setup
#. retry queueing after the configured connectivity retry interval if it fails
#. while registered, retry delivery at that interval until it is
   acknowledged
#. log queueing and delivery failures, and log completion

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_005_test_cases`. Native tests exercise queueing
while disconnected and simulated completion after registration. The board
case uses a simulated backend and does not create a cloud copy.

.. _easnfw_cloud_req_006:

EASNFW-CLOUD-REQ-006: Aggregate and Simulate Debug Delivery
-----------------------------------------------------------

Context
^^^^^^^

A fatal-event message contains the reporting component's snapshot,
persistence result and a random 128-bit event identity. The Debug Payload
Thread combines it with the other component's live diagnostic context from
:ref:`easnfw_common_req_022`. The aggregate is versioned and records whether
the peer context was available and its error if not. Verification builds use
the simulated backend in :ref:`easnfw_cloud_req_004`; normal builds have no
backend and delivery remains pending. The queue
holds two messages and the four most recently accepted identities are
remembered in RAM. Queue contents and duplicate detection are lost on reset.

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
   interval until acknowledged
#. log delivery failures and completion

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_006_test_cases`. Native tests exercise queue
capacity, duplicate detection, offline retry and an unavailable peer context.
The board cases use synthetic events; they do not inject a fatal error or
write the product diagnostic entry.

Firmware Updates
================

.. _easnfw_cloud_req_007:

EASNFW-CLOUD-REQ-007: Coordinate a Simulated Firmware Update
------------------------------------------------------------

Context
^^^^^^^

This requirement applies to verification builds with the update coordinator,
activation option and trial watchdog enabled. The simulated
source offers one candidate for either firmware and retains no image across
an EASNFW-CLOUD reset. Candidates carry a numeric version, identity, length
and CRC32. The receiver checks the watchdog contracts in both slots before
requesting an MCUboot test upgrade. MCUboot authenticates the candidate at
boot; the mock source does not provide production authorization.

The EASNFW-SENSOR pause is a renewable lease. A product record scan includes
incomplete, invalid and legacy records, which are retained. The persistent
attempt identifies the target, receiver boot, session, candidate and numeric
versions. See :ref:`experimental_automatic_update` for protocol details and
watchdog limitations.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the simulated source offers a newer candidate and LTE-M is registered,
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

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_007_test_cases`. Native tests exercise pause
failures, retained records, fatal stop, lost responses and attempt recovery.
The board cases offer candidates through a simulated source rather than a
cloud backend.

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

Verification
^^^^^^^^^^^^

See :ref:`easnfw_cloud_req_001_test_cases`. The native test exercises the
shared Error Handling Thread and logging backend with one nonfatal error; it
does not inspect a hardware logging transport.
