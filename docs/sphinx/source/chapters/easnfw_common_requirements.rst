**************************
EASNFW-COMMON Requirements
**************************

These requirements apply to both EASNFW-SENSOR and EASNFW-CLOUD.

Variables, constants and structures are described in :doc:`data_dictionary`,
and objects such as threads, queues and semaphores in :doc:`objects`.

The external API links below describe upstream facilities. Zephyr and MCUboot
links are not pinned to the SDK version; the project targets nRF Connect SDK
3.4.2 (see ``README.md``). They do not establish behavior on a particular
board or prove that a requirement has been verified.

Initialization
==============

.. _easnfw_common_req_020:

EASNFW-COMMON-REQ-020: NVS Initialization
-----------------------------------------

Context
^^^^^^^

The NVS module uses the ``storage_partition`` flash partition. Its initialization
result is independent of the IFL initialization result.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the application is booted, the Initialization module shall:

#. initialize the NVS module before initializing the Error Handling module
#. if NVS initialization fails, log the failure and, if Error Handling module
   initialization succeeds, report ``ERR_NVS_INIT_FAILED`` to the Error
   Handling module
#. if Error Handling module initialization succeeds, continue with IFL
   initialization
#. if NVS initialization failed and Error Handling module initialization
   succeeded, return the NVS initialization error

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/initialization/initialization.c`` - orders common initialization
  and error reporting.
* ``fw/shared/nvs/nvs_store.c`` - wraps the NVS entry operations.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.

**External dependencies**

* `Zephyr NVS
  <https://docs.zephyrproject.org/latest/services/storage/nvs/nvs.html>`__
  stores the project's flash-backed entries.

Verification
^^^^^^^^^^^^

Native initialization tests check successful initialization order and error
reporting when the simulated NVS partition cannot be mounted.
:ref:`easnfw_common_req_020_test_cases` checks successful mounts on the boards.

.. _easnfw_common_req_011:

EASNFW-COMMON-REQ-011: Error Handling Module Initialization
-----------------------------------------------------------

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the application is booted, the Initialization module shall initialize the
Error Handling module by ensuring the Error Handling Queue is ready for use
and, if it is ready, creating and starting the Error Handling Thread.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/initialization/initialization.c`` - orders common initialization
  and error reporting.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.
* ``fw/shared/error_handling/thread_error_handling.c`` - consumes fatal signals
  and queued errors.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr threads
  <https://docs.zephyrproject.org/latest/kernel/services/threads/index.html>`__
  provide worker scheduling and thread lifecycle.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_011_test_cases` inspect the Error Handling Queue
configuration and Error Handling Thread state after initialization. They do
not exercise a queue initialization failure or prove subsequent thread
behavior. The EASNFW-CLOUD case requires an operational IFL connection.

.. _easnfw_common_req_021:

EASNFW-COMMON-REQ-021: Fatal Error Latching and Reset
------------------------------------------------------

Context
^^^^^^^

The fatal errors recoverable by reset are ``ERR_IFL_INIT_FAILED``,
``ERR_IFL_RX_UART_ENABLE_FAILED``, ``ERR_MASS_STORAGE_INIT_FAILED`` and
``ERR_SENSORS_INIT_FAILED`` and ``ERR_ACQUISITION_FAILED``.
``ERR_NVS_INIT_FAILED``, ``ERR_ACQUISITION_BLOCKED`` and
``ERR_MODEM_INIT_FAILED`` are fatal and not recoverable by the application's
reset policy. Other currently defined errors are nonfatal.

The modem error represents a terminal library-initialization failure, not a
transient retry or LTE registration loss; see :ref:`easnfw_cloud_req_002`.
The non-reset policy does not disable the independent trial watchdog:
an unconfirmed image remains subject to watchdog reset and MCUboot rollback.

The fatal signal is separate from the bounded Error Handling Queue. The first
fatal error reported in a boot determines the recovery action; later fatal
errors are coalesced. In verification images, a genuine fatal error takes
precedence over an injected fatal error. The reset history contains the last five
application-triggered reset uptimes and their most recent cause, persisted as
one versioned, integrity-checked NVS entry. The diagnostic snapshot records
the first fatal error, uptime and IFL initialization status. EASNFW-SENSOR
also records mass-storage, sensors, initial cloud-readiness and acquisition-stop
states; EASNFW-CLOUD records connectivity state, error, UTC validity and any
status-query error. Legacy snapshots without component state remain readable.
The states are sampled individually after the reset decision and may change
concurrently; they are not an atomic image of the instant the error occurred.
The snapshot is local to the reporting firmware. The debug publication paths
are described in :ref:`easnfw_sensor_req_013` and :ref:`easnfw_cloud_req_006`.

An absent history is treated as a first boot. NVS can discard an invalid
entry or expose an older valid entry after corruption, so a lost or rolled
back history cannot always be distinguished from a valid history. The reset
limit cannot be guaranteed in those cases.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a fatal error is reported, the Error Handling module shall:

#. on EASNFW-SENSOR, latch a request to stop acquisition
#. latch the first fatal error and signal the Error Handling Thread without
   waiting for Error Handling Queue space

When handling the first latched fatal error, the Error Handling Thread shall:

#. if the error is recoverable by reset and the reset history is valid or
   absent, permit a reset when fewer than five resets are recorded
#. otherwise, if the error is recoverable by reset and the history is valid,
   permit a reset when the current uptime plus the four most recently
   recorded uptimes exceeds ``CONFIG_BOUNDED_RESET_MIN_INTERVAL``
#. if a reset is permitted, persist the updated reset history and cause
   before requesting the reset
#. if the reset is not permitted, history cannot be read or written, or the
   error is not recoverable by reset, attempt to persist the diagnostic
   snapshot and log any persistence failure
#. attempt to queue the snapshot and persistence result for debug publication,
   and log a failure to queue it

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.
* ``fw/shared/error_handling/thread_error_handling.c`` - consumes fatal signals
  and queued errors.
* ``fw/shared/error_handling/error_policy.c`` - selects fatal actions and
  initiates reset or snapshot handling.
* ``fw/shared/error_handling/reset_store.c`` - loads and persists reset history
  before an allowed reset.
* ``fw/shared/error_handling/reset_history.c`` - validates, encodes and
  evaluates the bounded reset history.
* ``fw/shared/error_handling/diagnostic_store.c`` - encodes and persists
  diagnostic snapshots and context.
* ``fw/shared/nvs/nvs_store.c`` - wraps the NVS entry operations.
* ``fw/easnfw-sensor/app/src/main.c`` - runs local startup and supplies the
  acquisition-stop hooks.
* ``fw/easnfw-sensor/app/src/acquisition.c`` - coordinates sampling, block
  writes, commit and stop handling.
* ``fw/easnfw-cloud/app/src/main.c`` - starts EASNFW-CLOUD services and supplies
  the fatal peer-stop hook.
* ``fw/easnfw-cloud/app/src/connectivity.c`` - reports terminal modem
  initialization errors after publishing their connectivity status.
* ``fw/easnfw-sensor/app/src/diagnostic_publish.c`` - publishes the
  EASNFW-SENSOR snapshot over IFL.
* ``fw/easnfw-cloud/app/src/debug_payload.c`` - queues the EASNFW-CLOUD snapshot
  for debug delivery.
* ``fw/shared/error_handling/diagnostic_message.c`` - encodes and decodes fatal
  publication messages.
* ``fw/easnfw-sensor/app/src/diagnostic_context.c`` - collects EASNFW-SENSOR
  diagnostic state.
* ``fw/easnfw-cloud/app/src/diagnostic_context.c`` - collects EASNFW-CLOUD
  diagnostic state.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.
* `Zephyr NVS
  <https://docs.zephyrproject.org/latest/services/storage/nvs/nvs.html>`__
  stores the project's flash-backed entries.
