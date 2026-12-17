******
Design
******

This chapter describes the firmware structure as implemented in the source
tree. It is an architectural guide, not a second set of requirements; the
normative behavior and verification status remain in the requirement and test
case chapters.

.. _design_runtime_architecture:

Runtime Architecture
====================

EASNFW runs as two independently booted Zephyr applications. EASNFW-SENSOR
owns the environmental sensor, microphone and SD-card record store.
EASNFW-CLOUD owns the LTE modem and the connectivity state exposed to
EASNFW-SENSOR. The firmware images communicate through the Inter-Firmware Link
(IFL), not through a shared address space. The module and thread inventory is
in :doc:`objects`; the system context is shown in :ref:`diagram_sys_arch`.

.. uml:: ../diagrams/runtime_architecture.puml
   :caption: Runtime components and implemented external interfaces.
   :name: diagram_runtime_architecture

The main dependency paths are:

.. list-table::
   :header-rows: 1
   :widths: 20 38 42

   * - Component
     - Depends on
     - Boundary and failure consequence
   * - Shared initialization
     - NVS, Error Handling, IFL UART and peer firmware handshake
     - NVS and IFL have separate initialization results. The handshake records
       peer firmware information; a failed handshake is reported but does not
       by itself make IFL initialization fail. See
       :ref:`easnfw_common_req_020`, :ref:`easnfw_common_req_011`,
       :ref:`easnfw_common_req_012` and :ref:`easnfw_common_req_013`.
   * - EASNFW-SENSOR application
     - Successful common initialization, an existing FAT filesystem on the
       SD card, then sensor and microphone initialization
     - A failed mount or sensor initialization prevents the later
       readiness/acquisition startup path. The mount is deliberately
       non-formatting. See :ref:`easnfw_sensor_req_002` and
       :ref:`easnfw_sensor_req_003`.
   * - EASNFW-CLOUD connectivity
     - Modem library initialization, LTE link-control events and date-time
       service
     - LTE registration and UTC are exposed to EASNFW-SENSOR over IFL. An
       NTP-based UTC fallback is a time service, not an application cloud
       backend. See :ref:`easnfw_cloud_req_002`.
   * - EASNFW-SENSOR acquisition and record delivery
     - Sensor readiness, UTC status from EASNFW-CLOUD, I2S, FAT storage and
       the verification-only IFL simulated-delivery command
     - A record is locally committed before delivery is attempted. In the
       current normal image, the delivery adapter is unavailable, so eligible
       records remain on SD storage. See :ref:`easnfw_sensor_req_006`,
       :ref:`easnfw_sensor_req_010` and
       :ref:`record_storage_objects`.
   * - Diagnostics and update coordination
     - Shared Error Handling and NVS; IFL for peer state, acquisition stop,
       receiver operations and update quiescence
     - Local error persistence is distinct from debug publication. Peer
       requests depend on an operational IFL; a receiver or source error does
       not establish successful cloud delivery. See
       :ref:`easnfw_common_req_021`, :ref:`easnfw_sensor_req_013`,
       :ref:`easnfw_cloud_req_006` and :ref:`easnfw_cloud_req_007`.

Module Responsibilities and Failure Paths
=========================================

Failure reporting is local to each module; only selected failures are passed
to Error Handling. The following map summarizes the source behavior rather
than imposing a common retry policy.

Initialization and NVS
----------------------

The Initialization module sets up NVS, Error Handling and IFL, then exchanges
peer firmware information. It logs NVS failure and reports
``ERR_NVS_INIT_FAILED`` if Error Handling started; it still attempts IFL
initialization unless Error Handling initialization itself failed. NVS failure
is returned from common initialization. A failed firmware-information
handshake is reported as nonfatal but does not fail IFL initialization. See
:ref:`easnfw_common_req_020`, :ref:`easnfw_common_req_011`,
:ref:`easnfw_common_req_012` and :ref:`easnfw_common_req_013`.

Error Handling
--------------

Error Handling separates nonfatal errors from the first fatal error and
applies the configured fatal-error policy. Nonfatal errors are queued and
logged by its thread. Fatal errors use a separate signal, so queue saturation
does not prevent handling. If a caller cannot report an error, that caller
decides whether to log, stop, or return; Error Handling does not turn every
module error into a retry. See :ref:`easnfw_common_req_011` and
:ref:`easnfw_common_req_021`.

