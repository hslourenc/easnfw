*******
Objects
*******

This chapter lists the modules, threads, queues, semaphores, mutexes and other
objects referenced in the requirements. The **Firmware** column indicates in
which firmware each object exists. See :doc:`data_dictionary` for the
variables, constants and structures they use.

Modules
=======

.. list-table::
   :header-rows: 1
   :widths: 18 10 32 40

   * - Module
     - Firmware
     - Initialized by
     - Description
   * - Initialization module
     - Both
     - Auto-initialized when the application is booted
     - Initializes the other modules and handles ``IFL_CMD_FW_INFO``
   * - NVS module
     - Both
     - Initialization module; see :ref:`easnfw_common_req_020`
     - Persists application entries in the NVS flash partition
   * - Connectivity module
     - EASNFW-CLOUD
     - EASNFW-CLOUD application after common initialization
     - Starts the modem and reports LTE registration and UTC status
   * - Mass Storage module
     - EASNFW-SENSOR
     - EASNFW-SENSOR main thread after common initialization
     - Mounts the existing SD filesystem without formatting it
   * - Record Storage module
     - EASNFW-SENSOR
     - Used on request after mass storage initialization
     - Writes, validates and scans versioned records
   * - Firmware Update Receiver module
     - Both
     - Enabled by default
     - Stages a candidate and handles session-bound activation and reboot requests
   * - Sensors module
     - EASNFW-SENSOR
     - EASNFW-SENSOR main thread after mass storage initialization
     - Initializes the environmental sensor and microphone and serves
       environmental and audio sample requests
   * - Acquisition module
     - EASNFW-SENSOR
     - Used on request after sensor and mass storage initialization
     - Captures one environmental and audio record
   * - Cloud Readiness module
     - EASNFW-SENSOR
     - EASNFW-SENSOR main thread after sensor initialization
     - Polls for initial EASNFW-CLOUD LTE registration and UTC readiness
   * - Error Handling module
     - Both
     - Initialization module; see :ref:`easnfw_common_req_011`
     - Latches fatal errors and queues nonfatal errors for handling
   * - IFL module
     - Both
     - Initialization module; see :ref:`easnfw_common_req_012`
     - Inter-Firmware Link: transmits and receives commands, acknowledgements
       and responses through the IFL UART interface
   * - IFL UART module
     - Both
     - Initialization module, as part of the IFL module initialization; see
       :ref:`easnfw_common_req_012`
     - Owns the UART interface used by the IFL module, transmits frames,
       handles its events and passes received data to the IFL Frame Parser
       Thread

Sensor Requests
===============

The Sensors module handles environmental sample requests and microphone
start, block-read and stop requests from application threads. Verification
images also expose these operations through EASNFW-SENSOR-SHELL.

.. _record_storage_objects:

Record Storage
==============

The record storage interface writes records incrementally under
``/SD:/EASNFW``. A record contains versioned metadata, PCM16 bytes and a
commit footer with a CRC. New version 3 records include a random 128-bit
identity, acquisition configuration fingerprint, processing revision and
best-effort UTC source in their CRC-protected header. Versions 1 and 2 remain
readable; version 1 has no persistent identity. A scan reports valid, invalid
and unsupported records without modifying them. A separate cleanup removes
definitively invalid product records after closing the scan and revalidating
under storage exclusion. It retains valid and unsupported records and reports
filesystem errors. After initial EASNFW-CLOUD readiness, the delivery worker
cleans up invalid product records and scans for pending records with persistent
identities. Normal builds have no backend, so valid records remain on the
card. Instrumented verification images do not automatically deliver product
records. Natural verification images do; their simulated backend creates no
cloud copy.

The version 3 header is 100 bytes, followed by little-endian PCM16 audio and a
12-byte commit footer. Offsets 0–59 retain the version 2 fields. Bytes 60–91
hold the raw SHA-256 configuration fingerprint; bytes 92–95 hold the
little-endian processing revision; byte 96 holds the UTC source (0 unknown,
1 modem, 2 NTP, 3 external); bytes 97–99 are reserved. The footer records
the audio length and the CRC32 over the header and audio. Audio byte length
and sample rate specify the actual capture duration, independently of the
configured duration.