* `Zephyr reboot API
  <https://docs.zephyrproject.org/latest/doxygen/html/reboot_8h_source.html>`__
  provides the system reset operation requested by project policy.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_common_req_021_test_cases` for reset-history boundary checks
live component-state collection and isolated fatal injection on both boards.
Native tests exercise
classification, queue saturation, NVS failures, diagnostic corruption and
legacy snapshot compatibility. The isolated injection uses a separate NVS
entry and does not modify the product diagnostic entry or reset history.
:ref:`easnfw_cloud_req_002_tc_004` also checks the terminal modem error's
classification and non-reset diagnostic handling.

.. _easnfw_common_req_022:

EASNFW-COMMON-REQ-022: Diagnostic Context Command
-------------------------------------------------

Context
^^^^^^^

The context contains the current component-specific state described in
:ref:`easnfw_common_req_021`; it is not the stored fatal snapshot. The IFL
response contains format version ``1`` and a component identifier as one byte
each, followed by four little-endian 32-bit state values. Signed error values
use two's-complement representation.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL Command RX Thread receives ``IFL_CMD_DIAGNOSTIC_CONTEXT``, it shall:

#. reject a request containing a payload
#. otherwise collect the local diagnostic context and return its encoded state
#. if the context cannot be encoded, reject the request

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/shared/error_handling/diagnostic_store.c`` - encodes and persists
  diagnostic snapshots and context.
* ``fw/easnfw-sensor/app/src/diagnostic_context.c`` - collects EASNFW-SENSOR
  diagnostic state.
* ``fw/easnfw-cloud/app/src/diagnostic_context.c`` - collects EASNFW-CLOUD
  diagnostic state.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

:ref:`easnfw_common_req_022_test_cases` exercise both handlers on the boards.
Native tests exercise request rejection, encoding and response validation.

.. _easnfw_common_req_012:

EASNFW-COMMON-REQ-012: IFL Module Initialization
------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_004`, :ref:`easnfw_common_req_005` and
:ref:`easnfw_common_req_015` for the IFL Command TX Thread, the IFL Command RX
Thread and the IFL Frame Parser Thread.

Initialization and cleanup are local to the firmware; EASNFW-SENSOR and
EASNFW-CLOUD can reset independently. The IFL threads use a startup gate so
that they cannot process work until initialization succeeds. Admission of
transmission requests is synchronized with the initialization state.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the Error Handling module initialization succeeds, the Initialization
module shall:

#. initialize the IFL module by:

   #. initializing the UART interface used by the IFL module without enabling
      reception, and confirming that any earlier transmission has stopped
   #. ensuring that the IFL UART RX Chunk Queue, IFL Command TX Message Queue,
      IFL Command RX Message Queue and IFL Command TX Reply Queue are ready
      for use
   #. creating the mutexes ``ifl_sync_tx_mutex`` and ``ifl_uart_tx_mutex``
      (see :ref:`easnfw_common_req_002` and :ref:`easnfw_common_req_004`)
   #. creating the binary semaphore ``ifl_uart_tx_event_sem`` with an initial
      count of ``0`` and a count limit of ``1``
   #. preparing the startup gate with request admission closed and
      initialization failure cleanup inactive
   #. set ``ifl_rx_loss_count``, ``ifl_rx_seen_loss_count``,
      ``ifl_rx_encoded_len`` to ``0`` and ``ifl_rx_discarding`` to ``true``
   #. initialize receive-frame ordering and mark the peer information snapshot
      invalid
   #. set ``ifl_uart_tx_available`` to ``true``
   #. creating the IFL Command TX Thread, IFL Command RX Thread and IFL Frame
      Parser Thread, with each waiting at the startup gate
   #. setting ``ifl_rx_next_buf`` to ``ifl_rx_buf_b`` and enabling UART
      reception on ``ifl_rx_buf_a``

#. if any of the above fails, stop performing the remaining initialization
   steps and:

   #. update ``g_ifl_init_status`` with the ``ifl_init_status`` failure value
      corresponding to the step that failed
   #. report ``ERR_IFL_INIT_FAILED`` to the Error Handling module without
      waiting
   #. keep transmission request admission closed and, if any IFL threads were
      created, signal the startup gate so that they exit without processing work
   #. activate initialization failure cleanup, synchronized with UART receive
      event handling, and disable reception if it may have been enabled
   #. wait for the created IFL threads to exit and release resources only after
      they and the UART driver and event handlers no longer use them, without
      waiting indefinitely for the UART driver to release its buffers
   #. discard any queued IFL data if the queue is no longer in use
   #. if the UART driver cannot be confirmed to have stopped using a buffer,
      retain the buffer and keep the affected IFL UART operation unavailable
      until a reset or a reinitialization that confirms it is no longer in use
   #. return the IFL initialization error to the application, unless an earlier
      NVS error takes precedence

#. else:

   #. update ``g_ifl_init_status`` with ``IFL_INIT_STATUS_SUCCESS``
   #. open transmission request admission and release the startup gate

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/initialization/initialization.c`` - orders common initialization
  and error reporting.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events,
  transmission and natural-verification queue telemetry.
* ``fw/shared/ifl/thread_ifl_parser.c`` - queues decoded frames from received
  chunks.
* ``fw/shared/ifl/ifl_parser.c`` - assembles, bounds and decodes incremental
  frames.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.
* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `Zephyr threads
  <https://docs.zephyrproject.org/latest/kernel/services/threads/index.html>`__
  provide worker scheduling and thread lifecycle.
* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.
* `Zephyr random API
  <https://docs.zephyrproject.org/latest/services/crypto/random/index.html>`__
  provides the natural-verification telemetry boot identifier.

Verification
^^^^^^^^^^^^

The :ref:`EASNFW-COMMON-REQ-012 test cases <easnfw_common_req_012_test_cases>`
check successful local initialization on each firmware. They do not inject
initialization failures or verify cleanup, resource retention, or individual
synchronization objects. Inspecting EASNFW-CLOUD requires an operational IFL
connection.

.. _easnfw_common_req_013:

EASNFW-COMMON-REQ-013: Peer Firmware Handshake
----------------------------------------------

Context
^^^^^^^

The peer firmware is EASNFW-CLOUD if ``CONFIG_EASNFW_COMPONENT`` is
``EASNFW_COMPONENT_SENSOR``, and EASNFW-SENSOR if it is
``EASNFW_COMPONENT_CLOUD``.

See :ref:`easnfw_common_req_004` for more details on the IFL transmission
parameters and results, and :ref:`easnfw_common_req_014` for the content of the
response to ``IFL_CMD_FW_INFO``. The handshake transmission results and peer
handshake status describe the local attempt. The firmware-information exchange
also updates a peer information snapshot on each side. The snapshot is the
most recently received information from a handled valid command or successful
response, not proof that the peer has not reset since sending it. Each boot
starts a bounded handshake; a failed handshake is reported and is not retried
automatically after those attempts are exhausted.

Updates to ``g_peer_fw_ver``, ``g_peer_resetreas``, ``g_peer_info_valid`` and
the snapshot's receive order are synchronized. An update is accepted only if
its frame was received later than the frame used by the current snapshot.
Receive order is assigned by the IFL Frame Parser Thread; see
:ref:`easnfw_common_req_015`. The same update rule applies when an
``IFL_CMD_FW_INFO`` command is handled by :ref:`easnfw_common_req_014`.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL module initialization succeeds, the Initialization module shall:

#. obtain the local firmware version and SoC reset reason for the command data
#. if either cannot be obtained or encoded as specified in
   :ref:`ifl_wire_format`:

   #. update ``g_peer_handshake_status`` with ``PEER_HANDSHAKE_STATUS_FAILED``
   #. put a message in the Error Handling Queue containing the
      ``ERR_PEER_HANDSHAKE_FAILED`` error without waiting
   #. stop performing the handshake

