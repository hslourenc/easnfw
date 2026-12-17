**************************
EASNFW-SENSOR Requirements
**************************

Requirements that also apply to EASNFW-CLOUD (e.g. image validation,
initialization and the Inter-Firmware Link) are specified in
:doc:`easnfw_common_requirements`.

Variables, constants and structures are described in :doc:`data_dictionary`,
and objects such as threads, queues and semaphores in :doc:`objects`.

The external API links below describe upstream facilities. Zephyr and MCUboot
links are not pinned to the SDK version; the project targets nRF Connect SDK
3.4.2 (see ``README.md``). They do not establish behavior on a particular
board or prove that a requirement has been verified.

Initialization
==============

.. _easnfw_sensor_req_008:

EASNFW-SENSOR-REQ-008: Wait for EASNFW-CLOUD Readiness
------------------------------------------------------

Context
^^^^^^^

The Cloud Readiness Thread polls at ``CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS``
intervals. UTC readiness means that its validity flag is set and its
Unix-epoch timestamp is positive. Readiness is an initial startup milestone,
not a guarantee of continued registration or completion of all startup work.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After sensor initialization succeeds, the EASNFW-SENSOR main thread shall
start the Cloud Readiness Thread.

When polling EASNFW-CLOUD, the Cloud Readiness Thread shall:

#. request its connectivity and UTC status over IFL
#. retry after the configured interval if the request fails, registration is
   not complete or UTC is unavailable
#. otherwise record the initial readiness milestone and stop polling

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/main.c`` - runs local startup and supplies the
  acquisition-stop hooks.
* ``fw/easnfw-sensor/app/src/cloud_readiness.c`` - polls readiness and starts
  the subsequent workers.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.
* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/ifl/thread_ifl_parser.c`` - queues decoded frames from received
  chunks.
* ``fw/shared/ifl/ifl_parser.c`` - assembles, bounds and decodes incremental
  frames.
* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/easnfw-cloud/app/src/connectivity.c`` - maintains LTE registration and
  UTC status.

**External dependencies**

* `Zephyr threads
  <https://docs.zephyrproject.org/latest/kernel/services/threads/index.html>`__
  provide worker scheduling and thread lifecycle.
* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `nRF Connect SDK 3.4.2 LTE link control
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/doc/nrf/libraries/modem/lte_lc.rst>`__
  provides LTE registration state and connection setup.
* `nRF Connect SDK 3.4.2 date-time API
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/include/date_time.h>`__
  provides UTC validity and time.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_008_test_cases`. Native tests exercise failed
requests, registration and UTC waiting, and eventual readiness.

Mass Storage
============

.. _easnfw_sensor_req_002:

EASNFW-SENSOR-REQ-002: Mount Mass Storage
-----------------------------------------

Context
^^^^^^^

The Mass Storage module uses the existing FAT filesystem on the SD card. It
does not format the card. Common initialization precedes this operation. A
failed mount is not retried until reset.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After common initialization succeeds, the EASNFW-SENSOR main thread shall
attempt to mount the SD filesystem without formatting it and report a mount
failure to the Error Handling module.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/main.c`` - runs local startup and supplies the
  acquisition-stop hooks.
* ``fw/easnfw-sensor/app/src/mass_storage.c`` - mounts the configured filesystem
  without formatting it.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr file systems
  <https://docs.zephyrproject.org/latest/services/storage/file_system/index.html>`__
  provide the mount and file operations used by the project.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_002_test_cases`. Native tests exercise mount
failure and error reporting.

.. _easnfw_sensor_req_006:

EASNFW-SENSOR-REQ-006: Store and Discover Records
-------------------------------------------------

Context
^^^^^^^

The Record Storage module uses the record format and separate verification
namespace described in :ref:`record_storage_objects`. A completed record has
the expected audio length and a valid commit footer and CRC. External access
to the card while mounted is not supported. Full-record validation holds
storage exclusion for its CRC reads, so it is deferred while any writer is
active to avoid blocking streaming audio writes.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a record is written, the Record Storage module shall:

#. reject an existing filename without replacing it
#. generate and store a random 128-bit identity in each new record
#. write the metadata and append each requested audio block without staging the
   complete record
#. write and sync the commit footer only after all expected audio is written
#. report an error if writing, syncing or closing fails

When records are scanned, the Record Storage module shall:

#. return a storage-busy error before validating a record if a writer is active
#. report recognized files as valid, invalid or unsupported based on their
   format, length and CRC
#. retain the files
#. stop and return an error if a filesystem operation fails

When invalid product records are cleaned up, the Record Storage module shall:

#. close the directory scan before removing a record
#. revalidate each selected record under storage exclusion
#. remove it only if it remains invalid and no writer or reader is active
#. retain valid and unsupported records and report filesystem errors

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/record_store.c`` - writes, validates, scans and
  removes record files.

**External dependencies**

* `Zephyr file systems
  <https://docs.zephyrproject.org/latest/services/storage/file_system/index.html>`__
  provide the mount and file operations used by the project.
