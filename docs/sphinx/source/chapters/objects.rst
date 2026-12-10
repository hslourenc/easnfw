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
   :widths: 25 12 63

   * - Module
     - Firmware
     - Description
   * - Initialization module
     - Both
     - Initializes the other modules when the application is booted
   * - Error Handling module
     - Both
     - Handles the errors reported through the Error Handling Queue
   * - IFL module
     - Both
     - Inter-Firmware Link: transmits and receives commands, acknowledgements
       and responses through the IFL UART interface

Threads
=======

.. list-table::
   :header-rows: 1
   :widths: 25 12 63

   * - Thread
     - Firmware
     - Description
   * - Error Handling Thread
     - Both
     - Handles the messages in the Error Handling Queue
   * - IFL Transmission Thread
     - Both
     - Transmits the commands in the IFL Transmission Message Queue; see
       :ref:`easnfw_common_req_004`
   * - IFL Reception Thread
     - Both
     - Handles the frames in the IFL Reception Message Queue; see
       :ref:`easnfw_common_req_005`

Callbacks
=========

.. list-table::
   :header-rows: 1
   :widths: 25 12 63

   * - Callback
     - Firmware
     - Description
   * - IFL UART receive callback
     - Both
     - Called by the UART driver, from interrupt context, with the events of
       the IFL UART interface reception; see :ref:`easnfw_common_req_006`

Message Queues
==============

.. list-table::
   :header-rows: 1
   :widths: 25 12 63

   * - Message queue
     - Firmware
     - Description
   * - Error Handling Queue
     - Both
     - Errors (``ERR_...``) to be handled by the Error Handling Thread
   * - IFL Transmission Message Queue
     - Both
     - Messages of type ``ifl_tx_msgq_data``
   * - IFL Reception Message Queue
     - Both
     - Messages of type ``ifl_rx_msgq_data``

Semaphores
==========

All semaphores are binary, created with an initial count of ``0`` and a count
limit of ``1`` when the IFL module is initialized (see
:ref:`easnfw_common_req_012`).

.. list-table::
   :header-rows: 1
   :widths: 25 12 63

   * - Semaphore
     - Firmware
     - Description
   * - ``msg_start_handle_sem``
     - Both
     - Given by the IFL Transmission Thread when it starts handling a
       synchronous transmission request
   * - ``msg_finish_handle_sem``
     - Both
     - Given by the IFL Transmission Thread when it finishes handling a
       synchronous transmission request
   * - ``ifl_ack_sem``
     - Both
     - Given by the IFL Reception Thread when it receives the acknowledgement
       of the command being transmitted
   * - ``ifl_response_sem``
     - Both
     - Given by the IFL Reception Thread when it receives the response to the
       command being transmitted

Mutexes
=======

.. list-table::
   :header-rows: 1
   :widths: 25 12 63

   * - Mutex
     - Firmware
     - Description
   * - ``ifl_sync_tx_mutex``
     - Both
     - Serializes synchronous IFL transmission requests, since they share
       ``msg_start_handle_sem``, ``msg_finish_handle_sem`` and the variables
       shared with the IFL Reception Thread