#. request the IFL module to perform a synchronous IFL transmission with the
   following parameters:

   * ``cmd``: ``IFL_CMD_FW_INFO``
   * ``cmd_data``: the local firmware version and SoC reset reason encoded as
     specified in :ref:`ifl_wire_format`
   * ``req_tid``: ID of the current thread
   * ``max_attempts``: ``CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS``
   * ``wait_for_response``: ``true``
   * ``response_timeout``: ``CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT``

#. set ``g_peer_handshake_tx_status`` to the status returned by the IFL module
#. if ``g_peer_handshake_tx_status`` is not ``IFL_TX_REQ_STATUS_SUCCESS``:

   #. update ``g_peer_handshake_status`` with
      ``PEER_HANDSHAKE_STATUS_FAILED``
   #. put a message in the Error Handling Queue containing the
      ``ERR_PEER_HANDSHAKE_FAILED`` error without waiting
   #. stop performing the handshake

#. update the following variables according to the results of the transmission
   returned by the IFL module:

   * ``g_peer_handshake_ack_timed_out``: ``ack_timed_out``
   * ``g_peer_handshake_cmd_acked``: ``cmd_acked``
   * ``g_peer_handshake_cmd_accepted``: ``cmd_accepted``
   * ``g_peer_handshake_response_timed_out``: ``response_timed_out``

#. if ``g_peer_handshake_cmd_acked == false`` or
   ``g_peer_handshake_cmd_accepted == false`` or
   ``g_peer_handshake_response_timed_out == true``:

   #. update ``g_peer_handshake_status`` with
      ``PEER_HANDSHAKE_STATUS_FAILED``
   #. put a message in the Error Handling Queue containing the
      ``ERR_PEER_HANDSHAKE_FAILED`` error without waiting

#. else:

   #. if the response's receive order is newer than the peer information
      snapshot, or the snapshot is invalid, update ``g_peer_fw_ver`` and
      ``g_peer_resetreas`` from the response, record its receive order and set
      ``g_peer_info_valid`` to ``true``, synchronizing the comparison and
      update
   #. update ``g_peer_handshake_status`` with
      ``PEER_HANDSHAKE_STATUS_SUCCESS``

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/initialization/initialization.c`` - collects local information,
  sends the handshake and records the result and peer state.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.
* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.

**External dependencies**

* `Zephyr hardware information API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/hwinfo.html>`__
  provides the local reset cause.
* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.

Verification
^^^^^^^^^^^^

The :ref:`EASNFW-COMMON-REQ-013 test cases <easnfw_common_req_013_test_cases>`
check each firmware's successful handshake results and peer snapshot. They do
not independently verify reset-cause values or exercise failure paths and
ordering races. Inspecting EASNFW-CLOUD requires an operational IFL connection.

.. _easnfw_common_req_014:

EASNFW-COMMON-REQ-014: Firmware Information Command Handling
------------------------------------------------------------

Context
^^^^^^^

The Firmware Information Command Handler is mapped to ``IFL_CMD_FW_INFO`` in
the :ref:`IFL Command Handler Map <objects_ifl_command_handlers>`. See
:ref:`easnfw_common_req_005` for how the IFL Command RX Thread invokes handlers
and :ref:`ifl_wire_format` for the request and response payload formats.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the Firmware Information Command Handler is invoked, the Initialization
module shall:

#. if the command's receive order is newer than the peer information snapshot,
   or the snapshot is invalid, update ``g_peer_fw_ver`` and
   ``g_peer_resetreas`` from the command data, record its receive order and set
   ``g_peer_info_valid`` to ``true``, synchronizing the comparison and update
#. obtain the firmware version and SoC reset reason
#. if either cannot be obtained or encoded as specified in
   :ref:`ifl_wire_format`, return ``IFL_STAT__INTERNAL_ERR`` without response
   data
#. return ``IFL_STAT__OK`` with the following response data:

   #. if ``CONFIG_EASNFW_COMPONENT`` is ``EASNFW_COMPONENT_SENSOR``:

      * EASNFW-SENSOR's version
      * the nRF5340 reset reason

   #. else:

      * EASNFW-CLOUD's version
      * the nRF9151 reset reason

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/shared/initialization/initialization.c`` - reads local firmware
  information and records peer information.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.

**External dependencies**

* `Zephyr hardware information API
  <https://docs.zephyrproject.org/latest/hardware/peripherals/hwinfo.html>`__
  provides the local reset cause.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

The :ref:`EASNFW-COMMON-REQ-014 test cases <easnfw_common_req_014_test_cases>`
observe the EASNFW-SENSOR snapshot updated after an EASNFW-CLOUD reset, the
EASNFW-CLOUD snapshot updated by ``print_fw_ver cloud``, and the information
returned by EASNFW-CLOUD. They do not directly observe EASNFW-SENSOR's
response, independently verify reset-cause values, or exercise stale-order and
local-information failure paths.

Image Validation
================

.. _easnfw_common_req_001:

EASNFW-COMMON-REQ-001: Image Validation
---------------------------------------

Context
^^^^^^^

See `mcuboot docs`_ for more information on how mcuboot works.

.. _mcuboot docs: https://docs.mcuboot.com/design.html

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After a reset, if there is a pending firmware upgrade request in the image-slot
trailer, mcuboot shall validate the candidate image. If the candidate image
fails validation, mcuboot shall reject the candidate image and boot the
application from the existing primary-slot image. If the candidate image passes
validation, mcuboot shall boot the application from the candidate image.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/prj.conf`` - enables the MCUboot application
  integration.
* ``fw/easnfw-cloud/app/prj.conf`` - enables the MCUboot application
  integration.
* ``fw/easnfw-sensor/app/sysbuild.conf`` - selects MCUboot and ECDSA-P256
  verification.
* ``fw/easnfw-cloud/app/sysbuild.conf`` - selects MCUboot and ECDSA-P256
  verification.

**External dependencies**

* `MCUboot design <https://docs.mcuboot.com/design.html>`__ describes boot image
  validation, swap and revert behavior.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_001_test_cases` compare the running version after
reset for valid and invalid candidate images. They do not directly observe
MCUboot's validation steps or establish the reason an image was rejected.
The EASNFW-CLOUD test cases require an operational IFL connection.

.. _easnfw_common_req_023:

EASNFW-COMMON-REQ-023: Secondary Image Slot Protection
-------------------------------------------------------

Context
^^^^^^^

The secondary slot can contain a pending candidate or an image needed for
rollback. MCUboot reports an unconfirmed image if its confirmation state
cannot be read. The module distinguishes verification and automatic-update
clients. Each client serializes its own sessions.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a secondary-slot write or test-upgrade request is received, the Firmware
Upgrade module shall:

#. serialize it with other secondary-slot writes and test-upgrade requests
#. reject it without modifying the slot if MCUboot does not report the running
   image as confirmed, or reports a pending test, permanent or revert swap
#. reject it without modifying the slot if the swap state cannot be determined
#. reject it without modifying the slot if another client owns the upload
#. if the request is valid and the slot is available, perform the requested
   operation and return its result

After a client starts an upload, the Firmware Upgrade module shall retain its
ownership until that client cancels the upload or the firmware resets. A
cancellation shall fail while the slot is needed for a pending swap or rollback.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/fw_upgrade/fw_upgrade.c`` - serializes secondary-slot operations
  and enforces ownership and swap-state guards.
* ``fw/shared/fw_upgrade/receiver.c`` - uses the guarded upgrade operations for
  automatic reception.
* ``fw/shared/verification/upload.c`` - uses them for verification uploads.

**External dependencies**

* `Zephyr MCUboot image control API
  <https://docs.zephyrproject.org/latest/doxygen/html/group__mcuboot__api.html>`__
  provides image state and upgrade/confirmation operations.
