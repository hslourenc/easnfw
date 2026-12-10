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

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

The Error Handling Thread shall:

#. **Error Handling Thread Main Loop**: get the next message from the Error
   Handling Queue without a timeout
#. ... (TODO)