* `Zephyr random API
  <https://docs.zephyrproject.org/latest/services/crypto/random/index.html>`__
  provides the cryptographically secure random bytes requested by the project.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_006_test_cases`. Native tests exercise collisions,
interrupted writes, corruption, write and close failures, and a full-length
track on an isolated RAM disk. Cleanup, retention, unsupported versions,
validation deferral during capture and deletion failures are also exercised on
the RAM disk; power-loss and physical card error handling are not established
by these cases.

.. _easnfw_sensor_req_010:

EASNFW-SENSOR-REQ-010: Send a Record to EASNFW-CLOUD
----------------------------------------------------

Context
^^^^^^^

Versions 2 and 3 have a persistent random 128-bit identifier, reused by the
Record Delivery module across transfer sessions. Existing version 1 records
remain readable and use a RAM-only transfer identifier. The module is
scheduled after initial EASNFW-CLOUD readiness. Version 1 and unsupported
records are retained without automatic delivery. An external writer must not
modify the mounted filesystem.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a prepared record delivery is requested, the Record Delivery module shall:

#. validate the record and check its length and CRC against the session
#. use its persistent identity for version 2 and 3 records
#. send the record to EASNFW-CLOUD in bounded blocks
#. return success only after EASNFW-CLOUD confirms that the cloud platform
   stored the record durably
#. otherwise return an error and retain the record
#. retain the record after success

When delivery and removal are requested for a version 2 or 3 record, the Record
Delivery module shall remove the record only after receiving confirmation of
durable cloud storage and confirming its persistent identity.

After queueing the power-on payload, the Cloud Readiness Thread shall scan
the product record namespace and start the Record Delivery Thread.

When the Record Delivery Thread finds a valid version 2 or 3 product record, it
shall attempt delivery and removal, retrying failures at the configured polling
interval.

Before scanning for pending product records, the Record Delivery Thread shall
request cleanup of invalid product records and report cleanup errors.

When acquisition is stopped, the Record Delivery Thread shall stop automatic
product delivery; if a product transfer was started but not acknowledged, it
shall attempt to cancel the transfer and retain the record.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/cloud_readiness.c`` - polls readiness and starts
  the subsequent workers.
* ``fw/easnfw-sensor/app/src/record_delivery.c`` - scans, validates, transfers
  and conditionally removes records.
* ``fw/easnfw-sensor/app/src/record_store.c`` - writes, validates, scans and
  removes record files.
* ``fw/easnfw-sensor/app/src/acquisition.c`` - coordinates sampling, block
  writes, commit and stop handling.
* ``fw/easnfw-sensor/app/src/mock_delivery_client.c`` - sends simulated delivery
  commands over IFL in verification images.
* ``fw/easnfw-sensor/app/src/backend_unavailable.c`` - returns unavailable for
  normal-image delivery.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.
* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/ifl/thread_ifl_parser.c`` - queues decoded frames from received
  chunks.
* ``fw/shared/ifl/ifl_parser.c`` - assembles, bounds and decodes incremental
  frames.
* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/easnfw-cloud/app/src/mock_delivery_service.c`` - serializes and gates
  simulated delivery requests and injects failures in natural verification
  images.
* ``fw/easnfw-cloud/app/src/mock_delivery.c`` - implements simulated transfer
  identity, offsets and completion checks.

**External dependencies**

* `Zephyr file systems
  <https://docs.zephyrproject.org/latest/services/storage/file_system/index.html>`__
  provide the mount and file operations used by the project.
* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `Zephyr random API
  <https://docs.zephyrproject.org/latest/services/crypto/random/index.html>`__
  selects simulated failures in natural verification images.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_010_test_cases`. Native tests exercise interruption,
retry, backend restart, lost completion responses and record replacement.
Verification uses a simulated EASNFW-CLOUD delivery endpoint that creates no
cloud copy and cannot confirm durable cloud storage. Instrumented
verification images do not automatically deliver product records; board cases
use disposable records. Natural verification images do deliver product
records to the simulated backend.

.. _easnfw_sensor_req_011:

EASNFW-SENSOR-REQ-011: Queue a Power-on Payload
------------------------------------------------

Context
^^^^^^^

The power-on payload contains the firmware component, firmware version and
hardware reset cause in the format described by :ref:`easnfw_cloud_req_005`.
It is retained in RAM until the cloud platform acknowledges delivery or the
firmware resets.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After observing EASNFW-CLOUD registration and UTC readiness, the EASNFW-SENSOR
Cloud Readiness Thread shall queue the power-on payload and retry
delivery at the configured polling interval until the cloud platform
acknowledges it.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/cloud_readiness.c`` - polls readiness and starts
  the subsequent workers.
* ``fw/easnfw-sensor/app/src/power_on.c`` - queues and polls the EASNFW-SENSOR
  power-on payload.
* ``fw/shared/initialization/power_on_payload.c`` - encodes the power-on
  payload.
* ``fw/easnfw-sensor/app/src/mock_delivery_client.c`` - sends simulated delivery
  commands over IFL in verification images.
* ``fw/easnfw-sensor/app/src/backend_unavailable.c`` - returns unavailable for
  normal-image delivery.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.
* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/ifl/thread_ifl_parser.c`` - queues decoded frames from received
  chunks.
* ``fw/shared/ifl/ifl_parser.c`` - assembles, bounds and decodes incremental
  frames.
* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/easnfw-cloud/app/src/mock_delivery_service.c`` - serializes and gates
  simulated delivery requests.
* ``fw/easnfw-cloud/app/src/mock_delivery.c`` - implements simulated transfer
  identity, offsets and completion checks.

**External dependencies**

* `Zephyr threads
  <https://docs.zephyrproject.org/latest/kernel/services/threads/index.html>`__
  provide worker scheduling and thread lifecycle.
