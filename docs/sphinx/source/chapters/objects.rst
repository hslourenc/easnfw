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
   * - Error Handling module
     - Both
     - Initialization module; see :ref:`easnfw_common_req_011`
     - Reports the errors received through the Error Handling Queue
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
     - Gets from the Error Handling Queue
     - Handles the errors reported through the Error Handling Queue; see
       :ref:`easnfw_sensor_req_001` and :ref:`easnfw_cloud_req_001`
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