The fingerprint schema is ``easnfw-acquisition-v1``. CMake writes its exact
UTF-8 input to ``acquisition-config-v1.txt`` in the application build
directory and prints its SHA-256 at configuration time. It consists of the
schema name and then the ordered ``CONFIG_...=value`` lines defined in
``fw/easnfw-sensor/app/acquisition_config.cmake``, each terminated by a
line feed; disabled or undefined values are empty. These lines cover audio
sample rate and block size, track duration and interval, and BME680
oversampling, filter and heater settings. Preserve this file with the build
artifacts to map a fingerprint to its settings; its SHA-256 reproduces the
recorded bytes. It does not encode arbitrary source, SDK or hardware changes.
Processing revision 1 identifies the current PCM16 pass-through; update the
revision when the processing algorithm changes.

Verification builds use a separate ``/SD:/EASNTST`` namespace. Verification
cleanup removes only a file created by that boot; a reset or cleanup failure
can leave a disposable record in this directory.

Record filenames use eight hexadecimal digits and ``.REC``. Existing filenames
are not replaced. FAT does not provide exclusive creation, so all writers to
this directory must use the record storage interface and the card must not be
modified externally while mounted. A close failure makes the interface
unavailable until reset. A successful sync and CRC check cannot guarantee
recovery from all power-loss or FAT corruption scenarios.

.. _objects_cloud_payloads:

Cloud Payloads: Implemented State and Target
============================================

The current firmware has no production application-cloud transport. The
normal EASNFW-CLOUD and EASNFW-SENSOR images compile unavailable backend
adapters that return ``-ENOTSUP``. Verification images replace selected
adapters with in-memory protocol mocks. A mock acknowledgement means only
that the mock accepted a transfer; it does not create a cloud copy, establish
durable remote storage or verify a production cloud schema.

The payload names below distinguish a local or simulated implementation from
the intended cloud-facing data. The generic payload and ecoacoustic-record
definitions in :ref:`section_data_types` are conceptual and do not imply that
the production cloud path exists.

.. list-table::
   :header-rows: 1
   :widths: 18 42 40

   * - Data
     - Implemented representation and path
     - Cloud-facing state
   * - Power-on payload
     - A version byte, component byte, firmware-version length byte, a
       four-byte little-endian hardware reset-cause bitmask, then the
       non-terminated firmware-version bytes. EASNFW-CLOUD queues it after
       modem initialization and before LTE setup; EASNFW-SENSOR queues it
       after observing initial LTE and UTC readiness. Both retain it in RAM
       pending a simulated-delivery acknowledgement. See
       :ref:`easnfw_cloud_req_005` and :ref:`easnfw_sensor_req_011`.
     - Neither image sends it to a production cloud service. The verification
       mock can acknowledge it but does not retain a copy; a reset loses the
       pending state.
   * - Ecoacoustic record
     - EASNFW-SENSOR stores versioned local records containing acquisition
       metadata, environmental measurements and PCM16 audio, followed by a
       CRC-protected commit footer. Product records are under
       ``/SD:/EASNFW``. Versions 2 and 3 include a stable 128-bit identity;
       version 1 remains readable. See :ref:`record_storage_objects` and
       :ref:`easnfw_sensor_req_006`.
     - The firmware does not serialize or send a production cloud-record
       payload. Valid product records are not removed in normal builds because
       no delivery acknowledgement is available. The simulated verification
       protocol does not create remote storage. Durable cloud retention is
       therefore an intended platform outcome, not behavior established by
       this implementation. The actual IFL chunk flow is described in
       :ref:`design_record_transfer`.
   * - Fatal diagnostic and debug aggregate
     - The reporting image first attempts to persist a local fatal snapshot.
       EASNFW-SENSOR sends an encoded diagnostic message over IFL;
       EASNFW-CLOUD queues it in RAM and combines it with peer diagnostic
       context or an explicit peer-query error. The aggregate contains a
       format version, peer-context availability and error, the diagnostic
       message and encoded peer context. Queue capacity and recent-identity
       tracking are volatile. See :ref:`easnfw_common_req_021`,
       :ref:`easnfw_sensor_req_013` and :ref:`easnfw_cloud_req_006`.
     - The normal backend is unavailable, so cloud debug delivery remains
       pending and retries; a reset loses queued messages and recent
       duplicate-detection state. Verification acknowledgements do not
       establish that a remote diagnostic was stored.
   * - Connectivity status and UTC
     - EASNFW-CLOUD returns an IFL status response containing LTE registration
       state, the latest modem setup error, UTC validity, UTC milliseconds and
       the best-effort synchronization source when available. It is queried by EASNFW-SENSOR, not uploaded as a
       cloud payload. See :ref:`easnfw_cloud_req_002`.
     - LTE-M registration and the date-time service are implemented. An
       authenticated application-cloud service or application data upload
       path is not. The configured NTP fallback is a time service, not the
       cloud payload backend.
   * - Firmware candidate
     - When enabled, the coordinator obtains a manifest and bounded image
       fragments through its source interface, then stages them in a local
       or peer MCUboot slot. The verification source is simulated and
       volatile; receiver status and transfer operations cross IFL for an
       EASNFW-SENSOR target. See :ref:`easnfw_cloud_req_007`.
     - This is a simulated update-source protocol, not production cloud
       discovery or authorization. The normal source adapter is unavailable.
       Candidate signing, MCUboot image validation and trial behavior are
       separate from the source's claims; see
       :ref:`experimental_automatic_update`.