* `MCUboot design <https://docs.mcuboot.com/design.html>`__ describes boot image
  validation, swap and revert behavior.

Verification
^^^^^^^^^^^^

See :ref:`easnfw_common_req_023_test_cases` for native checks of these rejection
paths and preservation of the secondary slot across conflicting clients and
cancellation. The native case does not exercise simultaneous calls from
multiple threads. A hardware check also verified that an unconfirmed
EASNFW-SENSOR image rejects a slot write. The
:ref:`easnfw_common_req_001_test_cases` exercise normal image uploads and
test-upgrade requests on hardware.

.. _easnfw_common_req_024:

EASNFW-COMMON-REQ-024: Image Confirmation After Local Initialization
--------------------------------------------------------------------

Context
^^^^^^^

An unconfirmed test image is eligible for MCUboot rollback at a subsequent
reset. Confirmation does not wait for LTE registration or UTC, which depend
on external services. The fatal state is checked immediately before requesting
confirmation; an error reported concurrently after that check may still occur.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After common initialization, mass-storage and sensors initialization, and
starting EASNFW-CLOUD readiness polling succeed, the EASNFW-SENSOR application
shall request image confirmation if no fatal error is latched.

After modem initialization, power-on payload queueing and LTE connection setup
succeed, if common initialization and debug worker startup also succeeded and
no fatal error is latched, the EASNFW-CLOUD connectivity thread shall request
image confirmation.

If image confirmation or the fatal-state query fails, the Initialization
module shall log the failure.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/easnfw-sensor/app/src/main.c`` - runs local startup and supplies the
  acquisition-stop hooks.
* ``fw/easnfw-sensor/app/src/mass_storage.c`` - mounts mass storage.
* ``fw/easnfw-sensor/app/src/sensors.c`` - implements environmental sampling and
  microphone capture.
* ``fw/easnfw-sensor/app/src/cloud_readiness.c`` - polls readiness and starts
  the subsequent workers.
* ``fw/easnfw-cloud/app/src/main.c`` - starts EASNFW-CLOUD services and supplies
  the fatal peer-stop hook.
* ``fw/easnfw-cloud/app/src/connectivity.c`` - maintains LTE registration and
  UTC status.
* ``fw/easnfw-cloud/app/src/power_on.c`` - queues the EASNFW-CLOUD power-on
  payload.
* ``fw/easnfw-cloud/app/src/debug_payload.c`` - starts the debug worker.
* ``fw/shared/initialization/initialization.c`` - checks fatal and trial state
  before confirming the image.
* ``fw/shared/fw_upgrade/fw_upgrade.c`` - wraps image confirmation.
* ``fw/shared/fw_upgrade/trial.c`` - records trial state when automatic update
  is enabled.
* ``fw/shared/trial_watchdog/application.c`` - checks the watchdog contract when
  configured.

**External dependencies**

* `Zephyr MCUboot image control API
  <https://docs.zephyrproject.org/latest/doxygen/html/group__mcuboot__api.html>`__
  provides image state and upgrade/confirmation operations.
* `MCUboot design <https://docs.mcuboot.com/design.html>`__ describes boot image
  validation, swap and revert behavior.
* `Zephyr NVS
  <https://docs.zephyrproject.org/latest/services/storage/nvs/nvs.html>`__
  stores the project's flash-backed entries.
* `nRF Connect SDK 3.4.2 LTE link control
  <https://github.com/nrfconnect/sdk-nrf/blob/v3.4.2/doc/nrf/libraries/modem/lte_lc.rst>`__
  provides LTE registration state and connection setup.

Verification
^^^^^^^^^^^^

Native startup tests check the local initialization prerequisites and fatal
state gate. :ref:`easnfw_cloud_req_002_tc_004` checks that modem initialization
retries and terminal failures do not prematurely request confirmation.
:ref:`easnfw_common_req_024_test_cases` exercise rollback after
an injected startup failure and confirmation after successful startup on
each firmware image.

Inter-Firmware Link (IFL)
=========================

.. _easnfw_common_req_002:

EASNFW-COMMON-REQ-002: Synchronous IFL Transmission Request
-----------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_004` for the IFL transmission parameters and
results.

Each synchronous request has an :ref:`IFL transmission completion record
<dd_ifl_tx_completion>` containing its results, timeout state and binary
semaphores ``msg_start_handle_sem`` and ``msg_finish_handle_sem``, each with
initial count ``0`` and count limit ``1``. The requester and the IFL Command TX
Thread retain the record until they no longer need it. A timeout does not
cancel a queued transmission.

``ifl_sync_tx_mutex`` serializes synchronous transmission requests and is
created when the IFL module is initialized.

``CONFIG_IFL_TX_MSG_HANDLE_START_TIMEOUT`` is the time for the IFL Command TX
Thread to finish handling the other messages in the IFL Command TX Message
Queue.

``CONFIG_IFL_TX_MSG_HANDLE_FINISH_TIMEOUT_MARGIN`` is a margin to account for
the execution of the logic involved in performing an IFL command transmission.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL module receives a synchronous transmission request, the IFL module
shall:

#. if IFL initialization has not succeeded, return the request with status
   ``IFL_TX_REQ_STATUS_UNAVAILABLE`` without accessing IFL synchronization
   objects or queues
#. lock ``ifl_sync_tx_mutex`` with a timeout of
   ``CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT`` milliseconds
#. if locking the mutex times out:

   #. return the request with status ``IFL_TX_REQ_STATUS_MUTEX_TIMEOUT``

#. create a completion record for this request, with its semaphores initialized,
   its timeout state cleared and its result-transfer status set to
   ``IFL_TX_REQ_STATUS_SUCCESS``, and copy any command data into storage
   retained by the record
#. if creating the completion record or copying the command data fails:

   #. release any resources allocated for the request
   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with status ``IFL_TX_REQ_STATUS_NO_RESOURCES``

#. retain the completion record for the IFL Command TX Thread
#. put a message in the IFL Command TX Message Queue with a
   ``CONFIG_IFL_TX_SYNC_MSGQ_PUT_TIMEOUT``-millisecond timeout, using the IFL
   transmission parameters passed by the requester and a reference to the
   completion record
#. if putting the message in the message queue times out:

   #. release both references to the completion record and reclaim its resources
   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with status ``IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT``

#. take the completion record's ``msg_start_handle_sem`` with a timeout of
   ``CONFIG_IFL_TX_MSG_HANDLE_START_TIMEOUT`` milliseconds
#. if taking the semaphore times out:

   #. mark the completion record as timed out, synchronized with the IFL
      Command TX Thread's checks and semaphore gives
   #. atomically release the requester's reference to the completion record,
      reclaiming its resources if this was the last reference
   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with status ``IFL_TX_REQ_STATUS_START_HANDLE_TIMEOUT``

#. take the completion record's ``msg_finish_handle_sem`` with a timeout of
   ``max_attempts * (response_timeout + CONFIG_IFL_ACK_TIMEOUT +
   CONFIG_IFL_UART_TX_MUTEX_TIMEOUT + CONFIG_IFL_UART_TX_TIMEOUT +
   CONFIG_IFL_UART_TX_ABORT_TIMEOUT +
   CONFIG_IFL_TX_MSG_HANDLE_FINISH_TIMEOUT_MARGIN)`` milliseconds
#. if taking the semaphore times out:

   #. mark the completion record as timed out, synchronized with the IFL
      Command TX Thread's checks and semaphore gives
   #. atomically release the requester's reference to the completion record,
      reclaiming its resources if this was the last reference
   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with status ``IFL_TX_REQ_STATUS_FINISH_HANDLE_TIMEOUT``

#. if the completion record's result-transfer status is not
   ``IFL_TX_REQ_STATUS_SUCCESS``:

   #. retain the status to return to the requester
   #. atomically release the requester's reference to the completion record,
      reclaiming its resources if this was the last reference
   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with the retained status

#. copy the transmission results, including any response data, from the
   completion record into storage that remains valid after the record is
   reclaimed
#. if copying the transmission results fails:

   #. atomically release the requester's reference to the completion record,
      reclaiming its resources if this was the last reference
   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with status ``IFL_TX_REQ_STATUS_NO_RESOURCES``

#. atomically release the requester's reference to the completion record,
   reclaiming its resources if this was the last reference
#. unlock ``ifl_sync_tx_mutex``
#. return the request with status ``IFL_TX_REQ_STATUS_SUCCESS`` and the results
   of the transmission

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_002_test_cases` exercise successful synchronous
requests on each firmware. They do not observe individual semaphore and
resource operations or exercise unavailable, timeout and allocation failures.

