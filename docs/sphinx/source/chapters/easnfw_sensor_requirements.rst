**************************
EASNFW-SENSOR Requirements
**************************

Initialization
==============

EASNFW-SENSOR-REQ-001: Image Validation
---------------------------------------

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After a reset, if there is a pending firmware upgrade request in the image-slot
trailer, mcuboot shall validate the candidate image. If the candidate image
fails validation, mcuboot shall reject the candidate image and boot
EASNFW-SENSOR from the existing primary-slot image. If the candidate image
passes validation, mcuboot shall boot EASNFW-SENSOR from the candidate image.

See `mcuboot docs`_ for more information on how mcuboot works.

.. _mcuboot docs: https://docs.mcuboot.com/design.html

Verification
^^^^^^^^^^^^

* :ref:`easnfw_sensor_req_001_test_cases`

EASNFW-SENSOR-REQ-002: IFL Initialization
-----------------------------------------

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

When mcuboot boots EASNFW-SENSOR, :ref:`sensor_req_env_sensor_init`, the
Manager module shall:

#. initialize the IFL module
#. if IFL module initialization failed:

   #. update ``ifl_init_status`` to indicate that IFL module initialization
      failed
   #. set ``enter_diag_state_reas`` to ``IFL_INIT_FAILED`` and enter diagnostic
      state

#. else:

   #. request the IFL module to perform a synchronous IFL transaction with the
      following parameters:

      * ``cmd``: ``IFL_CMD_FW_INFO``
      * ``req_tid``: ID of the main thread
      * ``max_attempts``: ``CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS``
      * ``wait_for_response``: ``true``
      * ``response_timeout``: ``CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT``
      
   #. update the following variables according to the results of the
      transaction returned by the IFL module:
      
      * ``ifl_init_ack_timed_out``: ``cmd_acked``
      * ``ifl_init_cmd_acked``: ``cmd_acked``
      * ``ifl_init_cmd_accepted``: ``cmd_accepted``
      * ``ifl_init_response_timed_out``: ``response_timed_out``
      * ``easnfw_cloud_ver``: EASNFW-CLOUD's version parsed from ``response``
        if ``cmd_accepted == true`` and ``response_timed_out == false``
      * ``nrf9151_resetreas``: nRF9151 reset reason parsed from ``response`` if
        ``cmd_accepted == true`` and ``response_timed_out == false``

   #. if ``ifl_init_cmd_acked == false`` or ``ifl_init_cmd_accepted == false``
      or ``ifl_init_response_timed_out == true``:

      #. update ``ifl_init_status`` to indicate that IFL initialization failed
      #. set ``enter_diag_state_reas`` to ``IFL_INIT_FAILED`` and enter
         diagnostic state

   #. else:

      #. Update the following variables according to the results of the
         transaction returned by the IFL module:

         * ``easnfw_cloud_ver``: EASNFW-CLOUD's version parsed from
           ``response`` if ``cmd_accepted == true`` and ``response_timed_out ==
           false``
         * ``nrf9151_resetreas``: nRF9151 reset reason parsed from
           ``response`` if ``cmd_accepted == true`` and ``response_timed_out ==
           false``

      #. update ``ifl_init_status`` to indicate that IFL initialization
         succeeded


Verification
^^^^^^^^^^^^

Diagnostic
==========

EASNFW-SENSOR-REQ-003: Diagnostic State
---------------------------------------





