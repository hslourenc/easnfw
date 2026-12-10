**************************
EASNFW-COMMON Requirements
**************************

These requirements apply to both EASNFW-SENSOR and EASNFW-CLOUD.

Variables, constants and structures are described in :doc:`data_dictionary`,
and objects such as threads, queues and semaphores in :doc:`objects`.

Initialization
==============

.. _easnfw_common_req_011:

EASNFW-COMMON-REQ-011: Error Handling Module Initialization
-----------------------------------------------------------

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the application is booted, the Initialization module shall initialize the
Error Handling module by creating and starting the Error Handling Thread.

Verification
^^^^^^^^^^^^

.. TODO

.. _easnfw_common_req_012:

EASNFW-COMMON-REQ-012: IFL Module Initialization
------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_004`, :ref:`easnfw_common_req_005` and
:ref:`easnfw_common_req_015` for the IFL Command TX Thread, the IFL Command RX
Thread and the IFL Frame Parser Thread.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the Error Handling module initialization succeeds, the Initialization
module shall:

#. initialize the IFL module by:

   #. initializing the UART interface used by the IFL module
   #. creating the mutexes ``ifl_sync_tx_mutex`` and ``ifl_uart_tx_mutex`` and
      the binary semaphores ``msg_start_handle_sem`` and
      ``msg_finish_handle_sem``, each with an initial count of ``0`` and a
      count limit of ``1`` (see :ref:`easnfw_common_req_002` and
      :ref:`easnfw_common_req_004`)
   #. creating and starting the IFL Command TX Thread
   #. creating and starting the IFL Command RX Thread
   #. creating and starting the IFL Frame Parser Thread

#. if any of the above fails:

   #. update ``g_ifl_init_status`` with the ``ifl_init_status`` failure value
      corresponding to the step that failed
   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_INIT_FAILED`` error without a timeout

#. else:

   #. update ``g_ifl_init_status`` with ``IFL_INIT_STATUS_SUCCESS``

Verification
^^^^^^^^^^^^

.. TODO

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
response to ``IFL_CMD_FW_INFO``.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL module initialization succeeds, the Initialization module shall:

#. request the IFL module to perform a synchronous IFL transmission with the
   following parameters:

   * ``cmd``: ``IFL_CMD_FW_INFO``
   * ``req_tid``: ID of the current thread
   * ``max_attempts``: ``CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS``
   * ``wait_for_response``: ``true``
   * ``response_timeout``: ``CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT``

#. update the following variables according to the results of the transmission
   returned by the IFL module:

   * ``g_peer_handshake_ack_timed_out``: ``ack_timed_out``
   * ``g_peer_handshake_cmd_acked``: ``cmd_acked``
   * ``g_peer_handshake_cmd_accepted``: ``cmd_accepted``
   * ``g_peer_handshake_response_timed_out``: ``response_timed_out``
   * ``g_peer_fw_ver``: the peer firmware's version parsed from ``response`` if
     ``cmd_accepted == true`` and ``response_timed_out == false``
   * ``g_peer_resetreas``: the peer SoC's reset reason parsed from ``response``
     if ``cmd_accepted == true`` and ``response_timed_out == false``

#. if ``g_peer_handshake_cmd_acked == false`` or
   ``g_peer_handshake_cmd_accepted == false`` or
   ``g_peer_handshake_response_timed_out == true``:

   #. update ``g_peer_handshake_status`` with
      ``PEER_HANDSHAKE_STATUS_FAILED``
   #. put a message in the Error Handling Queue containing the
      ``ERR_PEER_HANDSHAKE_FAILED`` error without a timeout

#. else:

   #. update ``g_peer_handshake_status`` with
      ``PEER_HANDSHAKE_STATUS_SUCCESS``

Verification
^^^^^^^^^^^^

.. TODO

.. _easnfw_common_req_014:

EASNFW-COMMON-REQ-014: Firmware Information Command Handling
------------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_005` for how the IFL Command RX Thread executes
commands.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When the IFL Command RX Thread executes the ``IFL_CMD_FW_INFO`` command, the
command handler shall provide the following as the response data:

#. if ``CONFIG_EASNFW_COMPONENT`` is ``EASNFW_COMPONENT_SENSOR``:

   * EASNFW-SENSOR's version
   * the nRF5340 reset reason

#. else:

   * EASNFW-CLOUD's version
   * the nRF9151 reset reason

Verification
^^^^^^^^^^^^

.. TODO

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

Verification
^^^^^^^^^^^^

* :ref:`easnfw_common_req_001_test_cases`

Inter-Firmware Link (IFL)
=========================