.. _easnfw_common_req_003:

EASNFW-COMMON-REQ-003: Asynchronous IFL Transmission Request
------------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_004` for the IFL transmission parameters.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL module receives an asynchronous transmission request, the IFL
module shall:

#. if IFL initialization has not succeeded, return the request with status
   ``IFL_TX_REQ_STATUS_UNAVAILABLE`` without accessing IFL queues
#. put a message in the IFL Command TX Message Queue with a
   ``CONFIG_IFL_TX_ASYNC_MSGQ_PUT_TIMEOUT``-millisecond timeout, using the IFL
   transmission parameters passed by the requester
#. if putting the message in the message queue times out:

   #. return the request with status ``IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT``

#. else:

   #. return the request with status ``IFL_TX_REQ_STATUS_SUCCESS``

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_003_test_cases` exercise successful asynchronous
requests on each firmware and observe their delivery at the peer. They do not
exercise unavailable, full-queue or timeout conditions.

.. _easnfw_common_req_004:

EASNFW-COMMON-REQ-004: IFL Command TX Thread
--------------------------------------------

Context
^^^^^^^

``ifl_tx_msgq_data`` is the data of the messages exchanged via the IFL Command
TX Message Queue, with the following fields:

* ``tx_param``: aggregates the transmission parameters, set by the message
  sender:

  * ``cmd``: the command to be sent through IFL
  * ``synchronous``: indicates whether the transmission request is synchronous
    or asynchronous
  * ``max_attempts``: maximum number of transmission attempts
  * ``wait_for_response``: set if the IFL Command TX Thread should wait for
    the response, only applicable to commands that require a response
  * ``response_timeout``: the response timeout, only applicable to commands
    that require a response
  * ``cmd_data``: command data, only applicable to commands that need to pass
    data
  * ``req_tid``: ID of the thread that requested the transmission

* ``results``: aggregates the results of the transmission, set by the IFL
  Command TX Thread:

  * ``ack_timed_out``: set if none of the attempts were acknowledged
  * ``cmd_acked``: set if at least one of the attempts was acknowledged
  * ``cmd_accepted``: set if at least one of the transmission attempts received
    an acknowledgement status indicating that the command was accepted
  * ``response_timed_out``: set if none of the attempts got the expected
    response within ``response_timeout``, applicable only if the command
    requires a response and ``wait_for_response == true``
  * ``response``: set to the command response if at least one attempt received
    a response within ``response_timeout``, applicable only if the command
    requires a response and ``wait_for_response == true``
  * ``response_order``: receive order of ``response``, when a response was
    received

* ``completion``: reference to the request's completion record, only applicable
  to synchronous transmission requests (see :ref:`easnfw_common_req_002`)

The IFL Command TX Thread receives the acknowledgements and the responses to
the commands it transmits through the IFL Command TX Reply Queue (see
:ref:`easnfw_common_req_015`), which contains messages of type
``ifl_rx_msgq_data``. ``ifl_tx_cmd`` and ``ifl_tx_request_id`` identify the
command being transmitted and are used to validate replies.

Transmitting a frame through the IFL UART interface is performed by the IFL
UART module as described in :ref:`easnfw_common_req_016`.

The completion record is retained until both the requester and the IFL Command
TX Thread release it. Checking its timeout state and giving a semaphore is
synchronized with marking the record as timed out.

Each new command uses a randomly generated request ID; all attempts for that
command reuse it. The random source is securely seeded with fresh entropy after
the local firmware resets. The ID makes a delayed reply to an earlier command
unlikely to match, including after the sender resets. See :ref:`ifl_wire_format`.
Failure to receive a reply does not establish whether the peer executed the
command. Even a received acknowledgement does not guarantee that its effects
survived a subsequent peer reset.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

The IFL Command TX Thread shall:

#. **IFL Command TX Thread Main Loop**: get the next message from the IFL
   Command TX Message Queue, waiting indefinitely
#. set ``ifl_cmd_attempt_cnt`` to ``0``
#. if ``ifl_tx_msgq_data.tx_param.synchronous == true``:

   #. if the completion record is not marked as timed out, give its
      ``msg_start_handle_sem``, synchronizing the check and give with marking
      the record as timed out

#. set ``ifl_tx_msgq_data.results.ack_timed_out`` to ``false``
#. set ``ifl_tx_msgq_data.results.cmd_acked`` to ``false``
#. set ``ifl_tx_msgq_data.results.cmd_accepted`` to ``false``
#. set ``ifl_tx_msgq_data.results.response_timed_out`` to ``true``
#. set ``ifl_tx_cmd`` to ``ifl_tx_msgq_data.tx_param.cmd`` and generate
   ``ifl_tx_request_id`` using a cryptographically secure random source seeded
   with fresh entropy since the local firmware reset
#. if generating the request ID fails:

   #. put a message in the Error Handling Queue containing
      ``ERR_IFL_TX_REQUEST_ID_FAILED`` without waiting
   #. for a synchronous request, set the completion record's result-transfer
      status to ``IFL_TX_REQ_STATUS_ID_GENERATION_FAILED``
   #. go to **Finish Transmission**

#. **Send Command Loop**: increment ``ifl_cmd_attempt_cnt``
#. if ``ifl_cmd_attempt_cnt`` is greater than
   ``ifl_tx_msgq_data.tx_param.max_attempts``:

   #. if ``ifl_tx_msgq_data.results.cmd_acked == false``:

      #. set ``ifl_tx_msgq_data.results.ack_timed_out`` to ``true``

   #. go to **Finish Transmission**

#. discard all the messages in the IFL Command TX Reply Queue without waiting
#. transmit the command using ``ifl_tx_cmd`` and ``ifl_tx_request_id`` as
   specified in :ref:`ifl_wire_format`
#. if transmitting the command failed, go to **Send Command Loop**
#. set ``ifl_tx_cmd_time`` to the current time
#. **Wait Acknowledgement Loop**: get the next message from the IFL Command TX
   Reply Queue with a timeout equal to the time left until
   ``CONFIG_IFL_ACK_TIMEOUT`` milliseconds have passed since
   ``ifl_tx_cmd_time``
#. if getting the message times out:

   #. go to **Send Command Loop**

#. if the frame type is not an acknowledgement, or the frame's command
   identifier is different from ``ifl_tx_cmd``, or the frame's request ID is
   different from ``ifl_tx_request_id``, or the frame's payload length is
   different from the size of an acknowledgement payload:

   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_TX_THREAD_UNEXPECTED_ACK`` error without waiting
   #. go to **Wait Acknowledgement Loop**

#. set ``ifl_tx_msgq_data.results.cmd_acked`` to ``true``
#. if the status contained in the acknowledgement payload is ``IFL_STAT__OK``:

   #. set ``ifl_tx_msgq_data.results.cmd_accepted`` to ``true``