..
   .. _sensor_req_img_confirm:

   SENSOR-REQ-001: Image Confirmation
   ----------------------------------

   Requirement Statement
   ^^^^^^^^^^^^^^^^^^^^^

   When EASNFW-SENSOR application code starts executing, EASNFW-SENSOR shall mark
   the currently running image as confirmed.

   Verification
   ^^^^^^^^^^^^

   **SENSOR-REQ-001-TC-001: image confirmed**

   Procedure:

   #. **EASNFW-CLI:** Get EASNFW-SENSOR's version.
   #. **EASNFW-CLI:** Populate EASNFW-SENSOR's secondary slot with a valid image
      with a version different than the currently running image's one
   #. **EASNFW-CLI:** Mark the image in the secondary slot as pending
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's version
   #. **EASNFW-CLI:** Resume EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait 5 seconds (enough for EASNFW-SENSOR to confirm the new
      image)
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's version

   Expected results:

   * EASNFW-SENSOR's version reported after the first reset is different than the
   one reported before the first reset and equal to the version of the image put
   in the secondary slot.
   * EASNFW-SENSOR's version reported after the second reset is the same as the
   one reported after the first reset.

   **Commands that need to be exposed by EASNFW-SENSOR:**

   * ``get_easnfwsensor_version``: get EASNFW-SENSOR's version
   * ``populate_secondary_slot <img-fragment>``: populate EASNFW-SENSOR's
   secondary slot with a fragment of the target candidate image
   (``<img-fragment>``), may need additional arguments to coordinate the
   transmission of the full image, offsets etc.
   * ``request_upgrade``: mark image in EASNFW-SENSOR's secondary slot as pending
   * ``reset_easnfwsensor``: reset EASNFW-SENSOR
   * ``resume_easnfwsensor``: resume EASNFW-SENSOR after it is ready to receive
   commands

   **Events that need to be logged by EASNFW-SENSOR:**

   * EASNFW-SENSOR ready to receive commands from EASNFW-CLI

   Comments
   ^^^^^^^^

   This requirement is needed to prevent mcuboot from trying to roll back to an
   older image at the next reset. See `boot_write_img_confirmed()`_.

   .. _boot_write_img_confirmed(): https://docs.zephyrproject.org/latest/doxygen/html/group__mcuboot__api.html#ga95ccc9e1c7460fec16b9ce9ac8ad7a72

   .. _sensor_req_nvs_init:

   SENSOR-REQ-002: NVS Initialization
   ----------------------------------

   Requirement Statement
   ^^^^^^^^^^^^^^^^^^^^^

   After the step specified by :ref:`sensor_req_img_confirm`, EASNFW-SENSOR shall
   initialize NVS, and if NVS initialization suceeds, test if NVS can be read from
   and written to by reading
   :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` and
   then clearing it, and save the results as described in
   :c:struct:`easnfw_nvs_init_results`.

   Verification
   ^^^^^^^^^^^^

   **SENSOR-REQ-002-TC-001: NVS initialized and reset reason cleared**

   Procedure:

   #. **EASNFW-CLI:** Set
      :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` to a known
      reset reason
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's :c:struct:`easnfw_nvs_init_results`

   Expected results:

   * :c:member:`easnfw_nvs_init_results.init_stat`, :c:member:`easnfw_nvs_init_results.rd_stat`,
   and :c:member:`easnfw_nvs_init_results.wr_stat` indicate success.
   * :c:member:`easnfw_nvs_init_results.reset_reas` is equal to the reset reason set in
   the first step.

   **SENSOR-REQ-002-TC-002: NVS initialization failure**

   Procedure:

   #. **EASNFW-CLI:** Configure the test fixture so that NVS initialization fails
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's :c:struct:`easnfw_nvs_init_results`

   Expected results:

   * :c:member:`easnfw_nvs_init_results.init_stat` indicates failure.

   **SENSOR-REQ-002-TC-003: NVS read failure**

   Procedure:

   #. **EASNFW-CLI:** Configure the test fixture so that reading
      :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` fails
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's :c:struct:`easnfw_nvs_init_results`

   Expected results:

   * :c:member:`easnfw_nvs_init_results.init_stat` indicates success.
   * :c:member:`easnfw_nvs_init_results.rd_stat` indicates failure.

   **SENSOR-REQ-002-TC-004: NVS write failure**

   Procedure:

   #. **EASNFW-CLI:** Set
      :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` to a known
      reset reason
   #. **EASNFW-CLI:** Configure the test fixture so that clearing
      :c:enumerator:`easnfwsensor_nvs_entries.NVS_ENTRY__RESET_REAS` fails
   #. **EASNFW-CLI:** Reset EASNFW-SENSOR
   #. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
      EASNFW-CLI
   #. **EASNFW-CLI:** Get EASNFW-SENSOR's :c:struct:`easnfw_nvs_init_results`

   Expected results:

   * :c:member:`easnfw_nvs_init_results.init_stat` indicates success.
   * :c:member:`easnfw_nvs_init_results.rd_stat` indicates success.
   * :c:member:`easnfw_nvs_init_results.wr_stat` indicates failure.
   * :c:member:`easnfw_nvs_init_results.reset_reas` is equal to the reset reason set in
   the first step.

   **Commands that need to be exposed by EASNFW-SENSOR:**

   * ``set_nvs_entry <entry> <value>``: set an NVS entry to a value
   * ``set_nvs_test_failure <operation>``: configure the test fixture to fail the
   specified NVS operation (initialization, read, or write)
   * ``reset_easnfwsensor``: reset EASNFW-SENSOR
   * ``get_nvs_init_results``: get the saved :c:struct:`easnfw_nvs_init_results`

   **Events that need to be logged by EASNFW-SENSOR:**

   * EASNFW-SENSOR ready to receive commands from EASNFW-CLI

   Comments
   ^^^^^^^^

   The test fixture needs to support setting the reset reason, forcing NVS
   initialization, read, and write failures, and retrieving the saved
   :c:struct:`easnfw_nvs_init_results`. The write-failure test also assumes the
   reset-reason entry remains present when clearing it fails.


   .. _sensor_req_mass_storage_init:

   SENSOR-REQ-003: Mass Storage Initialization
   -------------------------------------------

   After the step specified by :ref:`sensor_req_nvs_init`, EASNFW-SENSOR shall
   initialize Mass Storage, test if Mass Storage can be read from and written to,
   and save the results as described in 

   .. _sensor_req_audio_sensor_init:

   SENSOR-REQ-004: Audio Sensor Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by
   :ref:`ensor_req_mass_storage_initialization`, EASNFW-SENSOR shall initialize
   the audio sensor, test if audio samples can be captured using the audio sensor,
   and save the results, and save the results as specified in
   :ref:`aux_audio_sensor_init_status`.

   .. _sensor_req_env_sensor_init:

   SENSOR-REQ-005: Environmental Sensor Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by
   :ref:`sensor_req_audio_sensor_init`, EASNFW-SENSOR shall initialize
   the environmental sensor, test if temperature, humidity, pressure and VOCs
   samples can be captured using the environmental sensor, and save the results as
   specified in :ref:`aux_env_sensor_init_status`.

   .. _sensor_req_ifl_init:

   SENSOR-REQ-006: Inter-Firmware Link Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by :ref:`sensor_req_env_sensor_init`,
   EASNFW-SENSOR shall initialize the Inter-Firmware Link UART port/device, test communication
   with EASNFW-CLOUD by trying to obtain EASNFW-CLOUD's version and the value of
   nRF9151's RESETREAS register through Inter-Firmware Link up to 10 times, and save the results
   as specified in :ref:`aux_ifl_init_status`.

   EASNFW-SENSOR shall wait :math:`t=c` seconds between each attempt, where
   :math:`c` is the attempts count (how many attempts have been made).

   SENSOR-REQ-007: LTE-M Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by :ref:`sensor_req_ifl_init`, if
   communication with EASNFW-CLOUD is successful, EASNFW-SENSOR shall request
   EASNFW-CLOUD to initialize LTE-M and connect to the internet.

   If LTE-M initialization or internet connection fails because of a transient
   issue, EASNFW-SENSOR shall retry the request until it succeeds. (Because the
   issue is transient, the request is expected to succeed at some point.)

   If LTE-M initialization or internet connection fails because of a permanent
   issue, EASNFW-SENSOR shall save relevant information about the failure as
   specified in :ref:`aux_lte_m_init_status` and enter Diagnostic State.

   SENSOR-REQ-008: UTC Time Synchronization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   If LTE-M initialization and internet connection succeeds, EASNFW-SENSOR shall
   request EASNFW-CLOUD to obtain UTC time.

   If UTC time obtaining fails because of a transient issue, EASNFW-SENSOR shall
   retry the request until it succeeds. (Because the issue is transient, the
   request is expected to succeed at some point.)

   If UTC time obtaining fails because of a permanent issue, EASNFW-SENSOR shall
   save this result.

   SENSOR-REQ-009: Power-On Log Payload Queueing
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   If LTE-M initialization and internet connection succeeds, EASNFW-SENSOR shall
   request EASNFW-CLOUD to queue the transmission of the
   :ref:`payload_power_on_log` to the cloud platform.

   SENSOR-REQ-010: Initialization Error Handling
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   only reset after power-on log payload was transmitted, bounded wait

   SENSOR-REQ-009: Pending Ecoacoustic Record Payloads Queueing
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   only dependent on LTE-M connection initialization
   and Inter-Firmware Link initialization and mass storage initialization
   queue only!
   need to think about

   Operational Mode
   ----------------



   EASNFW-CLOUD Requirements
   =========================

   Inter-Firmware Link Requirements
   ======================================

.. TBD