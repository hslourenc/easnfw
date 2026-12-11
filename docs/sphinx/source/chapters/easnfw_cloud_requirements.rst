*************************
EASNFW-CLOUD Requirements
*************************

Requirements that also apply to EASNFW-SENSOR (e.g. image validation,
initialization and the Inter-Firmware Link) are specified in
:doc:`easnfw_common_requirements`.

Variables, constants and structures are described in :doc:`data_dictionary`,
and objects such as threads, queues and semaphores in :doc:`objects`.

Error Handling
==============

.. _easnfw_cloud_req_001:

EASNFW-CLOUD-REQ-001: Error Handling Thread
-------------------------------------------

Context
^^^^^^^

IFL queue-drop errors are reported through the Error Handling Queue; see
:ref:`easnfw_common_req_006` and :ref:`easnfw_common_req_015`.

.. note::

   Future work: define which diagnostic variables the Error Handling module
   stores in NVS for later inspection with nrfutil, including how queue-drop
   errors are handled, when data is persisted, and what happens if error
   reporting or NVS storage is unavailable. Error queue puts do not wait and
   can themselves fail; logging is not available in all builds.

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

The Error Handling Thread shall:

#. **Error Handling Thread Main Loop**: get the next message from the Error
   Handling Queue, waiting indefinitely
#. report the received error through the logging facility at error severity
#. go to **Error Handling Thread Main Loop**