#. if the command requires a response,
   ``ifl_tx_msgq_data.tx_param.wait_for_response == true`` and
   the status in the current acknowledgement is ``IFL_STAT__OK``:

   #. set ``ifl_tx_ack_time`` to the current time
   #. **Wait Response Loop**: get the next message from the IFL Command TX Reply
      Queue with a timeout equal to the time left until
      ``ifl_tx_msgq_data.tx_param.response_timeout`` milliseconds have passed
      since ``ifl_tx_ack_time``
   #. if getting the message times out:

      #. go to **Send Command Loop**

   #. if the frame type is not a response, or the frame's command identifier is
      different from ``ifl_tx_cmd``, or the frame's request ID is
      different from ``ifl_tx_request_id``, or the payload is not valid for the
      command according to :ref:`ifl_wire_format`:

      #. put a message in the Error Handling Queue containing the
         ``ERR_IFL_TX_THREAD_UNEXPECTED_RSP`` error without waiting
      #. go to **Wait Response Loop**

   #. set ``ifl_tx_msgq_data.results.response_timed_out`` to ``false``
   #. set ``ifl_tx_msgq_data.results.response`` to the response data contained
      in the frame's payload
   #. set ``ifl_tx_msgq_data.results.response_order`` to the frame's receive
      order

#. **Finish Transmission**: if
   ``ifl_tx_msgq_data.tx_param.synchronous == true``:

   #. if the record's result-transfer status is ``IFL_TX_REQ_STATUS_SUCCESS``,
      copy the transmission results, including any response data, into storage
      retained by the completion record, and if copying fails set its
      result-transfer status to ``IFL_TX_REQ_STATUS_NO_RESOURCES``
   #. if the completion record is not marked as timed out, give its
      ``msg_finish_handle_sem``, synchronizing the check and give with marking
      the record as timed out
   #. atomically release the IFL Command TX Thread's reference to the completion
      record, reclaiming its resources if this was the last reference

#. go to **IFL Command TX Thread Main Loop**

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_tx.c`` - executes queued commands and
  matches acknowledgments and responses.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_004_test_cases` observe successful command
acknowledgement and response results on each firmware. They do not inspect
frame contents directly or exercise retries, invalid replies, timeouts,
request-ID generation failure or completion-record races.

.. _easnfw_common_req_005:

EASNFW-COMMON-REQ-005: IFL Command RX Thread
--------------------------------------------

Context
^^^^^^^

``ifl_rx_msgq_data`` is the data of the messages exchanged via the IFL Command
RX Message Queue, which contains the received frames that are not
acknowledgements or responses (see :ref:`easnfw_common_req_015`), with the
following fields:

* ``frame``: a decoded frame (SOF, header, payload and CRC) that passed
  structural and CRC checks
* ``len``: the length of the received frame, in bytes
* ``receive_order``: the frame's receive order assigned by the parser

Transmitting a frame is described in :ref:`easnfw_common_req_016`.

The :ref:`IFL Command Handler Map <objects_ifl_command_handlers>` identifies
the handler for each supported command. Frame and payload formats are specified
in :ref:`ifl_wire_format`.

``ifl_rx_status`` is the status of the command being handled, to be sent in its
acknowledgement. ``ifl_rx_response`` is the response data provided by the
command handler, to be sent in a response frame after the acknowledgement. It
only applies to commands that require a response.

The sender may repeat a command if a reply is lost, including after either
firmware resets. Command handlers must therefore be safe to invoke repeatedly,
including after an interrupted invocation and receiver reset. No exactly-once
execution is guaranteed. The only currently specified command,
``IFL_CMD_FW_INFO``, reads information without changing the requested state.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

The IFL Command RX Thread shall:

#. **IFL Command RX Thread Main Loop**: get the next message from the IFL
   Command RX Message Queue, waiting indefinitely
#. if the frame type is not a command:

   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_RX_THREAD_UNKNOWN_FRAME_TYPE`` error without waiting
   #. go to **IFL Command RX Thread Main Loop**

#. if the command identifier is not in the IFL Command Handler Map:

   #. set ``ifl_rx_status`` to ``IFL_STAT__UNKNOWN_CMD``

#. else if the frame's payload length is not valid for the command:

   #. set ``ifl_rx_status`` to ``IFL_STAT__BAD_LEN``

#. else if the frame's payload is not valid for the command according to
   :ref:`ifl_wire_format`:

   #. set ``ifl_rx_status`` to ``IFL_STAT__BAD_PARAM``

#. else:

   #. invoke the handler mapped to the command in the IFL Command Handler Map,
      passing the command data and ``receive_order``
   #. set ``ifl_rx_status`` to the status returned by the handler and
      ``ifl_rx_response`` to the response data provided by the handler, if the
      command requires a response

#. transmit an acknowledgement for the command with status ``ifl_rx_status``,
   as specified in :ref:`ifl_wire_format` and echoing the command
   identifier and request ID of the received frame
#. if transmitting the acknowledgement failed, go to **IFL Command RX Thread
   Main Loop**
#. if the command requires a response and ``ifl_rx_status`` indicates that the
   command was accepted:

   #. transmit a response for the command with ``ifl_rx_response``, as
      specified in :ref:`ifl_wire_format` and echoing the command identifier
      and request ID of the received frame

#. go to **IFL Command RX Thread Main Loop**

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.
* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_005_test_cases` exercise a valid firmware
information command, acknowledgement and response on each firmware. They do
not inject unknown commands, malformed frames, handler failures or
transmission failures.

.. _easnfw_common_req_006:

EASNFW-COMMON-REQ-006: IFL UART Event Handler - Data Received
-------------------------------------------------------------

Context
^^^^^^^

The IFL UART interface uses the asynchronous Zephyr UART API. The IFL UART
events are listed in :ref:`objects_ifl_uart_events`.

Data is delivered with ``UART_RX_RDY`` events, in chunks that are not aligned
to frames: a chunk may contain only a part of a frame, or several frames. The
IFL UART module does not interpret the data; it passes each chunk to the IFL
Frame Parser Thread (see :ref:`easnfw_common_req_015`) through the IFL UART RX
Chunk Queue, which contains messages of type ``ifl_chunk_msgq_data``.

``ifl_rx_loss_count`` identifies receive-stream discontinuities. It is
initialized to ``0`` before reception is enabled. Its value must not repeat
while an earlier value can still occur in the queue or in the parser's state.
UART receive event handling serializes updates to the counter and queue puts
in receive-event order.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_RX_RDY`` event happens in the context of the UART interface used
by IFL, the IFL UART module shall perform the following steps before processing
any later receive event:

#. if initialization failure cleanup is active, finish handling the event
#. put a message in the IFL UART RX Chunk Queue without waiting, containing a
   copy of the received data, its length, the current time and the current
   ``ifl_rx_loss_count``
#. if putting the message in the message queue failed:

   #. increment ``ifl_rx_loss_count``
   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_RX_CHUNK_QUEUE_FULL`` error without waiting

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.
* ``fw/shared/ifl/thread_ifl_parser.c`` - queues decoded frames from received
  chunks.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_006_test_cases` indirectly exercise reception of
valid data on each firmware. They do not inspect individual chunks, timestamps
or loss counts, or inject queue-full and initialization-cleanup conditions.

.. _easnfw_common_req_007:

EASNFW-COMMON-REQ-007: IFL UART Event Handler - Buffer Request
--------------------------------------------------------------

Context
^^^^^^^

The UART driver receives data into two buffers, ``ifl_rx_buf_a`` and
``ifl_rx_buf_b``, used alternately so that data keeps being received while a
buffer is being processed. ``ifl_rx_next_buf`` is the buffer to be given to the
UART driver when it requests a new one.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_RX_BUF_REQUEST`` event happens in the context of the UART
interface used by
IFL, the IFL UART module shall give
``ifl_rx_next_buf`` to the UART driver.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_007_test_cases` observe successful buffer handoffs
while exchanging data on each firmware. They do not independently inspect the
driver's buffer pointer or exercise a driver rejection.

