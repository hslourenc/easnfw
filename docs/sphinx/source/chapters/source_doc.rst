******************************
Source-Generated Documentation
******************************

This chapter includes relevant pieces of documentation generated from the
firmware's public headers by Doxygen and Breathe during each Sphinx build.

Shared Firmware
===============

NVS
---

.. doxygenenum:: nvs_store_entry
   :project: shared

Error Handling
--------------

.. doxygenenum:: diagnostic_component
   :project: shared

.. doxygenstruct:: error_diagnostic
   :members:
   :project: shared

.. doxygenfunction:: diagnostic_store_read
   :project: shared

.. doxygenfunction:: diagnostic_context_query
   :project: shared

Initialization and IFL Status
-----------------------------

.. doxygenenum:: ifl_init_status
   :project: shared

.. doxygenenum:: ifl_tx_request_status
   :project: shared

.. doxygenenum:: cloud_connectivity_state
   :project: shared

.. doxygenenum:: ifl_utc_source
   :project: shared

.. doxygenenum:: init_peer_handshake_status
   :project: shared

EASNFW-SENSOR
=============

Cloud Readiness
---------------

.. doxygenenum:: cloud_readiness_state
   :project: sensor

.. doxygenfunction:: cloud_readiness_get
   :project: sensor

Record Storage
--------------

.. doxygenstruct:: record_metadata
   :members:
   :project: sensor

.. doxygenstruct:: record_writer
   :members:
   :project: sensor

.. doxygenstruct:: record_reader
   :members:
   :project: sensor

.. doxygenfunction:: record_store_begin
   :project: sensor

.. doxygenfunction:: record_store_append
   :project: sensor

.. doxygenfunction:: record_store_finish
   :project: sensor

.. doxygenfunction:: record_store_abort
   :project: sensor

.. doxygenfunction:: record_store_validate
   :project: sensor

.. doxygenfunction:: record_store_reader_open
   :project: sensor

.. doxygenfunction:: record_store_read
   :project: sensor

.. doxygenfunction:: record_store_reader_close
   :project: sensor

.. doxygenfunction:: record_store_scan
   :project: sensor

.. doxygenfunction:: record_store_cleanup_invalid
   :project: sensor