IFL and IFL UART
----------------

The IFL modules frame UART traffic, parse messages, match acknowledgements and
responses, and dispatch commands. Synchronous IFL calls apply their configured
attempt and timeout limits, then return a status to the requester. Selected
UART, parser and queue errors are submitted as nonfatal errors; inability to
enqueue an error or complete a peer request remains visible to the caller.
Initialization failures are reported as fatal. See
:ref:`easnfw_common_req_004`, :ref:`easnfw_common_req_005`,
:ref:`easnfw_common_req_006` and :ref:`easnfw_common_req_015`.

Mass Storage and Sensors
------------------------

Mass Storage mounts the existing SD filesystem; Sensors initializes
environmental sensor access and microphone I2S. A failed mount is not
retried until reset. Mount and sensor initialization failures are reported by
EASNFW-SENSOR main as fatal errors. Environmental ``-EIO`` fetches are retried
up to two times after the first attempt; other sensor and I2S read failures
are returned to acquisition without an internal retry. See
:ref:`easnfw_sensor_req_002`, :ref:`easnfw_sensor_req_003`,
:ref:`easnfw_sensor_req_004` and :ref:`easnfw_sensor_req_005`.

Acquisition and Record Storage
------------------------------

Acquisition captures samples while Record Storage creates, validates, scans
and reads local records incrementally. Record Storage returns filesystem
errors; a close failure is logged and makes storage unavailable until reset.
The periodic worker classifies capture errors and reports those
classifications to Error Handling. Missing UTC and nonfatal busy conditions
are retried at the polling interval; a fatal report itself latches acquisition
stop. Error-report failure is logged; for a non-busy capture error it also
latches acquisition stop. Storage code itself does not report every
filesystem error to Error Handling. See :ref:`easnfw_sensor_req_006` and
:ref:`easnfw_sensor_req_012`.

Cloud Readiness and Power-on Payload
------------------------------------

Cloud Readiness waits for initial LTE/UTC readiness, then queues startup work
and attempts the EASNFW-SENSOR power-on transfer. IFL status, queue,
worker-start and delivery failures are logged and retried at the configured
polling interval. The wait has no overall deadline and does not report these
conditions to Error Handling. See :ref:`easnfw_sensor_req_008` and
:ref:`easnfw_sensor_req_011`.

Connectivity
------------

Connectivity initializes the modem, requests LTE-M setup, exposes
registration state and acquires UTC. Modem initialization failure is logged,
reported in connectivity status, and ends this worker without an application
retry. Errors returned by ``lte_lc_connect_async`` are logged and retried at
the connectivity retry interval until setup is accepted. Registration and
time behavior is detailed below.

Record Delivery
---------------

Record Delivery scans eligible product records and transfers them through IFL
to the EASNFW-CLOUD delivery command. Scan/start errors are returned to Cloud
Readiness for logging and retry. Transfer and removal failures are logged and
retried by the worker at the polling interval; they are not reported to Error
Handling. Automatic product delivery stops after an acquisition stop; an
interrupted transfer is best-effort cancelled and its record is retained.

Diagnostic Publication
----------------------

Diagnostic Publication persists a fatal snapshot locally, sends
EASNFW-SENSOR-originated diagnostics to EASNFW-CLOUD, and simulates delivery
of the aggregate. Peer-context failure is recorded in the aggregate rather
than delegated to Error Handling. Queue/publication failures are returned and
logged by the fatal policy. The debug worker retries backend send failures
indefinitely; a message that cannot be aggregated is logged after dequeue and
is not requeued. See :ref:`easnfw_common_req_021`,
:ref:`easnfw_sensor_req_013` and :ref:`easnfw_cloud_req_006`.

Update Service and Receiver
---------------------------

The Update Service and Firmware Update Receiver stage and optionally activate
a candidate, manage receiver state, and coordinate EASNFW-SENSOR quiescence.
The coordinator publishes operation errors and retries pending or
recoverable work in its worker; terminal transfer failures remain in a failed
state until cancellation or recovery. These errors are not sent to Error
Handling. Receiver and quiescence operations return errors to their caller;
watchdog or image-confirmation failures prevent confirmation rather than
silently accepting the trial. See :ref:`easnfw_cloud_req_007` and
:ref:`experimental_automatic_update`.