.. _easnfw_common_req_008:

EASNFW-COMMON-REQ-008: IFL UART Event Handler - Buffer Released
---------------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_007` for the UART reception buffers.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_RX_BUF_RELEASED`` event happens in the context of the UART
interface used by
IFL, the IFL UART module shall set
``ifl_rx_next_buf`` to the released buffer.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_008_test_cases` observe buffer releases and
subsequent handoffs of released buffers on each firmware. They do not inspect
the pointer independently or exercise initialization failure cleanup.

.. _easnfw_common_req_009:

EASNFW-COMMON-REQ-009: IFL UART Event Handler - Reception Stopped
-----------------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_006` for ``ifl_rx_loss_count`` and
:ref:`easnfw_common_req_015` for how the parser detects a discontinuity.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_RX_STOPPED`` event happens in the context of the UART interface
used by IFL, the IFL UART module shall perform the following steps before
processing any later receive event:

#. put a message in the Error Handling Queue containing the
   ``ERR_IFL_RX_UART_ERROR`` error without waiting
#. increment ``ifl_rx_loss_count``

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_009_test_cases` simulate a stopped event and
check the queued error and changed loss count on each firmware. They do not
cause an actual UART hardware error or verify subsequent error handling.

.. _easnfw_common_req_010:

EASNFW-COMMON-REQ-010: IFL UART Event Handler - Reception Disabled
------------------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_006` for ``ifl_rx_loss_count``,
:ref:`easnfw_common_req_015` for how the parser detects a discontinuity and
:ref:`easnfw_common_req_007` for the UART reception buffers. During
initialization failure cleanup, reception is not restarted; see
:ref:`easnfw_common_req_012`.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_RX_DISABLED`` event happens in the context of the UART interface
used by IFL, the IFL UART module shall perform the following steps before
processing any later receive event:

#. increment ``ifl_rx_loss_count``
#. if initialization failure cleanup is active, finish handling the event
#. set ``ifl_rx_next_buf`` to ``ifl_rx_buf_b``
#. enable the reception on ``ifl_rx_buf_a``, synchronizing the cleanup check
   and reception enable with activation of initialization failure cleanup
#. if enabling the reception failed:

   #. report ``ERR_IFL_RX_UART_ENABLE_FAILED`` to the Error Handling module
      without waiting

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_010_test_cases` disable reception through the
driver and check that loss is recorded and reception is re-enabled. They do
not inspect the chosen buffers independently, inject an enable failure or
exercise initialization failure cleanup.

.. _easnfw_common_req_015:

EASNFW-COMMON-REQ-015: IFL Frame Parser Thread
----------------------------------------------

Context
^^^^^^^

``ifl_chunk_msgq_data`` is the data of the messages exchanged via the IFL UART
RX Chunk Queue (see :ref:`easnfw_common_req_006`), with the following fields:

* ``data``: a chunk of data received through the IFL UART interface
* ``len``: the length of the chunk, in bytes
* ``time``: the time when the chunk was received
* ``loss_count``: ``ifl_rx_loss_count`` when the chunk was queued

Variables holding the state of the frame being received:

* ``ifl_rx_encoded_frame``: the encoded bytes collected since the last
  delimiter
* ``ifl_rx_encoded_len``: the number of bytes in ``ifl_rx_encoded_frame``
* ``ifl_rx_discarding``: set while discarding bytes through the next delimiter
* ``ifl_rx_last_chunk_time``: the time when the most recent chunk was received
* ``ifl_rx_seen_loss_count``: the loss count of the most recently processed
  chunk, initialized to ``0`` before reception is enabled
* ``ifl_rx_order``: a 64-bit receive-frame counter initialized to ``0`` before
  reception is enabled

The frame format, including its delimiter, encoding, length limits and CRC, is
described in :ref:`ifl_wire_format`. Decoded frames that pass the structural
and CRC checks are delivered to the IFL Command TX Thread (see
:ref:`easnfw_common_req_004`) if they are acknowledgements or responses, and
to the IFL Command RX Thread (see :ref:`easnfw_common_req_005`) otherwise, in
messages of type ``ifl_rx_msgq_data``.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

The IFL Frame Parser Thread shall:

#. **IFL Frame Parser Thread Main Loop**: get the next message from the IFL UART
   RX Chunk Queue, waiting indefinitely
#. if ``ifl_chunk_msgq_data.loss_count`` differs from
   ``ifl_rx_seen_loss_count``:

   #. set ``ifl_rx_encoded_len`` to ``0`` and ``ifl_rx_discarding`` to ``true``
   #. set ``ifl_rx_seen_loss_count`` to ``ifl_chunk_msgq_data.loss_count``

#. if ``ifl_rx_encoded_len`` is not ``0`` and more than
   ``CONFIG_IFL_RX_INTERCHUNK_TIMEOUT`` milliseconds passed between
   ``ifl_rx_last_chunk_time`` and ``ifl_chunk_msgq_data.time``:

   #. set ``ifl_rx_encoded_len`` to ``0`` and ``ifl_rx_discarding`` to ``true``

#. set ``ifl_rx_last_chunk_time`` to ``ifl_chunk_msgq_data.time``
#. **Byte Loop**: get the next byte of ``ifl_chunk_msgq_data.data``, or go to
   **IFL Frame Parser Thread Main Loop** if there are no more bytes
#. if the byte is the delimiter:

   #. if ``ifl_rx_discarding == true``:

      #. set ``ifl_rx_discarding`` to ``false`` and ``ifl_rx_encoded_len`` to
         ``0``
      #. go to **Byte Loop**

   #. if ``ifl_rx_encoded_len == 0``, go to **Byte Loop**
   #. decode ``ifl_rx_encoded_frame`` using COBS into ``ifl_rx_frame`` and set
      ``ifl_rx_frame_len`` to the decoded length, failing the decode before
      writing beyond the maximum decoded frame size
   #. set ``ifl_rx_encoded_len`` to ``0``
   #. if decoding failed, the decoded frame is shorter than the header and CRC,
      the SOF is invalid, the payload exceeds the maximum, or the decoded
      length differs from the header size plus the payload length plus the CRC
      size:

      #. put a message in the Error Handling Queue containing the
         ``ERR_IFL_RX_FRAME_INVALID`` error without waiting
      #. go to **Byte Loop**

   #. calculate the CRC-16/CCITT-FALSE over the decoded frame, from the frame
      type up to the end of the payload
   #. if the calculated CRC differs from the CRC contained in the frame:

      #. put a message in the Error Handling Queue containing the
         ``ERR_IFL_RX_FRAME_INVALID_CRC`` error without waiting
      #. go to **Byte Loop**

   #. if ``ifl_rx_order`` is at its maximum value:

      #. go to **Byte Loop**

   #. increment ``ifl_rx_order`` and assign it to the frame's ``receive_order``
   #. if ``ifl_rx_order`` is at its maximum value, put a message in the Error
      Handling Queue containing ``ERR_IFL_RX_ORDER_EXHAUSTED`` without waiting
   #. if the frame type is an acknowledgement or a response, put a message in
      the IFL Command TX Reply Queue containing ``ifl_rx_frame`` and
      ``ifl_rx_frame_len`` and ``receive_order`` without waiting, otherwise put
      a message in the IFL Command RX Message Queue containing them without
      waiting
   #. if putting the message in the message queue failed:

      #. put a message in the Error Handling Queue containing the
         ``ERR_IFL_RX_MSGQ_FULL`` error without waiting

   #. go to **Byte Loop**

#. if ``ifl_rx_discarding == true``, go to **Byte Loop**
#. if ``ifl_rx_encoded_len`` is equal to the maximum encoded frame size:

   #. set ``ifl_rx_encoded_len`` to ``0`` and ``ifl_rx_discarding`` to ``true``
   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_RX_FRAME_INVALID`` error without waiting
   #. go to **Byte Loop**