* `Zephyr random API
  <https://docs.zephyrproject.org/latest/services/crypto/random/index.html>`__
  provides the cryptographically secure random bytes requested by the project.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_011_test_cases`. Native tests exercise offline
delivery and a lost acknowledgment. Verification uses a simulated delivery
endpoint that creates no cloud copy.

.. _easnfw_sensor_req_012:

EASNFW-SENSOR-REQ-012: Periodic Acquisition
-------------------------------------------

Context
^^^^^^^

The configured track length and inter-track interval are
``CONFIG_EASNFW_TRACK_LEN_SECONDS`` and
``CONFIG_EASNFW_INTER_TRACK_INTERVAL_SECONDS``. The track is stored using
:ref:`easnfw_sensor_req_006` and uses the PCM pass-through described in
:ref:`easnfw_sensor_req_007`. Instrumented verification images do not
automatically create product records; their tests use disposable records.
An unavailable UTC is a waiting condition. A busy or temporarily unavailable
capture is nonfatal. Storage full and invalid capture parameters are fatal
errors not recoverable by reset; other capture failures are treated as
potentially recoverable by reset.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After scheduling pending records, except in instrumented verification images,
the Cloud Readiness Thread shall start the Periodic Acquisition Thread.

When the Periodic Acquisition Thread runs, it shall:

#. request the current UTC time from EASNFW-CLOUD
#. if UTC is unavailable, retry at the configured polling interval
#. otherwise capture a track using the UTC timestamp and reported source
#. after a successful capture, wait the configured inter-track interval
   before the next track
#. after a capture error, report its classification to the Error Handling
   module and retry at the configured polling interval if acquisition is not
   stopped
#. stop acquiring if acquisition has been stopped

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/cloud_readiness.c`` - polls readiness and starts
  the subsequent workers.
* ``fw/easnfw-sensor/app/src/periodic_acquisition.c`` - queries UTC, schedules
  tracks and classifies capture failures.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.
* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/ifl/thread_ifl_parser.c`` - queues decoded frames from received
  chunks.
* ``fw/shared/ifl/ifl_parser.c`` - assembles, bounds and decodes incremental
  frames.
* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/easnfw-cloud/app/src/connectivity.c`` - maintains LTE registration and
  UTC status.
* ``fw/easnfw-sensor/app/src/acquisition.c`` - coordinates sampling, block
  writes, commit and stop handling.
* ``fw/easnfw-sensor/app/src/sensors.c`` - implements environmental sampling and
  microphone capture.
* ``fw/easnfw-sensor/app/src/record_store.c`` - writes, validates, scans and
  removes record files.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr threads
  <https://docs.zephyrproject.org/latest/kernel/services/threads/index.html>`__
  provide worker scheduling and thread lifecycle.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `nRF Connect SDK 3.4.2 date-time API
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/include/date_time.h>`__
  provides UTC validity and time.
* `Zephyr sensor API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/sensor/index.html>`__
  provides environmental sensor fetch and channel reads.
* `Zephyr I2S API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/audio/i2s.html>`__
  provides microphone stream configuration and reads.
* `Zephyr file systems
  <https://docs.zephyrproject.org/latest/services/storage/file_system/index.html>`__
  provide the mount and file operations used by the project.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_012_test_cases`. Native tests exercise missing
UTC, disconnected operation with valid UTC, retry intervals and acquisition
stop. The board case invokes one capture and does not exercise repeated
thread scheduling.

.. _easnfw_sensor_req_013:

EASNFW-SENSOR-REQ-013: Send a Fatal Snapshot
--------------------------------------------

Context
^^^^^^^

The snapshot and persistence result are described in
:ref:`easnfw_common_req_021`. The command contains a random event identity for
retry detection. Delivery depends on IFL; a failed request is logged and the
local NVS snapshot remains available if it was persisted.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After attempting to persist a fatal snapshot, the Error Handling Thread shall:

#. if IFL initialization succeeded, send the snapshot, persistence result
   and event identity to EASNFW-CLOUD
#. report an unavailable IFL or unsuccessful request as a publication failure

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/error_handling/thread_error_handling.c`` - consumes fatal signals
  and queued errors.
* ``fw/shared/error_handling/error_policy.c`` - selects fatal actions and
  initiates reset or snapshot handling.
* ``fw/shared/error_handling/diagnostic_store.c`` - encodes and persists
  diagnostic snapshots and context.
* ``fw/shared/nvs/nvs_store.c`` - wraps the NVS entry operations.
* ``fw/easnfw-sensor/app/src/diagnostic_publish.c`` - encodes and sends the
  EASNFW-SENSOR fatal publication.
* ``fw/shared/error_handling/diagnostic_message.c`` - encodes and decodes fatal
  publication messages.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.

**External dependencies**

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

See :ref:`easnfw_cloud_req_006_test_cases`. The EASNFW-SENSOR-origin case
uses a synthetic snapshot and does not inject a fatal error or write NVS.

Sensors
========

.. _easnfw_sensor_req_003:

EASNFW-SENSOR-REQ-003: Initialize Sensors
-----------------------------------------

Context
^^^^^^^

The environmental sensor is initialized after mass storage. The microphone
uses 32-bit I2S slots and is configured for the selected sample rate; capture
does not start during initialization.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After mass storage initialization succeeds, the EASNFW-SENSOR main thread
shall initialize the environmental sensor and configure the microphone I2S
receiver. If either operation fails, the main thread shall report
``ERR_SENSORS_INIT_FAILED`` to the Error Handling module.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/main.c`` - runs local startup and supplies the
  acquisition-stop hooks.
* ``fw/easnfw-sensor/app/src/sensors.c`` - implements environmental sampling and
  microphone capture.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr sensor API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/sensor/index.html>`__
  provides environmental sensor fetch and channel reads.