Initialization and Startup
==========================

Each image enters the shared initialization module with its component
identity. Common startup initializes NVS, starts Error Handling, initializes
IFL UART/queues/threads, and attempts the IFL firmware-information handshake.
If Error Handling initializes successfully, an NVS failure is reported and
IFL initialization is still attempted before the NVS error is returned. An
Error Handling initialization failure stops this sequence earlier. IFL startup
uses a gate so its worker threads do not process commands before initialization
succeeds; failure cleanup keeps resources that may still be owned by the UART
driver. See :ref:`easnfw_common_req_020`,
:ref:`easnfw_common_req_011`, :ref:`easnfw_common_req_012` and
:ref:`easnfw_common_req_014`.

After common initialization, EASNFW-SENSOR mounts SD without formatting and
initializes the environmental sensor and I2S microphone. It then starts the
Cloud Readiness Thread and attempts local image confirmation. The readiness
thread polls EASNFW-CLOUD until it observes registered LTE and a valid positive
UTC timestamp. This is a startup milestone, not a promise that registration
continues or that any payload has reached a cloud service. See
:ref:`easnfw_sensor_req_002`, :ref:`easnfw_sensor_req_003` and
:ref:`easnfw_sensor_req_008`.

After calling common initialization, the EASNFW-CLOUD main thread attempts to
start its debug and connectivity workers, even if common initialization
reported an error. The connectivity worker initializes the modem, queues its
power-on payload, and then starts asynchronous LTE setup. If its startup
preconditions permit, it confirms the running image after LTE setup is
accepted; registration and UTC acquisition continue independently. The main
thread also attempts update coordination when the update-coordinator option is
enabled. Common initialization, debug startup and optional update startup
errors are logged and returned as applicable; the connectivity worker logs
runtime modem, registration and time-service errors.

.. _design_acquisition_scheduling:

Acquisition, Record Lifecycle and Scheduling
============================================

The implemented periodic path and its asynchronous workers are summarized
below. Requirement details and test coverage are in
:ref:`easnfw_sensor_req_007`, :ref:`easnfw_sensor_req_010`,
:ref:`easnfw_sensor_req_011` and :ref:`easnfw_sensor_req_012`.

.. uml:: ../diagrams/acquisition_lifecycle.puml
   :caption: Startup readiness, periodic acquisition and local record lifecycle.
   :name: diagram_acquisition_lifecycle

When EASNFW-SENSOR reaches initial cloud readiness, its readiness worker queues
the sensor power-on payload, starts pending-record scheduling, starts periodic
acquisition, and then retries power-on delivery. Record delivery and periodic
acquisition run in separate threads; they can proceed while power-on delivery
is pending. Instrumented verification images (``verif.conf``) do not start
automatic product-record delivery or product acquisition; natural
verification images do.

There is no separate persistent mission/session state machine in the current
firmware. Its autonomous mission is the set of readiness, acquisition and
delivery worker loops described here; periodic scheduling starts after initial
cloud readiness and uses a relative sleep between successful captures rather
than a wall-clock calendar schedule.

The periodic worker asks EASNFW-CLOUD for current UTC for each capture. Missing
or failed status is a waiting condition. A successful capture uses the
configured track duration, which defaults to 60 seconds
(``CONFIG_EASNFW_TRACK_LEN_SECONDS``, configurable from 1 to 3600 seconds), and
then sleeps for the full configured post-completion interval, which defaults
to 840 seconds (``CONFIG_EASNFW_INTER_TRACK_INTERVAL_SECONDS``, configurable
from 0 to 86400 seconds). Thus the interval is a delay after completion, not
a fixed start-to-start cadence: status transactions, capture duration, thread
scheduling and storage time all add to the period. Failures wait the configured
polling interval instead, and initial registration/time readiness can wait
without a deadline. The implementation therefore cannot guarantee a requested
wall-clock acquisition schedule or catch up missed scheduled times. Other
capture errors are classified and reported to Error Handling, then the worker
uses the configured polling interval unless a fatal stop has been latched.
Busy or temporarily unavailable capture is treated as nonfatal; storage-full
or invalid capture parameters are fatal and not recoverable by reset. See
:ref:`easnfw_sensor_req_012` and
:ref:`easnfw_common_req_021`.