The IFL requests used for these operations, including firmware information,
diagnostic context, simulated delivery and update receiver commands, are
inter-firmware messages rather than cloud payloads. See
:ref:`objects_ifl_command_handlers` and :ref:`ifl_wire_format`.

Threads
=======

.. list-table::
   :header-rows: 1
   :widths: 15 8 20 22 35

   * - Thread
     - Firmware
     - Created and started by
     - Communication objects
     - Description
   * - Error Handling Thread
     - Both
     - Initialization module; see :ref:`easnfw_common_req_011`
     - Gets from the Error Handling Queue and receives the fatal signal
     - Logs nonfatal errors and handles the first fatal error; see
       :ref:`easnfw_common_req_021`
   * - Connectivity Thread
     - EASNFW-CLOUD
     - Connectivity module
     - Receives LTE registration events from the LTE link-control library
     - Starts the modem and periodically requests UTC when registered and time
       is unavailable
   * - Debug Payload Thread
     - EASNFW-CLOUD
     - EASNFW-CLOUD application after common initialization
     - Gets fatal-event messages from the bounded debug queue and requests
       peer context through IFL
     - Aggregates and retries debug delivery; see
       :ref:`easnfw_cloud_req_006`
   * - Cloud Readiness Thread
     - EASNFW-SENSOR
     - Cloud Readiness module
     - Requests connectivity status through IFL
     - Waits for the initial LTE and UTC readiness milestone; see
       :ref:`easnfw_sensor_req_008`
   * - Record Delivery Thread
     - EASNFW-SENSOR
     - Record Delivery module
     - Reads product records and transmits through IFL
     - Retries pending records with persistent identities; no backend is available in normal
       builds; see :ref:`easnfw_sensor_req_010`
   * - Update Service Thread
     - EASNFW-CLOUD
     - EASNFW-CLOUD application
     - Polls the update source and communicates with the firmware
       update receivers and EASNFW-SENSOR pause endpoint
     - Stages candidates and coordinates activation; see
       :ref:`easnfw_cloud_req_007`
   * - Periodic Acquisition Thread
     - EASNFW-SENSOR
     - Cloud Readiness Thread
     - Requests UTC through IFL and writes product records
     - Periodically captures and stores tracks; see :ref:`easnfw_sensor_req_012`
   * - IFL Command TX Thread
     - Both
     - Initialization module, as part of the IFL module initialization; see
       :ref:`easnfw_common_req_012`
     - Gets from the IFL Command TX Message Queue and the IFL Command TX Reply
       Queue; gives ``msg_start_handle_sem`` and
       ``msg_finish_handle_sem``; transmits through the IFL UART module
     - Transmits the commands in the IFL Command TX Message Queue and
       handles their acknowledgements and responses; see
       :ref:`easnfw_common_req_004`
   * - IFL Command RX Thread
     - Both
     - Initialization module, as part of the IFL module initialization; see
       :ref:`easnfw_common_req_012`
     - Gets from the IFL Command RX Message Queue; transmits through the IFL
       UART module
     - Handles the commands received through IFL and transmits their
       acknowledgements and responses; see
       :ref:`easnfw_common_req_005`
   * - IFL Frame Parser Thread
     - Both
     - Initialization module, as part of the IFL module initialization; see
       :ref:`easnfw_common_req_012`
     - Gets from the IFL UART RX Chunk Queue; puts in the IFL Command RX
       Message Queue and the IFL Command TX Reply Queue
     - Assembles the frames from the data received through IFL and delivers
       them; see :ref:`easnfw_common_req_015`