.. _easnfw_common_req_002:

EASNFW-COMMON-REQ-002: Synchronous IFL Transmission Request
-----------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_004` for the IFL transmission parameters and
results.

``msg_start_handle_sem`` and ``msg_finish_handle_sem`` are binary semaphores
(initial count ``0``, count limit ``1``) that the IFL Command TX Thread uses
to signal that it started and finished handling the message that contains the
command to be transmitted. ``ifl_sync_tx_mutex`` serializes synchronous
transmission requests, since they share these semaphores. All of them are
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

#. lock ``ifl_sync_tx_mutex`` with a timeout of
   ``CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT`` milliseconds
#. if locking the mutex times out:

   #. return the request with status ``IFL_TX_REQ_STATUS_MUTEX_TIMEOUT``

#. reset semaphores ``msg_start_handle_sem`` and ``msg_finish_handle_sem``
#. put a message in the IFL Command TX Message Queue with a
   ``CONFIG_IFL_TX_SYNC_MSGQ_PUT_TIMEOUT``-millisecond timeout, using the IFL
   transmission parameters passed by the requester
#. if putting the message in the message queue times out:

   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with status ``IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT``

#. take ``msg_start_handle_sem`` with a timeout of
   ``CONFIG_IFL_TX_MSG_HANDLE_START_TIMEOUT`` milliseconds
#. if taking the semaphore times out:

   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with status ``IFL_TX_REQ_STATUS_START_HANDLE_TIMEOUT``

#. take ``msg_finish_handle_sem`` with a timeout of ``max_attempts *
   (response_timeout + CONFIG_IFL_ACK_TIMEOUT +
   CONFIG_IFL_TX_MSG_HANDLE_FINISH_TIMEOUT_MARGIN)`` milliseconds
#. if taking the semaphore times out:

   #. unlock ``ifl_sync_tx_mutex``
   #. return the request with status ``IFL_TX_REQ_STATUS_FINISH_HANDLE_TIMEOUT``

#. unlock ``ifl_sync_tx_mutex``
#. return the request with status ``IFL_TX_REQ_STATUS_SUCCESS`` and the results
   of the transmission

Verification
^^^^^^^^^^^^

.. TODO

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

#. put a message in the IFL Command TX Message Queue with a
   ``CONFIG_IFL_TX_ASYNC_MSGQ_PUT_TIMEOUT``-millisecond timeout, using the IFL
   transmission parameters passed by the requester
#. if putting the message in the message queue times out:

   #. return the request with status ``IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT``

#. else:

   #. return the request with status ``IFL_TX_REQ_STATUS_SUCCESS``

Verification
^^^^^^^^^^^^

.. TODO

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

The IFL Command TX Thread receives the acknowledgements and the responses to
the commands it transmits through the IFL Command TX Reply Queue (see
:ref:`easnfw_common_req_006`), which contains messages of type
``ifl_rx_msgq_data``. ``ifl_tx_cmd`` and ``ifl_tx_seq`` are the command
identifier and the sequence number of the command being transmitted, used to
validate the frames received from that queue.

Transmitting a frame through the IFL UART interface, which is done by both the
IFL Command TX Thread and the IFL Command RX Thread, consists of locking
``ifl_uart_tx_mutex`` with a timeout of ``CONFIG_IFL_UART_TX_MUTEX_TIMEOUT``
milliseconds, sending the frame and unlocking the mutex. If locking the mutex
times out, the frame is not transmitted and a message is put in the Error
Handling Queue containing the ``ERR_IFL_UART_TX_MUTEX_TIMEOUT`` error without a
timeout.

``msg_start_handle_sem`` and ``msg_finish_handle_sem`` are the semaphores
described in :ref:`easnfw_common_req_002`; they are only used for synchronous
transmission requests.

``ifl_next_tx_seq`` is the sequence number to be used by the next command. All
attempts to transmit the same command use the same sequence number, so that the
receiver can detect retransmissions.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

The IFL Command TX Thread shall:

#. **IFL Command TX Thread Main Loop**: get the next message from the IFL
   Command TX Message Queue without a timeout
#. set ``ifl_cmd_attempt_cnt`` to ``0``
#. if ``ifl_tx_msgq_data.tx_param.synchronous == true``:

   #. give semaphore ``msg_start_handle_sem``

#. set ``ifl_tx_msgq_data.results.ack_timed_out`` to ``false``
#. set ``ifl_tx_msgq_data.results.cmd_acked`` to ``false``
#. set ``ifl_tx_msgq_data.results.cmd_accepted`` to ``false``
#. set ``ifl_tx_msgq_data.results.response_timed_out`` to ``true``
#. set ``ifl_tx_cmd`` to ``ifl_tx_msgq_data.tx_param.cmd`` and ``ifl_tx_seq``
   to ``ifl_next_tx_seq``, then increment ``ifl_next_tx_seq``
#. **Send Command Loop**: increment ``ifl_cmd_attempt_cnt``
#. if ``ifl_cmd_attempt_cnt`` is greater than
   ``ifl_tx_msgq_data.tx_param.max_attempts``:

   #. if ``ifl_tx_msgq_data.results.cmd_acked == false``:

      #. set ``ifl_tx_msgq_data.results.ack_timed_out`` to ``true``

   #. if ``ifl_tx_msgq_data.tx_param.synchronous == true``:

      #. give semaphore ``msg_finish_handle_sem``

   #. go to **IFL Command TX Thread Main Loop**

#. discard all the messages in the IFL Command TX Reply Queue without a
   timeout
#. transmit the command using ``ifl_tx_cmd`` and ``ifl_tx_seq``, setting the
   retransmit flag in the frame if ``ifl_cmd_attempt_cnt`` is greater than
   ``1``
#. set ``ifl_tx_cmd_time`` to the current time
#. **Wait Acknowledgement Loop**: get the next message from the IFL Command TX
   Reply Queue with a timeout equal to the time left until
   ``CONFIG_IFL_ACK_TIMEOUT`` milliseconds have passed since
   ``ifl_tx_cmd_time``
#. if getting the message times out:

   #. go to **Send Command Loop**

#. calculate the CRC-16/CCITT-FALSE over the received frame, from the frame
   type up to the end of the payload
#. if the calculated CRC is different from the CRC contained in the frame:

   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_TX_THREAD_INVALID_CRC`` error without a timeout
   #. go to **Wait Acknowledgement Loop**

#. if the frame type is not an acknowledgement, or the frame's command
   identifier is different from ``ifl_tx_cmd``, or the frame's sequence number
   is different from ``ifl_tx_seq``, or the frame's payload length is different
   from the size of an acknowledgement payload:

   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_TX_THREAD_UNEXPECTED_ACK`` error without a timeout
   #. go to **Wait Acknowledgement Loop**

#. set ``ifl_tx_msgq_data.results.cmd_acked`` to ``true``
#. if the status contained in the acknowledgement payload is ``IFL_STAT__OK``:

   #. set ``ifl_tx_msgq_data.results.cmd_accepted`` to ``true``

#. if the command requires a response,
   ``ifl_tx_msgq_data.tx_param.wait_for_response == true`` and
   ``ifl_tx_msgq_data.results.cmd_accepted == true``:

   #. set ``ifl_tx_ack_time`` to the current time
   #. **Wait Response Loop**: get the next message from the IFL Command TX Reply
      Queue with a timeout equal to the time left until
      ``ifl_tx_msgq_data.tx_param.response_timeout`` milliseconds have passed
      since ``ifl_tx_ack_time``
   #. if getting the message times out:

      #. go to **Send Command Loop**

   #. calculate the CRC-16/CCITT-FALSE over the received frame, from the frame
      type up to the end of the payload
   #. if the calculated CRC is different from the CRC contained in the frame:

      #. put a message in the Error Handling Queue containing the
         ``ERR_IFL_TX_THREAD_INVALID_CRC`` error without a timeout
      #. go to **Wait Response Loop**

   #. if the frame type is not a response, or the frame's command identifier is
      different from ``ifl_tx_cmd``, or the frame's sequence number is
      different from ``ifl_tx_seq``:

      #. put a message in the Error Handling Queue containing the
         ``ERR_IFL_TX_THREAD_UNEXPECTED_RSP`` error without a timeout
      #. go to **Wait Response Loop**

   #. set ``ifl_tx_msgq_data.results.response_timed_out`` to ``false``
   #. set ``ifl_tx_msgq_data.results.response`` to the response data contained
      in the frame's payload

#. if ``ifl_tx_msgq_data.tx_param.synchronous == true``:

   #. give semaphore ``msg_finish_handle_sem``

#. go to **IFL Command TX Thread Main Loop**

Verification
^^^^^^^^^^^^

.. TODO

.. _easnfw_common_req_005:

EASNFW-COMMON-REQ-005: IFL Command RX Thread
--------------------------------------------

Context
^^^^^^^

``ifl_rx_msgq_data`` is the data of the messages exchanged via the IFL Command
RX Message Queue, which contains the received frames that are not
acknowledgements or responses (see :ref:`easnfw_common_req_015`), with the
following fields:

* ``frame``: a complete received frame (SOF, header, payload and CRC)
* ``len``: the length of the received frame, in bytes

Transmitting a frame is described in :ref:`easnfw_common_req_004`.

The following variables hold the state of the last command received and
accepted:

* ``ifl_last_rx_cmd`` and ``ifl_last_rx_seq``: the command identifier and the
  sequence number of the command
* ``ifl_last_rx_status``: the status that was sent in the acknowledgement of the
  command
* ``ifl_last_rx_response``: the response data that was sent in the response to
  the command, if any
* ``ifl_last_rx_seq_valid``: set if the other variables hold valid values

``ifl_rx_status`` is the status of the command being handled, to be sent in its
acknowledgement. ``ifl_rx_response`` is the response data provided by the
command handler, to be sent in a response frame after the acknowledgement. It
only applies to commands that require a response.

The retransmit flag in the frame is set by the sender when it retransmits a
command because the original acknowledgement may have been lost.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

The IFL Command RX Thread shall:

#. **IFL Command RX Thread Main Loop**: get the next message from the IFL
   Command RX Message Queue without a timeout
#. calculate the CRC-16/CCITT-FALSE over the received frame, from the frame
   type up to the end of the payload
#. if the calculated CRC is different from the CRC contained in the frame:

   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_RX_THREAD_INVALID_CRC`` error without a timeout
   #. go to **IFL Command RX Thread Main Loop**

#. if the frame type is not a command:

   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_RX_THREAD_UNKNOWN_FRAME_TYPE`` error without a timeout
   #. go to **IFL Command RX Thread Main Loop**

#. if the retransmit flag is set in the frame, ``ifl_last_rx_seq_valid ==
   true``, and the frame's command identifier and sequence number are equal to
   ``ifl_last_rx_cmd`` and ``ifl_last_rx_seq``:

   #. transmit an acknowledgement for the command with status
      ``ifl_last_rx_status``, without executing the command again
   #. if the command requires a response and ``ifl_last_rx_status`` indicates
      that the command was accepted:

      #. transmit a response for the command with ``ifl_last_rx_response``,
         echoing the command identifier and sequence number of the received
         frame

   #. go to **IFL Command RX Thread Main Loop**

#. if the command identifier is not in the range of commands that the firmware
   can receive:

   #. set ``ifl_rx_status`` to ``IFL_STAT__UNKNOWN_CMD``

#. else if the frame's payload length is not valid for the command:

   #. set ``ifl_rx_status`` to ``IFL_STAT__BAD_LEN``

#. else:

   #. execute the command and set ``ifl_rx_status`` to the status returned by
      its handler and ``ifl_rx_response`` to the response data provided by its
      handler, if the command requires a response

#. set ``ifl_last_rx_cmd`` to the frame's command identifier,
   ``ifl_last_rx_seq`` to the frame's sequence number, ``ifl_last_rx_status`` to
   ``ifl_rx_status``, ``ifl_last_rx_response`` to ``ifl_rx_response`` and
   ``ifl_last_rx_seq_valid`` to ``true``
#. transmit an acknowledgement for the command with status ``ifl_rx_status``,
   echoing the command identifier and sequence number of the received frame
#. if the command requires a response and ``ifl_rx_status`` indicates that the
   command was accepted:

   #. transmit a response for the command with ``ifl_rx_response``, echoing the
      command identifier and sequence number of the received frame

#. go to **IFL Command RX Thread Main Loop**

Verification
^^^^^^^^^^^^

.. TODO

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

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_RX_RDY`` event happens in the context of the UART interface used
by IFL, the IFL UART module shall:

#. put a message in the IFL UART RX Chunk Queue without a timeout, containing a
   copy of the received data, its length and the current time, with ``reset``
   set to ``false``
#. if putting the message in the message queue failed:

   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_RX_CHUNK_QUEUE_FULL`` error without a timeout

Verification
^^^^^^^^^^^^

.. TODO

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

Verification
^^^^^^^^^^^^

.. TODO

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

Verification
^^^^^^^^^^^^

.. TODO

.. _easnfw_common_req_009:

EASNFW-COMMON-REQ-009: IFL UART Event Handler - Reception Stopped
-----------------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_006` for the IFL UART RX Chunk Queue and
:ref:`easnfw_common_req_015` for the handling of the ``reset`` messages.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_RX_STOPPED`` event happens in the context of the UART interface
used by
IFL, the IFL UART module shall:

#. put a message in the Error Handling Queue containing the
   ``ERR_IFL_RX_UART_ERROR`` error without a timeout
#. put a message in the IFL UART RX Chunk Queue without a timeout, with
   ``reset`` set to ``true``

Verification
^^^^^^^^^^^^

.. TODO

.. _easnfw_common_req_010:

EASNFW-COMMON-REQ-010: IFL UART Event Handler - Reception Disabled
------------------------------------------------------------------

Context
^^^^^^^

See :ref:`easnfw_common_req_006` for the IFL UART RX Chunk Queue,
:ref:`easnfw_common_req_015` for the handling of the ``reset`` messages and
:ref:`easnfw_common_req_007` for the UART reception buffers.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When a ``UART_RX_DISABLED`` event happens in the context of the UART interface
used by
IFL, the IFL UART module shall:

#. put a message in the IFL UART RX Chunk Queue without a timeout, with
   ``reset`` set to ``true``
#. enable the reception on ``ifl_rx_buf_a``
#. set ``ifl_rx_next_buf`` to ``ifl_rx_buf_b``
#. if enabling the reception failed:

   #. put a message in the Error Handling Queue containing the
      ``ERR_IFL_RX_UART_ENABLE_FAILED`` error without a timeout

Verification
^^^^^^^^^^^^