* `Zephyr I2S API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/audio/i2s.html>`__
  provides microphone stream configuration and reads.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_003_test_cases`. Native startup tests exercise
failure reporting and initialization order.

.. _easnfw_sensor_req_004:

EASNFW-SENSOR-REQ-004: Read Environmental Sensor
------------------------------------------------

Context
^^^^^^^

An environmental sample contains temperature in milli-degrees Celsius,
pressure in pascals, relative humidity in milli-percent and gas resistance in
ohms. Conversion to these integer units truncates toward zero. Gas resistance
is not a VOC concentration. A fetch returning ``-EIO`` is retried at most
twice, with 250 ms between attempts.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When an environmental sample is requested, the Sensors module shall:

#. if sensor initialization has not succeeded, return an error
#. fetch temperature, pressure, relative humidity and gas resistance
#. if the fetch fails with ``-EIO``, retry as described in the context
#. if the fetch, a channel read or conversion fails, return an error without
   updating the destination sample
#. otherwise return the converted sample

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/sensors.c`` - implements environmental sampling and
  microphone capture.

**External dependencies**

* `Zephyr sensor API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/sensor/index.html>`__
  provides environmental sensor fetch and channel reads.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_004_test_cases`. Native tests exercise conversion
and read failures.

.. _easnfw_sensor_req_005:

EASNFW-SENSOR-REQ-005: Read Microphone Blocks
---------------------------------------------

Context
^^^^^^^

The microphone supplies 32-bit I2S words. One block contains
``CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK`` words. Startup discards at least two
blocks and at least 20 ms of samples. The PCM16 result retains the upper 16
bits of each word; no additional audio processing is performed.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When microphone capture is requested, the Sensors module shall:

#. start I2S reception and discard the startup blocks
#. for each block read, return a PCM16 sample for each received I2S word
#. if starting, reading or stopping fails, return an error
#. if stopping fails, reject further capture requests until reset

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/sensors.c`` - implements environmental sampling and
  microphone capture.

**External dependencies**

* `Zephyr I2S API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/audio/i2s.html>`__
  provides microphone stream configuration and reads.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_005_test_cases`. Native tests exercise conversion,
warmup and error paths. The board case does not establish signal quality or
validate the sample rate.

.. _easnfw_sensor_req_007:

EASNFW-SENSOR-REQ-007: Capture a Record
---------------------------------------

Context
^^^^^^^

A capture request supplies a UTC timestamp, its best-effort source and a duration.
The configuration fingerprint and processing revision are described in
:ref:`record_storage_objects`. The placeholder
audio processing copies PCM16 samples without modification. A stop request
is latched until reset. A failure during footer sync or close can leave a
valid record despite an error return.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a record capture is requested, the Acquisition module shall:

#. reject the request if a stop request has already been latched
#. read an environmental sample and start a new record
#. record the timestamp source, configuration fingerprint and processing revision
#. capture and append the requested number of PCM16 samples
#. check for a stop request before each block, after each read and before
   committing
#. stop microphone capture and commit the record when capture succeeds
#. otherwise stop microphone capture if started, retain the file and return
   an error

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/acquisition.c`` - coordinates sampling, block
  writes, commit and stop handling.
* ``fw/easnfw-sensor/app/acquisition_config.cmake`` - generates the acquisition
  configuration fingerprint.
* ``fw/easnfw-sensor/app/src/sensors.c`` - implements environmental sampling and
  microphone capture.
* ``fw/easnfw-sensor/app/src/record_store.c`` - writes, validates, scans and
  removes record files.

**External dependencies**

* `Zephyr sensor API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/sensor/index.html>`__
  provides environmental sensor fetch and channel reads.
* `Zephyr I2S API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/audio/i2s.html>`__
  provides microphone stream configuration and reads.
* `Zephyr file systems
  <https://docs.zephyrproject.org/latest/services/storage/file_system/index.html>`__
  provide the mount and file operations used by the project.
