***************
Data Dictionary
***************

This chapter lists the variables, constants and structures referenced in the
requirements. The **Firmware** column indicates in which firmware each item
exists: EASNFW-SENSOR, EASNFW-CLOUD or both. See :doc:`objects` for threads,
queues,
semaphores and other objects.

Kconfig Project Parameters
==========================

``CONFIG_EASNFW_COMPONENT`` selects which EASNFW component is running. It is
used by requirements whose behavior differs between the components.

.. list-table::
   :header-rows: 1
   :widths: 32 10 38 20

   * - Parameter
     - Firmware
     - Description
     - Default
   * - ``CONFIG_EASNFW_COMPONENT``
     - Both
     - EASNFW component running: ``EASNFW_COMPONENT_SENSOR`` (EASNFW-SENSOR)
       or ``EASNFW_COMPONENT_CLOUD`` (EASNFW-CLOUD)
     - None (set by each firmware's project configuration)
   * - ``CONFIG_IFL_ACK_TIMEOUT``
     - Both
     - Time to wait for the acknowledgement of a transmitted IFL command, in
       milliseconds
     - ``100``
   * - ``CONFIG_IFL_UART_BAUDRATE``
     - Both
     - Baud rate of the IFL UART interface, in baud
     - ``1000000``
   * - ``CONFIG_IFL_UART_RX_BUF_SIZE``
     - Both
     - Size of each of the IFL UART reception buffers, in bytes
     - ``256``
   * - ``CONFIG_IFL_RX_CHUNK_QUEUE_SIZE``
     - Both
     - Provisional maximum number of queued UART receive chunks; see
       :ref:`limitation_ifl_rx_queue`
     - ``32``
   * - ``CONFIG_IFL_RX_FRAME_QUEUE_SIZE``
     - Both
     - Maximum number of frames in each IFL command RX and reply queue
     - ``4``
   * - ``CONFIG_IFL_TX_QUEUE_SIZE``
     - Both
     - Maximum number of queued IFL command transmission requests
     - ``4``
   * - ``CONFIG_IFL_UART_TX_MUTEX_TIMEOUT``
     - Both
     - Time to wait for ``ifl_uart_tx_mutex`` when transmitting a frame, in
       milliseconds
     - ``100``
   * - ``CONFIG_IFL_UART_TX_TIMEOUT``
     - Both
     - Maximum time to wait for a UART frame transmission to complete, in
       milliseconds
     - ``1000``
   * - ``CONFIG_IFL_UART_TX_ABORT_TIMEOUT``
     - Both
     - Maximum time to wait for confirmation after aborting a timed-out UART
       transmission, in milliseconds
     - ``100``
   * - ``CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS``
     - Both
     - Maximum number of attempts to transmit ``IFL_CMD_FW_INFO``
     - ``5``
   * - ``CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT``
     - Both
     - Time to wait for the response to ``IFL_CMD_FW_INFO``, in milliseconds
     - ``500``
   * - ``CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS``
     - EASNFW-CLOUD
     - Delay between LTE setup retries and UTC update checks, in seconds
     - ``60``
   * - ``CONFIG_BOUNDED_RESET_MIN_INTERVAL``
     - Both
     - Minimum accumulated uptime for a subsequent recovery reset, in
       milliseconds; see :ref:`easnfw_common_req_021`
     - ``120000``
   * - ``CONFIG_IFL_RX_INTERCHUNK_TIMEOUT``
     - Both
     - Maximum time between two chunks of data received through the IFL UART
       interface belonging to the same frame, in milliseconds
     - ``50``
   * - ``CONFIG_IFL_TX_ASYNC_MSGQ_PUT_TIMEOUT``
     - Both
     - Time to wait for space in the IFL Command TX Message Queue when
       handling an asynchronous transmission request, in milliseconds
     - ``100``
   * - ``CONFIG_IFL_TX_SYNC_MSGQ_PUT_TIMEOUT``
     - Both
     - Time to wait for space in the IFL Command TX Message Queue when
       handling a synchronous transmission request, in milliseconds
     - ``100``
   * - ``CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT``
     - Both
     - Time to wait for ``ifl_sync_tx_mutex`` when handling a synchronous
       transmission request, in milliseconds
     - ``5000``
   * - ``CONFIG_IFL_TX_MSG_HANDLE_START_TIMEOUT``
     - Both
     - Time for the IFL Command TX Thread to finish handling the other
       messages in the IFL Command TX Message Queue, in milliseconds
     - ``5000``
   * - ``CONFIG_IFL_TX_MSG_HANDLE_FINISH_TIMEOUT_MARGIN``
     - Both
     - Margin to account for the execution of the logic involved in
       performing an IFL command transmission, in milliseconds
     - ``100``

Global Variables
================

Global variables are shared across requirements.

.. list-table::
   :header-rows: 1
   :widths: 30 12 58

   * - Variable
     - Firmware
     - Description and possible values
   * - ``g_ifl_init_status``
     - Both
     - Result of the IFL module initialization; see
       :ref:`ifl_init_status_values`
   * - ``g_peer_handshake_status``
     - Both
     - Result of the peer firmware handshake; see
       :ref:`peer_handshake_status_values`
   * - ``g_peer_handshake_tx_status``
     - Both
     - Status returned by the handshake transmission request, valid only if
       the request was made; see
       :ref:`ifl_tx_req_status_values`
   * - ``g_peer_handshake_ack_timed_out``
     - Both
     - ``true`` if none of the ``IFL_CMD_FW_INFO`` transmission attempts were
       acknowledged, ``false`` otherwise
   * - ``g_peer_handshake_cmd_acked``
     - Both
     - ``true`` if at least one of the attempts was acknowledged, ``false``
       otherwise
   * - ``g_peer_handshake_cmd_accepted``
     - Both
     - ``true`` if at least one of the attempts was acknowledged with a status
       indicating that the command was accepted, ``false`` otherwise
   * - ``g_peer_handshake_response_timed_out``
     - Both
     - ``true`` if none of the attempts got a response in time, ``false``
       otherwise
   * - ``g_peer_fw_ver``
     - Both
     - Version of the peer firmware: EASNFW-CLOUD's version on EASNFW-SENSOR,
       EASNFW-SENSOR's version on EASNFW-CLOUD
   * - ``g_peer_resetreas``
     - Both
     - Reset reason of the peer SoC: nRF9151's on EASNFW-SENSOR, nRF5340's on
       EASNFW-CLOUD
   * - ``g_peer_info_valid``
     - Both
     - ``true`` if a valid peer information snapshot has been received; the
       snapshot may be stale after a peer reset
   * - Peer information receive order
     - Both
     - Receive order of the frame used for the current peer information
       snapshot; see :ref:`easnfw_common_req_013`

IFL Module Variables
====================

.. list-table::
   :header-rows: 1
   :widths: 30 12 58

   * - Variable
     - Firmware
     - Description and possible values
   * - ``ifl_tx_cmd``
     - Both
     - Command identifier of the command being transmitted
   * - ``ifl_tx_request_id``
     - Both
     - Random request ID of the command being transmitted
   * - ``ifl_tx_cmd_time``
     - Both
     - Time when the command being transmitted was sent
   * - ``ifl_tx_ack_time``
     - Both
     - Time when the acknowledgement of the command being transmitted was
       received
   * - ``ifl_cmd_attempt_cnt``
     - Both
     - Number of transmission attempts made for the current command
   * - ``ifl_uart_tx_available``
     - Both
     - ``true`` if the IFL UART module can start a transmission; ``false`` after
       the module fails closed
   * - Active UART transmission
     - Both
     - Module-owned frame buffer and its recorded terminal event, either
       ``UART_TX_DONE``, ``UART_TX_ABORTED`` or no event yet
   * - ``ifl_rx_status``
     - Both
     - Status of the command being handled by the IFL Command RX Thread; see
       :ref:`ifl_stat_values`
   * - ``ifl_rx_response``
     - Both
     - Response data provided by the handler of the command being handled
   * - ``ifl_rx_encoded_frame``
     - Both
     - Encoded frame bytes collected since the last delimiter
   * - ``ifl_rx_encoded_len``
     - Both
     - Number of bytes in ``ifl_rx_encoded_frame``
   * - ``ifl_rx_discarding``
     - Both
     - ``true`` while discarding input through the next frame delimiter;
       ``false`` while collecting encoded frame bytes
   * - ``ifl_rx_frame``, ``ifl_rx_frame_len``
     - Both
     - Decoded frame and its length, in bytes
   * - ``ifl_rx_last_chunk_time``
     - Both
     - Time when the most recent chunk of data was received
   * - ``ifl_rx_loss_count``
     - Both
     - Receive-stream discontinuity counter, maintained by the IFL UART module
   * - ``ifl_rx_seen_loss_count``
     - Both
     - Loss count of the most recently processed chunk
   * - ``ifl_rx_order``
     - Both
     - 64-bit receive-frame counter; see :ref:`easnfw_common_req_015`
   * - ``ifl_rx_buf_a``, ``ifl_rx_buf_b``
     - Both
     - UART reception buffers, used alternately
   * - ``ifl_rx_next_buf``
     - Both
     - UART reception buffer to give to the UART driver on its next buffer
       request

.. _ifl_stat_values:

IFL Status Values
-----------------

Status values sent in IFL acknowledgements (``ifl_rx_status``). A command is
accepted if its status is ``IFL_STAT__OK``. The values are the ones of the pre-refactor
protocol that apply to the current requirements (fragmentation-related values
are left out until they are required).

.. list-table::
   :header-rows: 1
   :widths: 35 65

   * - Value
     - Meaning
   * - ``IFL_STAT__OK``
     - ``0x00``: command received and accepted
   * - ``IFL_STAT__UNKNOWN_CMD``
     - ``0x01``: command not exposed by this firmware
   * - ``IFL_STAT__BAD_LEN``
     - ``0x02``: invalid command payload length
   * - ``IFL_STAT__BAD_PARAM``
     - ``0x03``: invalid command payload content
   * - ``IFL_STAT__BUSY``
     - ``0x04``: command temporarily unavailable; the sender may retry
   * - ``IFL_STAT__NOT_SUPPORTED``
     - ``0x05``: known command not available now
   * - ``IFL_STAT__NO_MEMORY``
     - ``0x07``: receiver cannot store the incoming data
   * - ``IFL_STAT__INTERNAL_ERR``
     - ``0xFF``: unspecified receiver error

.. _ifl_init_status_values:

IFL Initialization Status Values
--------------------------------

Values of ``ifl_init_status``, stored in ``g_ifl_init_status``. The numeric
values are an implementation decision.

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Value
     - Meaning
   * - ``IFL_INIT_STATUS_SUCCESS``
     - IFL module initialized successfully
   * - ``IFL_INIT_STATUS_UART_INIT_FAILED``
     - Initializing the IFL UART interface failed
   * - ``IFL_INIT_STATUS_QUEUE_INIT_FAILED``
     - Preparing an IFL message queue failed
   * - ``IFL_INIT_STATUS_SYNC_OBJ_CREATE_FAILED``
     - Creating ``ifl_sync_tx_mutex``, ``ifl_uart_tx_mutex`` or
       ``ifl_uart_tx_event_sem``, or preparing the startup gate, failed
   * - ``IFL_INIT_STATUS_TX_THREAD_FAILED``
     - Creating or starting the IFL Command TX Thread failed
   * - ``IFL_INIT_STATUS_RX_THREAD_FAILED``
     - Creating or starting the IFL Command RX Thread failed
   * - ``IFL_INIT_STATUS_FRAME_PARSER_THREAD_FAILED``
     - Creating or starting the IFL Frame Parser Thread failed
   * - ``IFL_INIT_STATUS_UART_RX_ENABLE_FAILED``
     - Enabling IFL UART reception failed

.. _peer_handshake_status_values:

Peer Handshake Status Values
----------------------------

Values stored in ``g_peer_handshake_status``.

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Value
     - Meaning
   * - ``PEER_HANDSHAKE_STATUS_SUCCESS``
     - The peer firmware acknowledged and accepted ``IFL_CMD_FW_INFO`` and
       responded in time
   * - ``PEER_HANDSHAKE_STATUS_FAILED``
     - The handshake failed

.. _ifl_tx_req_status_values:

IFL Transmission Request Status Values
--------------------------------------

Values of the status returned by IFL transmission requests.

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Value
     - Meaning
   * - ``IFL_TX_REQ_STATUS_SUCCESS``
     - The request was handled; for synchronous requests, the results of the
       transmission are returned with it
   * - ``IFL_TX_REQ_STATUS_UNAVAILABLE``
     - IFL initialization has not succeeded
   * - ``IFL_TX_REQ_STATUS_MUTEX_TIMEOUT``
     - Locking ``ifl_sync_tx_mutex`` timed out
   * - ``IFL_TX_REQ_STATUS_NO_RESOURCES``
     - Creating the synchronous request's completion record or copying its
       command data or transmission results failed
   * - ``IFL_TX_REQ_STATUS_ID_GENERATION_FAILED``
     - Generating a request ID failed; no command attempt was transmitted
   * - ``IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT``
     - Putting the message in the IFL Command TX Message Queue timed out
   * - ``IFL_TX_REQ_STATUS_START_HANDLE_TIMEOUT``
     - The IFL Command TX Thread did not start handling the message in time
   * - ``IFL_TX_REQ_STATUS_FINISH_HANDLE_TIMEOUT``
     - The IFL Command TX Thread did not finish handling the message in time
   * - ``IFL_TX_REQ_STATUS_INVALID_PARAM``
     - A request parameter is invalid

.. _dd_constants:

Constants and Enumerations
==========================

.. list-table::
   :header-rows: 1
   :widths: 35 12 53

   * - Name
     - Firmware
     - Description and possible values
   * - ``IFL_CMD_FW_INFO``
     - Both
     - ``0x02``: exchange firmware versions and reset reasons; see
       :ref:`ifl_wire_format`
   * - ``IFL_CMD_CLOUD_STATUS``
     - Both
     - ``0x03``: retrieve EASNFW-CLOUD connectivity status; see
       :ref:`easnfw_cloud_req_002`
   * - ``IFL_CMD_DIAGNOSTIC_PUBLISH``
     - Both
     - ``0x07``: submit an EASNFW-SENSOR fatal-event message; see
       :ref:`easnfw_cloud_req_006`
   * - ``IFL_CMD_VERIFICATION``
     - Both, verification images only
     - ``0xF0``: verification operations; see
       :ref:`verification_ifl_diagnostics`
   * - ``UART_RX_RDY``, ``UART_RX_BUF_REQUEST``, ``UART_RX_BUF_RELEASED``,
       ``UART_RX_STOPPED``, ``UART_RX_DISABLED``, ``UART_TX_DONE``,
       ``UART_TX_ABORTED``
     - Both
     - Zephyr asynchronous UART API events handled by the IFL UART module
       (see :ref:`objects_ifl_uart_events`)
   * - ``ERR_IFL_INIT_FAILED``
     - Both
     - IFL module initialization failed
   * - ``ERR_PEER_HANDSHAKE_FAILED``
     - Both
     - Peer firmware handshake failed
   * - ``ERR_IFL_RX_FRAME_INVALID_CRC``
     - Both
     - Received frame with an invalid CRC
   * - ``ERR_IFL_TX_THREAD_UNEXPECTED_ACK``
     - Both
     - Received an unexpected acknowledgement
   * - ``ERR_IFL_TX_THREAD_UNEXPECTED_RSP``
     - Both
     - Received an unexpected response
   * - ``ERR_IFL_TX_REQUEST_ID_FAILED``
     - Both
     - Could not generate a request ID
   * - ``ERR_IFL_UART_TX_MUTEX_TIMEOUT``
     - Both
     - Could not lock ``ifl_uart_tx_mutex`` to transmit a frame
   * - ``ERR_IFL_UART_TX_FAILED``
     - Both
     - UART frame transmission failed or timed out
   * - ``ERR_IFL_UART_TX_UNAVAILABLE``
     - Both
     - UART TX was disabled because an ongoing transmission could not be
       confirmed stopped
   * - ``ERR_IFL_RX_THREAD_UNKNOWN_FRAME_TYPE``
     - Both
     - Received a frame of an unknown type
   * - ``ERR_IFL_RX_FRAME_INVALID``
     - Both
     - Invalid COBS encoding, frame structure or length, or an encoded frame
       exceeding the maximum size
   * - ``ERR_IFL_RX_CHUNK_QUEUE_FULL``
     - Both
     - Could not put a received chunk in the IFL UART RX Chunk Queue
   * - ``ERR_IFL_RX_MSGQ_FULL``
     - Both
     - Could not put a received frame in the IFL Command RX Message Queue or in
       the IFL Command TX Reply Queue
   * - ``ERR_IFL_RX_ORDER_EXHAUSTED``
     - Both
     - Receive-frame counter exhausted; further frames cannot be delivered
   * - ``ERR_IFL_RX_UART_ERROR``
     - Both
     - UART reception stopped because of an error
   * - ``ERR_IFL_RX_UART_ENABLE_FAILED``
     - Both
     - Could not re-enable the UART reception

Structures
==========

.. _ifl_wire_format:

IFL Wire Format
---------------

Both firmwares use 1 Mbaud, 8 data bits, no parity, one stop bit and RTS/CTS
flow control by default. Multi-byte integers, including the CRC, are encoded
little-endian. The maximum payload is 2048 bytes.

Each transmitted frame is ``0x00``, followed by the standard Consistent
Overhead Byte Stuffing (COBS) encoding of the decoded frame, followed by
``0x00``. The encoded frame contains no ``0x00`` bytes. Both delimiters are
transmitted for every frame; adjacent frames therefore have consecutive
delimiters, which do not represent an empty frame.

In the COBS encoding, each nonzero code byte counts itself and the following
nonzero data bytes. A code smaller than ``0xFF`` represents a zero byte after
its data bytes if another code block follows. A code whose data bytes extend
past the encoded frame is invalid.

The decoded frame consists of a 22-byte header, the payload and a 2-byte CRC:

.. list-table::
   :header-rows: 1
   :widths: 15 15 70

   * - Field
     - Bytes
     - Value
   * - SOF
     - 1
     - ``0xA5``
   * - Type
     - 1
     - Command ``0x01``, acknowledgement ``0x02`` or response ``0x03``
   * - Command
     - 1
     - Command identifier, echoed in acknowledgements and responses
   * - Request ID
     - 16
     - Random command identifier, echoed in acknowledgements and responses
   * - Flags
     - 1
     - Reserved; all bits are zero
   * - Length
     - 2
     - Payload length in bytes
   * - Payload
     - Length
     - Command, acknowledgement or response data
   * - CRC
     - 2
     - CRC-16/CCITT-FALSE over Type through Payload, with initial value
       ``0xFFFF``, polynomial ``0x1021``, no reflection and final XOR ``0``

The maximum decoded frame size is 2072 bytes. The maximum encoded frame size,
excluding delimiters, is 2081 bytes; the maximum transmitted frame size,
including both delimiters, is 2083 bytes.

Each new command uses 16 bytes generated by a cryptographically secure random
source; all attempts for that command reuse the same request ID. Random ID
collisions are possible but highly unlikely. An acknowledgement payload is six
bytes: the one-byte :ref:`status <ifl_stat_values>`, one reserved byte and a
four-byte offset. The reserved byte and offset are zero for the commands
currently specified.

``IFL_CMD_FW_INFO`` requires a response. Both the command and response payloads
contain the sender's information: a one-byte version length from 1 to 255, that
many valid UTF-8 bytes containing the firmware version without a terminating
NUL, and a four-byte Zephyr hardware-information reset-cause bitmask. Each
payload length is exactly the version length plus five bytes.

``IFL_CMD_CLOUD_STATUS`` has an empty request and a 16-byte response: a
one-byte format version (``2``), one-byte registration state, one-byte UTC
validity flag, a four-byte signed setup error and an eight-byte signed UTC
timestamp in milliseconds, followed by a one-byte best-effort UTC source:
0 unknown, 1 modem, 2 NTP or 3 external. Multi-byte values are little-endian.
When UTC is invalid, its timestamp is zero and its source is unknown. State
values are listed under ``cloud_status`` in :doc:`verification`.

This format uses COBS framing and extends the pre-refactor protocol with
response frames, request IDs and ``IFL_CMD_FW_INFO``. Both firmwares must use
the same format. The version 2 status response is not compatible with the
earlier 15-byte version 1 response; deploy matching firmware on both devices.

.. _dd_ifl_tx_msgq_data:

``ifl_tx_msgq_data``
--------------------

Data of the messages exchanged via the IFL Command TX Message Queue. Exists
in both firmwares.

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Field
     - Description
   * - ``tx_param.cmd``
     - Command to be sent through IFL
   * - ``tx_param.synchronous``
     - ``true`` for a synchronous transmission request, ``false`` for an
       asynchronous one
   * - ``tx_param.max_attempts``
     - Maximum number of transmission attempts
   * - ``tx_param.wait_for_response``
     - ``true`` if the IFL Command TX Thread should wait for the response,
       only applicable to commands that require a response
   * - ``tx_param.response_timeout``
     - Response timeout in milliseconds, only applicable to commands that
       require a response
   * - ``tx_param.cmd_data``
     - Command data, only applicable to commands that need to pass data; for
       synchronous requests, the data is retained by the completion record
   * - ``tx_param.req_tid``
     - ID of the thread that requested the transmission
   * - ``results.ack_timed_out``
     - ``true`` if none of the attempts were acknowledged
   * - ``results.cmd_acked``
     - ``true`` if at least one of the attempts was acknowledged
   * - ``results.cmd_accepted``
     - ``true`` if at least one of the attempts received an acknowledgement
       status indicating that the command was accepted
   * - ``results.response_timed_out``
     - ``true`` if none of the attempts got the expected response within
       ``tx_param.response_timeout``
   * - ``results.response``
     - Command response, if at least one attempt received a response in time
   * - ``results.response_order``
     - Receive order of the response, if one was received
   * - ``completion``
     - Reference to the :ref:`completion record <dd_ifl_tx_completion>` for a
       synchronous request; not used for an asynchronous request

.. _dd_ifl_tx_completion:

IFL Transmission Completion Record
----------------------------------

Each synchronous transmission request has a separate completion record in both
firmwares. It remains valid until the requester and the IFL Command TX Thread
have both released it. See :ref:`easnfw_common_req_002` and
:ref:`easnfw_common_req_004`.

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Item
     - Description
   * - Timeout state
     - Indicates whether the requester timed out; accesses are synchronized
       with semaphore gives
   * - ``msg_start_handle_sem``, ``msg_finish_handle_sem``
     - Per-request semaphores described in :doc:`objects`
   * - Transmission results
     - Results and any response data retained until the record is reclaimed
   * - Result-transfer status
     - ``IFL_TX_REQ_STATUS_SUCCESS``, ``IFL_TX_REQ_STATUS_NO_RESOURCES`` or
       ``IFL_TX_REQ_STATUS_ID_GENERATION_FAILED``
   * - Command data
     - Copy of the request's command data retained until the record is reclaimed

.. _dd_ifl_rx_msgq_data:

``ifl_rx_msgq_data``
--------------------

Data of the messages exchanged via the IFL Command RX Message Queue and the IFL
Command TX Reply Queue. Exists in both firmwares.

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Field
     - Description
   * - ``frame``
     - Decoded frame (SOF, header, payload and CRC) that passed structural and
       CRC checks
   * - ``len``
     - Length of the received frame, in bytes
   * - ``receive_order``
     - Frame's receive order, assigned before it is put in either queue

.. _dd_ifl_chunk_msgq_data:

``ifl_chunk_msgq_data``
-----------------------

Data of the messages exchanged via the IFL UART RX Chunk Queue. Exists in both
firmwares.

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Field
     - Description
   * - ``data``
     - Chunk of data received through the IFL UART interface
   * - ``len``
     - Length of the chunk, in bytes
   * - ``time``
     - Time when the chunk was received
   * - ``loss_count``
     - Receive-stream discontinuity count when the chunk was queued