For each capture, EASNFW-SENSOR reads one environmental sample, starts
microphone I2S, discards warm-up blocks, converts the upper 16 bits of each
32-bit I2S word to PCM16, and incrementally writes the record. A successful
capture writes and syncs a CRC-protected footer. A failed or interrupted
capture closes its incomplete file; later product cleanup may remove it. A late stop request
cannot interrupt an active I2S read or filesystem operation, and a commit
already underway may complete.

Product records use ``/SD:/EASNFW``; verification-only records use the
separate ``/SD:/EASNTST`` namespace. Versions 2 and 3 include a persistent
128-bit identity; version 1 remains readable but lacks this identity. The
delivery worker cleans definitively invalid product records after readiness
and before retrying pending records; update checks also run cleanup before
counting remaining records. Cleanup retains valid and unsupported files and
fails on storage errors. A delivered record is removed only after a
cloud-platform durable-storage confirmation and identity check. The current
verification backend can return a simulated completion acknowledgement, but
does not create a cloud copy or establish durable storage. The normal image's
current delivery adapter is unavailable, so its product records remain local.
These are implementation facts; the cloud interface and its external contract
are described in :ref:`easnfw_sensor_req_010`,
:ref:`easnfw_cloud_req_004` and :ref:`open_item_cloud_contract`.
Filesystem integrity also cannot be guaranteed against external card
modification, FAT corruption or every power-loss scenario; see
:ref:`record_storage_objects`.

.. _design_record_transfer:

Record Transfer Through EASNFW-CLOUD
------------------------------------

The product behavior is delivery of validated records to the cloud platform,
with local removal gated on its durable-storage confirmation. The external
transport and service contract remain open; see
:ref:`open_item_cloud_contract`. The protocol below describes the current
verification implementation, not a production cloud protocol.

For an eligible version 2 or 3 product record, EASNFW-SENSOR first opens and
validates the file, then computes its length and CRC over the serialized file
from header through audio and commit footer using a bounded
``MOCK_DELIVERY_BLOCK_MAX`` buffer (currently 256 bytes). Before sending, it
opens and validates the record again, checks the persistent identity and
checksum, then rewinds the reader. It sends ``BEGIN`` with that identity,
whole-file length and CRC; then ``APPEND`` requests with an offset and at most
256 record bytes; finally it sends ``FINISH``. Each request is an
``IFL_CMD_MOCK_DELIVERY`` transaction from EASNFW-SENSOR to EASNFW-CLOUD.

In verification images, the EASNFW-CLOUD command handler forwards the request
to its in-memory simulated backend. It checks LTE registration for all
operations except cancellation, keeps one active transfer's metadata,
accepted offset, running CRC and only the most recent block, and acknowledges
completion only after length and CRC match. The client can resume from the
accepted offset and the backend can accept an identical retry of the previous
block. An incomplete transfer can be replaced after 120 seconds without
activity; a reset loses all mock transfer state. The mock does not retain the
whole record or create a cloud copy. In normal images, the sensor-side adapter
returns ``-ENOTSUP`` instead of sending IFL delivery requests, so the record
remains local and the worker logs and retries. See
:ref:`easnfw_sensor_req_010` and :ref:`easnfw_cloud_req_004`.

Cloud Connectivity and Payload Boundaries
=========================================

EASNFW-CLOUD initializes the Nordic modem library and starts asynchronous
LTE-M registration. LTE link-control events update a small connectivity state;
the connectivity thread refreshes registration and requests UTC when
registered and no valid time is available. The date-time service may use
cellular time or its configured NTP fallback. The latest synchronization
event provides a best-effort source for subsequent records; see
:ref:`limitation_time_source`. The fallback's external time
servers and lack of authentication are described in
:ref:`easnfw_cloud_req_002`.