* `Zephyr random API
  <https://docs.zephyrproject.org/latest/services/crypto/random/index.html>`__
  provides the cryptographically secure random bytes requested by the project.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_007_test_cases`. Native tests exercise exact PCM16
contents, partial final blocks, metadata, read failure and a stop during
capture. The board cases validate disposable records and sample counts, not
audio quality.

.. _easnfw_sensor_req_009:

EASNFW-SENSOR-REQ-009: Stop Acquisition on Peer Request
-------------------------------------------------------

Context
^^^^^^^

The stop request is latched until EASNFW-SENSOR resets. An in-progress I2S
read or filesystem operation cannot be interrupted, and a commit already in
progress may complete.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL Command RX Thread receives ``IFL_CMD_STOP_ACQUISITION``, it shall:

#. reject a request containing a payload
#. otherwise latch an acquisition stop request and acknowledge the command

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/easnfw-sensor/app/src/main.c`` - runs local startup and supplies the
  acquisition-stop hooks.
* ``fw/easnfw-sensor/app/src/acquisition.c`` - coordinates sampling, block
  writes, commit and stop handling.
* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_sensor_req_009_test_cases`. Native tests exercise invalid
payload rejection and the command response.

Error Handling
==============

.. _easnfw_sensor_req_001:

EASNFW-SENSOR-REQ-001: Error Handling Thread
--------------------------------------------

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

See :ref:`easnfw_sensor_req_001_test_cases`. The native test exercises the
shared Error Handling Thread and logging backend with one nonfatal error; it
does not inspect a hardware logging transport.