.. TODO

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
* ``reset``: set if the frame being received, if any, shall be discarded

Variables holding the state of the frame being received:

* ``ifl_rx_frame``: the bytes of the frame received so far
* ``ifl_rx_frame_len``: the number of bytes in ``ifl_rx_frame``
* ``ifl_rx_frame_expected_len``: the total number of bytes expected for the
  frame, or ``0`` if it is not known yet (the frame header was not received
  completely)
* ``ifl_rx_last_chunk_time``: the time when the most recent chunk was received

The complete frames are delivered to the IFL Command TX Thread (see
:ref:`easnfw_common_req_004`) if they are acknowledgements or responses, and to
the IFL Command RX Thread (see :ref:`easnfw_common_req_005`) otherwise, in
messages of type ``ifl_rx_msgq_data``.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

The IFL Frame Parser Thread shall:

#. **IFL Frame Parser Thread Main Loop**: get the next message from the IFL UART
   RX Chunk Queue without a timeout
#. if ``ifl_chunk_msgq_data.reset == true``:

   #. set ``ifl_rx_frame_len`` and ``ifl_rx_frame_expected_len`` to ``0``
   #. go to **IFL Frame Parser Thread Main Loop**

#. if ``ifl_rx_frame_len`` is not ``0`` and more than
   ``CONFIG_IFL_RX_INTERCHUNK_TIMEOUT`` milliseconds passed between
   ``ifl_rx_last_chunk_time`` and ``ifl_chunk_msgq_data.time``:

   #. set ``ifl_rx_frame_len`` and ``ifl_rx_frame_expected_len`` to ``0``