The application distinguishes modem initialization from LTE setup. If
``nrf_modem_lib_init`` fails, EASNFW-CLOUD records the error, sets
``MODEM_ERROR``, logs it and exits the connectivity worker; there is no
application-level modem-init retry. Once modem initialization succeeds, a
power-on payload is queued before connection setup. A failure from
``lte_lc_connect_async`` sets ``MODEM_ERROR`` and is retried after
``CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS`` until the call is accepted. A
successful setup clears that setup error and moves the state toward
``SEARCHING`` unless an LTE event has already supplied a newer state.

An accepted asynchronous setup is not the same as LTE registration. After
that call succeeds, the worker refreshes modem registration status every
connectivity retry interval, while link-control events update it as they
arrive. Home/roaming registration maps to ``REGISTERED``, a search maps to
``SEARCHING``, registration denial maps to ``DENIED``, and other reported
states map to ``DISCONNECTED``. A registration-status query error is logged
and leaves the last state in place. The status error field is the latest modem
initialization/setup error; it is not a registration-denial code.

There is no application-level registration deadline and no explicit call to
``lte_lc_connect_async`` after a successful setup, including after a later
loss of registration. The application continues status refreshes and waits
for subsequent link-control status changes; any lower-level modem or SDK
re-registration behavior is outside this application retry loop. A denied or
disconnected state can therefore leave readiness waiting indefinitely.

The EASNFW-CLOUD power-on payload remains pending until LTE is registered. The
connectivity worker attempts its delivery only while registered and retries a
failed attempt on the next connectivity interval. With the normal unavailable
backend, this attempt returns an error and remains pending; loss of registration
pauses these attempts rather than triggering a new application setup call.

While registered, if the date-time service is invalid, the connectivity worker
requests an asynchronous UTC update each cycle and logs request errors. It
has no separate application timeout or failure escalation for time
synchronization. EASNFW-SENSOR's Cloud Readiness Thread polls registration
and positive UTC every configured UTC retry interval without an overall
timeout. Its initial readiness flag remains reached once set. UTC validity is
reported independently of registration, so a previously valid time can
remain usable after registration loss; this does not restore cloud delivery.

This cellular connectivity is not equivalent to cloud application transport.
The normal-image cloud payload and update-source adapters return
``-ENOTSUP``. Consequently, normal builds do not deliver application payloads
to a remote service and do not discover update candidates. Verification
images substitute bounded in-memory mock delivery and update sources; a mock
acknowledgement records protocol completion only. It creates neither a cloud
copy nor durable remote storage. The exact implemented payload families and
their intended relationship to a cloud service are listed in
:ref:`objects_cloud_payloads`.

The data model's ecoacoustic record and environmental measurements are useful
domain concepts, but the current firmware stores a record locally rather than
encoding and sending a production cloud record message. Payload formats and
target cloud behavior not implemented in the current adapters should not be
inferred from the mock protocol. The existing introductory definition of an
ecoacoustic record and payload is conceptual; the operational record format
and retention behavior are in :ref:`record_storage_objects` and
:ref:`objects_cloud_payloads`.

IFL and Inter-Firmware Payloads
===============================

IFL is the point-to-point UART protocol between the two firmware images. It
carries firmware information, connectivity status, sensor stop requests,
diagnostic context/publication, verification-only simulated delivery requests,
and (when configured) update receiver and quiescence operations. These are IFL
commands/responses, not payloads delivered to a cloud service. The command
handlers are indexed in :ref:`objects_ifl_command_handlers`; data layouts are
in :doc:`data_dictionary`, including :ref:`ifl_wire_format`.

The UART event handler runs from driver event context and transfers received
chunks to the IFL RX queue. The parser thread assembles and validates frames
before the command TX/RX threads handle them. This separation keeps decoding
and command work out of the UART event path, which matters at the configured
1 Mbaud rate. Queue loss, malformed frames, acknowledgement/response matching,
and transmission timeouts have their own common requirements:
:ref:`easnfw_common_req_006`, :ref:`easnfw_common_req_015`,
:ref:`easnfw_common_req_016`, :ref:`easnfw_common_req_004` and
:ref:`easnfw_common_req_005`. IFL communication is not an end-to-end guarantee:
either firmware can reset independently, and an unavailable or failed link can
prevent a peer request from being observed.

Failure Handling and Recovery Boundaries
========================================