#. append the byte to ``ifl_rx_encoded_frame`` and increment
   ``ifl_rx_encoded_len``
#. go to **Byte Loop**

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_parser.c`` - queues decoded frames from received
  chunks.
* ``fw/shared/ifl/ifl_parser.c`` - assembles, bounds and decodes incremental
  frames.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr message queues
  <https://docs.zephyrproject.org/latest/kernel/services/data_passing/message_queues.html>`__
  provide bounded message passing.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_015_test_cases` exercise valid command and
response parsing and observe increasing receive order. They do not inject
malformed frames, loss, interchunk timeouts, exhausted ordering or full
destination queues, and do not inspect chunk boundaries.

.. _easnfw_common_req_016:

EASNFW-COMMON-REQ-016: IFL UART Frame Transmission
--------------------------------------------------

Context
^^^^^^^

The IFL Command TX and RX Threads request transmission of decoded frames from
the IFL UART module, which encodes them as specified in :ref:`ifl_wire_format`.
``ifl_uart_tx_mutex`` serializes these requests, and
``ifl_uart_tx_event_sem`` signals the terminal event for the active
transmission. The IFL UART module handles ``UART_TX_DONE`` and
``UART_TX_ABORTED`` as specified in :ref:`easnfw_common_req_017` and
:ref:`easnfw_common_req_018`.

``ifl_uart_tx_available`` is set at initialization and remains false after an
unconfirmed stop until the IFL module is initialized again. A transmission
buffer remains owned by the IFL UART module until the driver confirms that
the transmission has stopped; otherwise it remains valid until reset or a
reinitialization that confirms the transmission has stopped.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a frame transmission is requested, the IFL UART module shall:

#. lock ``ifl_uart_tx_mutex`` with a timeout of
   ``CONFIG_IFL_UART_TX_MUTEX_TIMEOUT`` milliseconds
#. if locking the mutex times out:

   #. put ``ERR_IFL_UART_TX_MUTEX_TIMEOUT`` in the Error Handling Queue without
      waiting
   #. return a failure

#. if ``ifl_uart_tx_available == false``:

   #. put ``ERR_IFL_UART_TX_UNAVAILABLE`` in the Error Handling Queue without
      waiting
   #. unlock ``ifl_uart_tx_mutex``
   #. return a failure

#. obtain module-owned storage and encode the frame into it as specified in
   :ref:`ifl_wire_format`
#. if obtaining the storage or encoding the frame fails:

   #. release any resources allocated for the frame
   #. put ``ERR_IFL_UART_TX_FAILED`` in the Error Handling Queue without waiting
   #. unlock ``ifl_uart_tx_mutex``
   #. return a failure

#. reset ``ifl_uart_tx_event_sem``, clear the recorded terminal event and mark
   the copied frame as the active transmission, synchronizing these operations
   with the UART event handlers
#. start the UART transmission using the copied frame
#. if starting the transmission fails:

   #. set ``ifl_uart_tx_available`` to ``false``
   #. put ``ERR_IFL_UART_TX_UNAVAILABLE`` in the Error Handling Queue without
      waiting
   #. unlock ``ifl_uart_tx_mutex``
   #. return a failure without releasing the transmission buffer until the
      driver confirms that it is no longer in use, or a reset occurs

#. wait up to ``CONFIG_IFL_UART_TX_TIMEOUT`` milliseconds for the terminal
   event, using ``ifl_uart_tx_event_sem``
#. if the wait times out:

   #. request that the UART driver abort the transmission
   #. wait up to ``CONFIG_IFL_UART_TX_ABORT_TIMEOUT`` milliseconds for the
      terminal event, using ``ifl_uart_tx_event_sem``
   #. if no terminal event is received:

      #. set ``ifl_uart_tx_available`` to ``false``
      #. put ``ERR_IFL_UART_TX_UNAVAILABLE`` in the Error Handling Queue without
         waiting
      #. unlock ``ifl_uart_tx_mutex``
      #. return a failure without releasing the transmission buffer

   #. release the transmission buffer
   #. put ``ERR_IFL_UART_TX_FAILED`` in the Error Handling Queue without waiting
   #. unlock ``ifl_uart_tx_mutex``
   #. return a failure

#. release the transmission buffer
#. if the terminal event is ``UART_TX_ABORTED``:

   #. put ``ERR_IFL_UART_TX_FAILED`` in the Error Handling Queue without waiting
   #. unlock ``ifl_uart_tx_mutex``
   #. return a failure

#. unlock ``ifl_uart_tx_mutex``
#. return success

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.
* ``fw/shared/ifl/ifl.c`` - owns IFL request admission, request records and
  frame encoding.
* ``fw/shared/error_handling/error_handling.c`` - latches and reports errors.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_016_test_cases` exercise successful frame
transmission on each firmware through a firmware-information exchange. They do
not observe the encoded bytes independently or inject mutex, encoding, UART,
timeout or abort failures.

.. _easnfw_common_req_017:

EASNFW-COMMON-REQ-017: IFL UART Event Handler - Transmission Complete
----------------------------------------------------------------------

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_TX_DONE`` event happens in the context of the UART interface used
by IFL, if it refers to the active transmission, the IFL UART module shall
record the event, synchronized with the active-transmission state, and give
``ifl_uart_tx_event_sem`` without waiting.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_017_test_cases` indirectly exercise completed
transmissions on each firmware. They do not inspect the recorded event or
semaphore directly, or inject an event for an inactive transmission.

.. _easnfw_common_req_018:

EASNFW-COMMON-REQ-018: IFL UART Event Handler - Transmission Aborted
---------------------------------------------------------------------

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_TX_ABORTED`` event happens in the context of the UART interface
used by IFL, if it refers to the active transmission, the IFL UART module shall
record the event, synchronized with the active-transmission state, and give
``ifl_uart_tx_event_sem`` without waiting.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/ifl_uart.c`` - owns asynchronous UART buffers, events and
  transmission.

**External dependencies**

* `Zephyr asynchronous UART
  <https://docs.zephyrproject.org/latest/hardware/peripherals/uart.html>`__
  provides receive and transmit APIs and terminal events.
* `Zephyr semaphores
  <https://docs.zephyrproject.org/latest/kernel/services/synchronization/semaphores.html>`__
  provide worker signaling and timed waits.

Verification
^^^^^^^^^^^^

The :ref:`easnfw_common_req_018_test_cases` simulate an active-transmission
abort event and inspect the recorded event and semaphore. They do not cause a
driver abort or inject an event for an inactive transmission.

.. _easnfw_common_req_019:

EASNFW-COMMON-REQ-019: Verification Command Handling
----------------------------------------------------

Context
^^^^^^^

The Verification Command Handler is mapped to ``IFL_CMD_VERIFICATION`` in
verification images only. Its operations and response formats are described
in :ref:`verification_ifl_diagnostics`. The asynchronous operation may be
repeated if a reply is lost.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the Verification Command Handler is invoked, the verification
infrastructure shall perform the requested operation and return its status and
response data as specified in :ref:`verification_ifl_diagnostics`.

Implementation
^^^^^^^^^^^^^^

**Project-owned implementation**

* ``fw/shared/ifl/thread_ifl_command_rx.c`` - dispatches commands and sends
  acknowledgments and responses.
* ``fw/shared/verification/verification.c`` - implements verification operations
  in verification images.
* ``fw/shared/verification/ifl_stress.c`` - implements the verification-only
  IFL burst and receive-load operation.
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

The :ref:`easnfw_common_req_019_test_cases` exercise the readiness operation
locally on EASNFW-SENSOR and over IFL on EASNFW-CLOUD. They do not exercise all
operations, invalid requests or failure paths. The local case invokes the
handler directly rather than through IFL.