#. set ``ifl_rx_last_chunk_time`` to ``ifl_chunk_msgq_data.time``
#. **Byte Loop**: get the next byte of ``ifl_chunk_msgq_data.data``, or go to
   **IFL Frame Parser Thread Main Loop** if there are no more bytes
#. if ``ifl_rx_frame_len == 0`` and the byte is not the SOF marker:

   #. go to **Byte Loop**

#. append the byte to ``ifl_rx_frame`` and increment ``ifl_rx_frame_len``
#. if ``ifl_rx_frame_len`` is equal to the frame header size:

   #. get the payload length from the frame header
   #. if the payload length is greater than the maximum IFL payload size:

      #. put a message in the Error Handling Queue containing the
         ``ERR_IFL_RX_OVERSIZED_PAYLOAD`` error without a timeout
      #. set ``ifl_rx_frame_len`` and ``ifl_rx_frame_expected_len`` to ``0``
      #. go to **Byte Loop**

   #. set ``ifl_rx_frame_expected_len`` to the frame header size plus the
      payload length plus the CRC size

#. if ``ifl_rx_frame_expected_len`` is not ``0`` and ``ifl_rx_frame_len`` is
   equal to ``ifl_rx_frame_expected_len``:

   #. if the frame type is an acknowledgement or a response, put a message in
      the IFL Command TX Reply Queue containing ``ifl_rx_frame`` and
      ``ifl_rx_frame_len`` without a timeout, otherwise put a message in the
      IFL Command RX Message Queue containing them without a timeout
   #. if putting the message in the message queue failed:

      #. put a message in the Error Handling Queue containing the
         ``ERR_IFL_RX_MSGQ_FULL`` error without a timeout

   #. set ``ifl_rx_frame_len`` and ``ifl_rx_frame_expected_len`` to ``0``

#. go to **Byte Loop**

Verification
^^^^^^^^^^^^

.. TODO