Error Handling centralizes nonfatal reporting and fatal-error policy for both
images. Nonfatal errors use the bounded Error Handling Queue; fatal events use
a separate signal so a full queue does not prevent fatal processing. On
EASNFW-SENSOR a fatal report latches acquisition stop. The fatal worker may
request peer acquisition stop through IFL, applies bounded-reset policy where
configured, persists a local diagnostic snapshot when needed, and attempts
debug publication. EASNFW-CLOUD similarly attempts peer stop before applying
its fatal policy. These are independent best-effort actions, not a guarantee of
peer delivery or remote diagnostic storage. Their detailed behavior,
classification and limitations are specified in
:ref:`easnfw_common_req_021`, :ref:`easnfw_cloud_req_003` and
:ref:`easnfw_sensor_req_013`.

Fatal diagnostic data is first local to the reporting image. Sensor-side
publication sends a snapshot over IFL to EASNFW-CLOUD, where a bounded queue
and debug worker aggregate peer context; a cloud-originated event is
aggregated by that worker directly. The worker retries until the selected
backend acknowledges. With the normal backend unavailable, this retry does
not become a remote delivery. Verification mocks can acknowledge the
protocol, but do not retain a cloud copy. See
:ref:`easnfw_cloud_req_006` and :ref:`easnfw_common_req_022`.

Firmware Update Lifecycle
=========================

The product update source is the cloud platform; discovery, authorization and
download remain part of the external contract in
:ref:`open_item_cloud_contract`. The following describes the current staged
transfer/trial workflow: verification builds use a simulated candidate source,
while the normal source adapter is unavailable. It does not describe a
production cloud update protocol. The lifecycle and important trust boundaries
are shown here.

.. uml:: ../diagrams/update_trial_lifecycle.puml
   :caption: Simulated candidate transfer, optional activation and trial resolution.
   :name: diagram_update_trial_lifecycle

The EASNFW-CLOUD update worker compares a candidate's numeric version with the
target's installed version, obtains receiver status, and streams bounded
fragments from its source to either its local receiver or EASNFW-SENSOR over
IFL. Attempts record candidate, target, receiver boot, session, and versions
in an integrity-checked NVS entry so the coordinator can reconcile interrupted
work. EASNFW-SENSOR's optional quiescence endpoint pauses acquisition under a
renewable lease and scans for product record files before activation. A fatal
stop follows a separate path. These mechanisms coordinate local flash
operations; they do not attest a remote source or create a release artifact.
See :ref:`easnfw_cloud_req_007` and
:ref:`experimental_automatic_update`.

Image transfer writes the secondary MCUboot slot in order, validates the
staged image's numeric version and CRC, and requests an MCUboot test upgrade
only through the activation path. The CRC detects transfer/data mismatch; it
does not authenticate the candidate. The signed MCUboot image is the target
flash artifact, not a production release bundle or cloud-hosted candidate:
the mock source exposes a manifest and bounded bytes only. No production
candidate registry, object store or artifact authorization service is wired
into the current firmware. The optional experimental activation
coordinator requires a candidate's trial watchdog contract and matching
watchdog settings in both running and candidate images. The build integration
adds a protected custom TLV to a signed application image; unsigned
applications or a missing signing key fail the build when that watchdog
integration is enabled. MCUboot validates the image signature at boot. The
mock candidate source does not establish production authorization or
authenticity. The application confirms a trial image only after its startup
checks; the coordinator later reconciles receiver boot/session, trial result
and running version. If a trial does not confirm, MCUboot's test-upgrade
behavior and the stored trial record inform recovery. See
:ref:`experimental_automatic_update` for explicitly documented watchdog and
activation limitations.

The watchdog is started by the bootloader before application selection and is
fed during the trial only by MCUboot. The application begins feeding its
watchdog thread after image confirmation. A mismatch or missing watchdog
contract prevents trial activation/confirmation; it is not evidence that a
candidate was rejected by a cloud service. The configured default timeout and
watchdog checks are implementation details, not a universal bound on startup
or recovery.

Release packaging and release-specific artifacts are summarized in the
:ref:`production release outline <releasing_easnfw>` in
:doc:`developing_easnfw`. It is a checklist, not a description of an
established automated release pipeline.