No thread is paused, resumed or aborted by another module or thread. The IFL
threads wait at a startup gate and exit without processing work if
initialization fails; see :ref:`easnfw_common_req_012`.

.. _objects_ifl_command_handlers:

IFL Command Handler Map
=======================

The IFL Command RX Thread invokes the handler mapped to a received command as
specified in :ref:`easnfw_common_req_005`. Each handler's behavior is specified
by its own requirement, including safety when the command is repeated after an
interruption or reset. Volatile duplicate detection alone cannot provide this
safety across a receiver reset.

.. list-table::
   :header-rows: 1
   :widths: 20 30 12 18 20

   * - Command
     - Handler
     - Firmware
     - Owner
     - Requirement
   * - ``IFL_CMD_FW_INFO``
     - Firmware Information Command Handler
     - Both
     - Initialization module
     - :ref:`easnfw_common_req_014`
   * - ``IFL_CMD_CLOUD_STATUS``
     - Connectivity Status Command Handler
     - EASNFW-CLOUD
     - Connectivity module
     - :ref:`easnfw_cloud_req_002`
   * - ``IFL_CMD_STOP_ACQUISITION``
     - Acquisition Stop Command Handler
     - EASNFW-SENSOR
     - IFL Command RX Thread
     - :ref:`easnfw_sensor_req_009`
   * - ``IFL_CMD_DIAGNOSTIC_CONTEXT``
     - Diagnostic Context Command Handler
     - Both
     - IFL Command RX Thread
     - :ref:`easnfw_common_req_022`
   * - ``IFL_CMD_MOCK_DELIVERY``
     - Simulated Delivery Command Handler
     - EASNFW-CLOUD
     - IFL Command RX Thread
     - :ref:`easnfw_cloud_req_004`
   * - ``IFL_CMD_DIAGNOSTIC_PUBLISH``
     - Diagnostic Publication Command Handler
     - EASNFW-CLOUD
     - IFL Command RX Thread
     - :ref:`easnfw_cloud_req_006`
   * - ``IFL_CMD_VERIFICATION``
     - Verification Command Handler
     - Both, verification images only
     - Verification infrastructure
     - :ref:`easnfw_common_req_019`

.. _objects_ifl_uart_events:

IFL UART Events
===============

The events of the UART interface used by the IFL module are reported by the
UART driver to the IFL UART module, from interrupt context. They are handled
by the requirements below.

.. list-table::
   :header-rows: 1
   :widths: 25 12 33 30

   * - Event
     - Firmware
     - Description
     - Requirement
   * - ``UART_RX_RDY``
     - Both
     - Data was received
     - :ref:`easnfw_common_req_006`
   * - ``UART_RX_BUF_REQUEST``
     - Both
     - The UART driver requests a new reception buffer
     - :ref:`easnfw_common_req_007`
   * - ``UART_RX_BUF_RELEASED``
     - Both
     - The UART driver finished using a reception buffer
     - :ref:`easnfw_common_req_008`
   * - ``UART_RX_STOPPED``
     - Both
     - The reception was stopped because of an error
     - :ref:`easnfw_common_req_009`
   * - ``UART_RX_DISABLED``
     - Both
     - The reception was disabled
     - :ref:`easnfw_common_req_010`
   * - ``UART_TX_DONE``
     - Both
     - The frame transmission completed
     - :ref:`easnfw_common_req_017`
   * - ``UART_TX_ABORTED``
     - Both
     - The frame transmission was aborted
     - :ref:`easnfw_common_req_018`

Message Queues
==============

