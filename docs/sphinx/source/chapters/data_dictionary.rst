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
   * - ``CONFIG_IFL_UART_TX_MUTEX_TIMEOUT``
     - Both
     - Time to wait for ``ifl_uart_tx_mutex`` when transmitting a frame, in
       milliseconds
     - ``100``
   * - ``CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS``
     - Both
     - Maximum number of attempts to transmit ``IFL_CMD_FW_INFO``
     - ``5``
   * - ``CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT``
     - Both
     - Time to wait for the response to ``IFL_CMD_FW_INFO``, in milliseconds
     - ``500``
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
   * - ``ifl_tx_seq``
     - Both
     - Sequence number of the command being transmitted
   * - ``ifl_tx_cmd_time``
     - Both
     - Time when the command being transmitted was sent
   * - ``ifl_tx_ack_time``
     - Both
     - Time when the acknowledgement of the command being transmitted was
       received
   * - ``ifl_next_tx_seq``
     - Both
     - Sequence number to be used by the next transmitted command
   * - ``ifl_cmd_attempt_cnt``
     - Both
     - Number of transmission attempts made for the current command
   * - ``ifl_rx_status``
     - Both
     - Status of the command being handled by the IFL Command RX Thread; see
       :ref:`ifl_stat_values`
   * - ``ifl_rx_response``
     - Both
     - Response data provided by the handler of the command being handled
   * - ``ifl_last_rx_cmd``, ``ifl_last_rx_seq``
     - Both
     - Command identifier and sequence number of the last accepted command
   * - ``ifl_last_rx_status``
     - Both
     - Status sent in the acknowledgement of the last accepted command
   * - ``ifl_last_rx_response``
     - Both
     - Response data sent for the last accepted command
   * - ``ifl_last_rx_seq_valid``
     - Both
     - ``true`` if the ``ifl_last_rx_*`` variables hold valid values
   * - ``ifl_rx_frame``
     - Both
     - Bytes of the frame being received
   * - ``ifl_rx_frame_len``
     - Both
     - Number of bytes in ``ifl_rx_frame``
   * - ``ifl_rx_frame_expected_len``
     - Both
     - Total number of bytes expected for the frame being received, or ``0`` if
       the frame header was not received completely
   * - ``ifl_rx_last_chunk_time``
     - Both
     - Time when the most recent chunk of data was received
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

Status values sent in IFL acknowledgements (``ifl_rx_status``,
``ifl_last_rx_status``). A command is accepted if its
status is ``IFL_STAT__OK``. The values are the ones of the pre-refactor
protocol that apply to the current requirements (fragmentation-related values
are left out until they are required).

.. list-table::
   :header-rows: 1
   :widths: 35 65

   * - Value
     - Meaning
   * - ``IFL_STAT__OK``
     - Command received and accepted
   * - ``IFL_STAT__UNKNOWN_CMD``
     - Command not exposed by this firmware
   * - ``IFL_STAT__BAD_LEN``
     - Invalid command payload length
   * - ``IFL_STAT__BAD_PARAM``
     - Invalid command payload content
   * - ``IFL_STAT__BUSY``
     - Command temporarily unavailable; the sender may retry
   * - ``IFL_STAT__NOT_SUPPORTED``
     - Known command not available now
   * - ``IFL_STAT__NO_MEMORY``
     - Receiver cannot store the incoming data
   * - ``IFL_STAT__INTERNAL_ERR``
     - Unspecified receiver error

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
   * - ``IFL_INIT_STATUS_SYNC_OBJ_CREATE_FAILED``
     - Creating ``ifl_sync_tx_mutex`` or one of the IFL semaphores failed
   * - ``IFL_INIT_STATUS_TX_THREAD_FAILED``
     - Creating or starting the IFL Command TX Thread failed
   * - ``IFL_INIT_STATUS_RX_THREAD_FAILED``
     - Creating or starting the IFL Command RX Thread failed
   * - ``IFL_INIT_STATUS_FRAME_PARSER_THREAD_FAILED``
     - Creating or starting the IFL Frame Parser Thread failed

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
   * - ``IFL_TX_REQ_STATUS_MUTEX_TIMEOUT``
     - Locking ``ifl_sync_tx_mutex`` timed out
   * - ``IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT``
     - Putting the message in the IFL Command TX Message Queue timed out
   * - ``IFL_TX_REQ_STATUS_START_HANDLE_TIMEOUT``
     - The IFL Command TX Thread did not start handling the message in time
   * - ``IFL_TX_REQ_STATUS_FINISH_HANDLE_TIMEOUT``
     - The IFL Command TX Thread did not finish handling the message in time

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
     - IFL command requesting the peer firmware's version and reset reason
   * - ``UART_RX_RDY``, ``UART_RX_BUF_REQUEST``, ``UART_RX_BUF_RELEASED``,
       ``UART_RX_STOPPED``, ``UART_RX_DISABLED``
     - Both
     - Zephyr asynchronous UART API events handled by the IFL UART module
       (see :ref:`objects_ifl_uart_events`)
   * - ``ERR_IFL_INIT_FAILED``
     - Both
     - IFL module initialization failed
   * - ``ERR_PEER_HANDSHAKE_FAILED``
     - Both
     - Peer firmware handshake failed
   * - ``ERR_IFL_RX_THREAD_INVALID_CRC``
     - Both
     - Received frame with an invalid CRC
   * - ``ERR_IFL_TX_THREAD_INVALID_CRC``
     - Both
     - Received an acknowledgement or response with an invalid CRC
   * - ``ERR_IFL_TX_THREAD_UNEXPECTED_ACK``
     - Both
     - Received an unexpected acknowledgement
   * - ``ERR_IFL_TX_THREAD_UNEXPECTED_RSP``
     - Both
     - Received an unexpected response
   * - ``ERR_IFL_UART_TX_MUTEX_TIMEOUT``
     - Both
     - Could not lock ``ifl_uart_tx_mutex`` to transmit a frame
   * - ``ERR_IFL_RX_THREAD_UNKNOWN_FRAME_TYPE``
     - Both
     - Received a frame of an unknown type
   * - ``ERR_IFL_RX_OVERSIZED_PAYLOAD``
     - Both
     - Received a frame header with a payload length greater than the maximum
   * - ``ERR_IFL_RX_CHUNK_QUEUE_FULL``
     - Both
     - Could not put a received chunk in the IFL UART RX Chunk Queue
   * - ``ERR_IFL_RX_MSGQ_FULL``
     - Both
     - Could not put a received frame in the IFL Command RX Message Queue or in
       the IFL Command TX Reply Queue
   * - ``ERR_IFL_RX_UART_ERROR``
     - Both
     - UART reception stopped because of an error
   * - ``ERR_IFL_RX_UART_ENABLE_FAILED``
     - Both
     - Could not re-enable the UART reception

Structures
==========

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
     - Command data, only applicable to commands that need to pass data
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
     - Complete received frame (SOF, header, payload and CRC)
   * - ``len``
     - Length of the received frame, in bytes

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
   * - ``reset``
     - ``true`` if the frame being received, if any, shall be discarded
