*******
Objects
*******

Auxiliary
=========

.. _aux_nvs_init_results:

NVS Initialization Results
--------------------------



.. _aux_mass_storage_init_status:

Mass Storage Initialization Status
----------------------------------

* Mass Storage initialization status;
* if Mass Storage initialization status indicates success:

   * Mass Storage read status (whether Mass Storage could be read from); and
   * Mass Storage write status (whether Mass Storage could be written to).

.. _aux_audio_sensor_init_status:

Audio Sensor Initialization Status
----------------------------------

* Audio Sensor initialization status;
* if Audio Sensor initialization status indicates success:

   * Audio Sensor sample status (whether audio samples could be captured using
     the Audio Sensor);

.. _aux_env_sensor_init_status:

Environmental Sensor Initialization Status
------------------------------------------

* Environmental Sensor initialization status;
* if Environmental Sensor initialization status indicates success:

   * Environmental Sensor sample status (whether samples of the variables
     listed in :ref:`sensor_req_env_sensor_init` could be captured using the
     Environmental Sensor);

.. _aux_ifl_init_status:

Inter-Firmware Link (IFL) Initialization Status
-----------------------------------------------

* IFL UART port/device initialization status;
* if IFL UART port/device initialization status indicates success:

   * EASNFW-CLOUD communication status (whether EASNFW-CLOUD responded to
     EASNFW-SENSOR's command);
   * if EASNFW-CLOUD communication status indicates that EASNFW-SENSOR and
     EASNFW-CLOUD can communicate normally:

      * EASNFW-CLOUD's version; and
      * value of nRF9151's RESETREAS register.

.. _aux_lte_m_init_status:

LTE-M Initialization Status
---------------------------

* LTE-M Modem initialization status; and
* internet connectivity status.

NVS Entries
===========

.. _nvs_entry_reset_reason:

Reset Reason NVS Entry
----------------------

.. todo: reference requirement where reset reason is updated

When EASNFW-SENSOR deliberately decides to reset itself, EASNFW-SENSOR updates
this NVS entry with the reason for the reset (:ref:``). EASNFW-SENSOR reads and
then clears this NVS entry during initialization
(:ref:`sensor_req_nvs_init`). If this NVS entry is clear at the time
EASNFW-SENSOR reads it, it means that the last reset was not triggered by
EASNFW-SENSOR's application logic (unexpected reset), and was likely due to
hard fault.

Payloads
========

.. _payload_power_on_log:

Power-On Log Payload
--------------------

* the version of EASNFW-SENSOR and EASNFW-CLOUD;
* the results of :ref:`sensor_req_nvs_init`;
* the results of ...
* the reset reason from nRF5340's RESETREAS register;
* the reset reason from nRF9151's RESETREAS register;