.. list-table::
   :header-rows: 1
   :widths: 16 8 14 20 20 22

   * - Message queue
     - Firmware
     - Message format
     - Put by
     - Gotten by
     - Description
   * - Error Handling Queue
     - Both
     - Errors (``ERR_...``); see :ref:`dd_constants`
     - Initialization module (:ref:`easnfw_common_req_012`,
       :ref:`easnfw_common_req_013`); IFL Command RX Thread
       (:ref:`easnfw_common_req_005`); IFL Command TX Thread
       (:ref:`easnfw_common_req_004`); IFL Frame Parser Thread
       (:ref:`easnfw_common_req_015`); IFL UART module
       (:ref:`easnfw_common_req_006`, :ref:`easnfw_common_req_009`,
       :ref:`easnfw_common_req_010`, :ref:`easnfw_common_req_016`)
     - Error Handling Thread
     - Errors to be handled by the Error Handling Thread
   * - IFL UART RX Chunk Queue
     - Both
     - ``ifl_chunk_msgq_data``; see :ref:`dd_ifl_chunk_msgq_data`
     - IFL UART module (:ref:`easnfw_common_req_006`)
     - IFL Frame Parser Thread
     - Chunks of data received through IFL, tagged with the loss count
   * - IFL Command TX Message Queue
     - Both
     - ``ifl_tx_msgq_data``; see :ref:`dd_ifl_tx_msgq_data`
     - IFL module, on behalf of the requester of a transmission
       (:ref:`easnfw_common_req_002`, :ref:`easnfw_common_req_003`)
     - IFL Command TX Thread
     - Commands to be transmitted through IFL
   * - IFL Command RX Message Queue
     - Both
     - ``ifl_rx_msgq_data``; see :ref:`dd_ifl_rx_msgq_data`
     - IFL Frame Parser Thread (:ref:`easnfw_common_req_015`)
     - IFL Command RX Thread
     - Decoded, structurally valid and CRC-checked frames received through IFL
       that are not acknowledgements or responses
   * - IFL Command TX Reply Queue
     - Both
     - ``ifl_rx_msgq_data``; see :ref:`dd_ifl_rx_msgq_data`
     - IFL Frame Parser Thread (:ref:`easnfw_common_req_015`)
     - IFL Command TX Thread
     - Decoded, structurally valid and CRC-checked acknowledgement and response
       frames received through IFL

Size the IFL UART RX Chunk Queue to accommodate expected data bursts and the
longest expected scheduling delay of the IFL Frame Parser Thread at 1 Mbaud.
A larger queue reduces, but does not eliminate, the possibility of data loss.

Semaphores
==========

Each synchronous transmission request has its own binary semaphores, created
with an initial count of ``0`` and a count limit of ``1`` in its completion
record (see :ref:`easnfw_common_req_002`). ``ifl_uart_tx_event_sem`` is created
with the same initial count and limit during IFL initialization.

.. list-table::
   :header-rows: 1
   :widths: 18 8 24 24 26

   * - Semaphore
     - Firmware
     - Given by
     - Taken by
     - Description
   * - ``msg_start_handle_sem``
     - Both
     - IFL Command TX Thread, when it starts handling a synchronous
       transmission request that has not timed out (:ref:`easnfw_common_req_004`)
     - IFL module, on behalf of the requester (:ref:`easnfw_common_req_002`)
     - Signals that the message was taken from the IFL Command TX Message Queue
   * - ``msg_finish_handle_sem``
     - Both
     - IFL Command TX Thread, when it finishes handling a synchronous
       transmission request that has not timed out (:ref:`easnfw_common_req_004`)
     - IFL module, on behalf of the requester (:ref:`easnfw_common_req_002`)
     - Signals that the transmission finished
   * - ``ifl_uart_tx_event_sem``
     - Both
     - IFL UART module, when the active transmission completes or aborts
     - IFL UART module, on behalf of the transmitting thread
     - Signals a UART transmission terminal event; see
       :ref:`easnfw_common_req_016`

Mutexes
=======

.. list-table::
   :header-rows: 1
   :widths: 18 8 24 50

   * - Mutex
     - Firmware
     - Owned by
     - Description
   * - ``ifl_sync_tx_mutex``
     - Both
     - IFL module (locked and unlocked on behalf of the requester of a
       synchronous transmission, see :ref:`easnfw_common_req_002`)
     - Serializes synchronous IFL transmission requests
   * - ``ifl_uart_tx_mutex``
     - Both
     - IFL UART module on behalf of the IFL Command TX Thread or IFL Command
       RX Thread; see :ref:`easnfw_common_req_016`
     - Prevents the frames transmitted by the two threads from interleaving in
       the IFL UART interface