..
   .. _sensor_req_img_confirm:

   SENSOR-REQ-001: Image Confirmation
   ----------------------------------

   Requirement Statement
   ^^^^^^^^^^^^^^^^^^^^^

   When EASNFW-SENSOR application code starts executing, EASNFW-SENSOR shall mark
   the currently running image as confirmed.

   Verification
   ^^^^^^^^^^^^

   **SENSOR-REQ-001-TC-001: image confirmed**

   Procedure:

   #. **EASNFW-CLI:** Get EASNFW-SENSOR's version.
   #. **EASNFW-CLI:** Populate EASNFW-SENSOR's secondary slot with a valid image
      with a version different than the currently running image's one
   #. **EASNFW-CLI:** Mark the image in the secondary slot as pending
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's version
   #. **EASNFW-CLI:** Resume EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait 5 seconds (enough for EASNFW-SENSOR to confirm the new
      image)
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's version

   Expected results:

   * EASNFW-SENSOR's version reported after the first reset is different than the
   one reported before the first reset and equal to the version of the image put
   in the secondary slot.
   * EASNFW-SENSOR's version reported after the second reset is the same as the
   one reported after the first reset.

   **Commands that need to be exposed by EASNFW-SENSOR:**

   * ``get_easnfwsensor_version``: get EASNFW-SENSOR's version
   * ``populate_secondary_slot <img-fragment>``: populate EASNFW-SENSOR's
   secondary slot with a fragment of the target candidate image
   (``<img-fragment>``), may need additional arguments to coordinate the
   transmission of the full image, offsets etc.
   * ``request_upgrade``: mark image in EASNFW-SENSOR's secondary slot as pending
   * ``reset_easnfwsensor``: reset EASNFW-SENSOR
   * ``resume_easnfwsensor``: resume EASNFW-SENSOR after it is ready to receive
   commands

   **Events that need to be logged by EASNFW-SENSOR:**

   * EASNFW-SENSOR ready to receive commands from EASNFW-CLI

   Comments
   ^^^^^^^^

   This requirement is needed to prevent mcuboot from trying to roll back to an
   older image at the next reset. See `boot_write_img_confirmed()`_.

   .. _boot_write_img_confirmed(): https://docs.zephyrproject.org/latest/doxygen/html/group__mcuboot__api.html#ga95ccc9e1c7460fec16b9ce9ac8ad7a72

   .. _sensor_req_nvs_init:

   SENSOR-REQ-002: NVS Initialization
   ----------------------------------

   Requirement Statement
   ^^^^^^^^^^^^^^^^^^^^^

   After the step specified by :ref:`sensor_req_img_confirm`, EASNFW-SENSOR shall
   initialize NVS, and if NVS initialization suceeds, test if NVS can be read from
   and written to by reading
   :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` and
   then clearing it, and save the results as described in
   :c:struct:`easnfw_nvs_init_results`.

   Verification
   ^^^^^^^^^^^^

   **SENSOR-REQ-002-TC-001: NVS initialized and reset reason cleared**

   Procedure:

   #. **EASNFW-CLI:** Set
      :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` to a known
      reset reason
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's :c:struct:`easnfw_nvs_init_results`

   Expected results:

   * :c:member:`easnfw_nvs_init_results.init_stat`, :c:member:`easnfw_nvs_init_results.rd_stat`,
   and :c:member:`easnfw_nvs_init_results.wr_stat` indicate success.
   * :c:member:`easnfw_nvs_init_results.reset_reas` is equal to the reset reason set in
   the first step.

   **SENSOR-REQ-002-TC-002: NVS initialization failure**

   Procedure:

   #. **EASNFW-CLI:** Configure the test fixture so that NVS initialization fails
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's :c:struct:`easnfw_nvs_init_results`

   Expected results:

   * :c:member:`easnfw_nvs_init_results.init_stat` indicates failure.

   **SENSOR-REQ-002-TC-003: NVS read failure**

   Procedure:

   #. **EASNFW-CLI:** Configure the test fixture so that reading
      :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` fails
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's :c:struct:`easnfw_nvs_init_results`

   Expected results:

   * :c:member:`easnfw_nvs_init_results.init_stat` indicates success.
   * :c:member:`easnfw_nvs_init_results.rd_stat` indicates failure.

   **SENSOR-REQ-002-TC-004: NVS write failure**

   Procedure:

   #. **EASNFW-CLI:** Set
      :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` to a known
      reset reason
   #. **EASNFW-CLI:** Configure the test fixture so that clearing
      :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` fails
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's :c:struct:`easnfw_nvs_init_results`

   Expected results:

   * :c:member:`easnfw_nvs_init_results.init_stat` indicates success.
   * :c:member:`easnfw_nvs_init_results.rd_stat` indicates success.
   * :c:member:`easnfw_nvs_init_results.wr_stat` indicates failure.
   * :c:member:`easnfw_nvs_init_results.reset_reas` is equal to the reset reason set in
   the first step.

   **Commands that need to be exposed by EASNFW-SENSOR:**

   * ``set_nvs_entry <entry> <value>``: set an NVS entry to a value
   * ``set_nvs_test_failure <operation>``: configure the test fixture to fail the
   specified NVS operation (initialization, read, or write)
   * ``reset_easnfwsensor``: reset EASNFW-SENSOR
   * ``get_nvs_init_results``: get the saved :c:struct:`easnfw_nvs_init_results`

   **Events that need to be logged by EASNFW-SENSOR:**

   * EASNFW-SENSOR ready to receive commands from EASNFW-CLI

   Comments
   ^^^^^^^^

   The test fixture needs to support setting the reset reason, forcing NVS
   initialization, read, and write failures, and retrieving the saved
   :c:struct:`easnfw_nvs_init_results`. The write-failure test also assumes the
   reset-reason entry remains present when clearing it fails.


   .. _sensor_req_mass_storage_init:

   SENSOR-REQ-003: Mass Storage Initialization
   -------------------------------------------

   After the step specified by :ref:`sensor_req_nvs_init`, EASNFW-SENSOR shall
   initialize Mass Storage, test if Mass Storage can be read from and written to,
   and save the results as described in 

   .. _sensor_req_audio_sensor_init:

   SENSOR-REQ-004: Audio Sensor Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by
   :ref:`ensor_req_mass_storage_initialization`, EASNFW-SENSOR shall initialize
   the audio sensor, test if audio samples can be captured using the audio sensor,
   and save the results, and save the results as specified in
   :ref:`aux_audio_sensor_init_status`.

   .. _sensor_req_env_sensor_init:

   SENSOR-REQ-005: Environmental Sensor Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by
   :ref:`sensor_req_audio_sensor_init`, EASNFW-SENSOR shall initialize
   the environmental sensor, test if temperature, humidity, pressure and VOCs
   samples can be captured using the environmental sensor, and save the results as
   specified in :ref:`aux_env_sensor_init_status`.

   .. _sensor_req_ifl_init:

   SENSOR-REQ-006: Inter-Firmware Link Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by :ref:`sensor_req_env_sensor_init`,
   EASNFW-SENSOR shall initialize the Inter-Firmware Link UART port/device, test communication
   with EASNFW-CLOUD by trying to obtain EASNFW-CLOUD's version and the value of
   nRF9151's RESETREAS register through Inter-Firmware Link up to 10 times, and save the results
   as specified in :ref:`aux_ifl_init_status`.

   EASNFW-SENSOR shall wait :math:`t=c` seconds between each attempt, where
   :math:`c` is the attempts count (how many attempts have been made).

   SENSOR-REQ-007: LTE-M Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by :ref:`sensor_req_ifl_init`, if
   communication with EASNFW-CLOUD is successful, EASNFW-SENSOR shall request
   EASNFW-CLOUD to initialize LTE-M and connect to the internet.

   If LTE-M initialization or internet connection fails because of a transient
   issue, EASNFW-SENSOR shall retry the request until it succeeds. (Because the
   issue is transient, the request is expected to succeed at some point.)

   If LTE-M initialization or internet connection fails because of a permanent
   issue, EASNFW-SENSOR shall save relevant information about the failure as
   specified in :ref:`aux_lte_m_init_status` and enter Diagnostic State.

   SENSOR-REQ-008: UTC Time Synchronization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   If LTE-M initialization and internet connection succeeds, EASNFW-SENSOR shall
   request EASNFW-CLOUD to obtain UTC time.

   If UTC time obtaining fails because of a transient issue, EASNFW-SENSOR shall
   retry the request until it succeeds. (Because the issue is transient, the
   request is expected to succeed at some point.)

   If UTC time obtaining fails because of a permanent issue, EASNFW-SENSOR shall
   save this result.

   SENSOR-REQ-009: Power-On Log Payload Queueing
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   If LTE-M initialization and internet connection succeeds, EASNFW-SENSOR shall
   request EASNFW-CLOUD to queue the transmission of the
   :ref:`payload_power_on_log` to the cloud platform.

   SENSOR-REQ-010: Initialization Error Handling
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   only reset after power-on log payload was transmitted, bounded wait

   SENSOR-REQ-009: Pending Ecoacoustic Record Payloads Queueing
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   only dependent on LTE-M connection initialization
   and Inter-Firmware Link initialization and mass storage initialization
   queue only!
   need to think about

   Operational Mode
   ----------------



   EASNFW-CLOUD Requirements
   =========================

   Inter-Firmware Link Requirements
   ======================================

.. TBD