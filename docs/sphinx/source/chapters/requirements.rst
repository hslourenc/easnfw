************
Requirements
************

Assumptions
===========



Scope
=====



Common EASNFW-SENSOR and EASNFW-CLOUD Requirements
==================================================

mcuboot Requirements
====================

mcuboot is included in both EASNFW-SENSOR and EASNFW-CLOUD, and its
requirements are common to both its instances.

See `mcuboot docs`_ for more information on how mcuboot works.

.. _mcuboot docs: https://docs.mcuboot.com/design.html

FUOTA Requirements
------------------

MCUBOOT-REQ-001
^^^^^^^^^^^^^^^

Requirement Statement
"""""""""""""""""""""

After a reset, if there is a pending firmware upgrade request in the image-slot
trailer, mcuboot shall validate the candidate image. If the candidate image
fails validation, mcuboot shall reject the candidate image and boot the
existing primary-slot image.

Verification
""""""""""""

**MCUBOOT-REQ-001-TC-001: unsigned image**

Procedure:

#. **EASNFW-CLI:** Get EASNFW-SENSOR's version
#. **EASNFW-CLI:** Populate EASNFW-SENSOR's secondary slot with an unsigned
   image with a version different than the currently running image's one
#. **EASNFW-CLI:** Mark the image in the secondary slot as pending
#. **EASNFW-CLI:** Reset EASNFW-SENSOR
#. **EASNFW-CLI:** Wait until EASNFW-SENSOR is ready to receive commands from
   EASNFW-CLI
#. **EASNFW-CLI:** Get EASNFW-SENSOR's version

Expected results:

* EASNFW-SENSOR's version reported in the last step is the same as the one
  reported in the first step.

Comments:

* The expectation for the implementation of this test case is that
  EASNFW-SENSOR's HIL image will have a known version, such that EASNFW-CLI
  does not need to dynamically modify the target candidate image's version, and
  will instead use static pre-created images whose versions are also known.

**MCUBOOT-REQ-001-TC-002: image signed with the wrong key**

Procedure and expected results are the same as in MCUBOOT-REQ-001-TC-001 but
the image used for the FUOTA is signed with the wrong key rather than unsigned.

**MCUBOOT-REQ-001-TC-003: image integrity compromised**

Procedure and expected results are the same as in MCUBOOT-REQ-001-TC-001 but
the image used for the FUOTA is signed with the correct key and has an
incorrect magic number.

**MCUBOOT-REQ-001-TC-003: valid image**

Procedure is the same as in MCUBOOT-REQ-001-TC-001 but the image used for the
FUOTA is a valid image (integrity and security uncompromised) and expected
result is that EASNFW-SENSOR's version reported in the last step is different
than the version reported in the first step and equal to the version of the
image put in the secondary slot.

**Commands that need to be exposed by EASNFW-SENSOR:**

* ``get_easnfwsensor_version``: get EASNFW-SENSOR's version
* ``populate_secondary_slot <img-fragment>``: populate EASNFW-SENSOR's
  secondary slot with a fragment of the target candidate image
  (``<img-fragment>``), may need additional arguments to coordinate the
  transmission of the full image, offsets etc.
* ``request_upgrade``: mark image in EASNFW-SENSOR's secondary slot as pending
* ``reset_easnfwsensor``: reset EASNFW-SENSOR

**Events that need to be logged by EASNFW-SENSOR:**

* EASNFW-SENSOR ready to receive commmands from EASNFW-CLI

Comments
""""""""

The mcuboot instance of EASNFW-CLOUD is expected to work just the same as the
one of EASNFW-SENSOR, hence only EASNFW-SENSOR's instance takes part in the
verification.

EASNFW-SENSOR Requirements
==========================

Initialization
--------------

.. _sensor_req_fimg_confirm:

SENSOR-REQ-001: Image Confirmation
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Requirement Statement
"""""""""""""""""""""

When EASNFW-SENSOR application code starts executing, EASNFW-SENSOR shall
confirm the currently running image as confirmed.

Verification
""""""""""""

**SENSOR-REQ-001-TC-001: image unconfirmed**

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

Comments
""""""""

This requirement is needed to prevent mcuboot from trying to roll back to an
older image at the next reset. See `boot_write_img_confirmed()`_.

.. _boot_write_img_confirmed(): https://docs.zephyrproject.org/latest/doxygen/html/group__mcuboot__api.html#ga95ccc9e1c7460fec16b9ce9ac8ad7a72

.. _sensor_req_nvs_init:

SENSOR-REQ-002: NVS Initialization
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Requirement Statement
"""""""""""""""""""""

After the step specified by :ref:`sensor_req_fimg_confirm`, EASNFW-SENSOR shall
initialize NVS, and if NVS initialization suceeds, test if NVS can be read from
and written to by reading :c:enumerator:`EASNFWSENSOR__NVS_ENTRY__RESET_REAS` and
then clearing it, and save the results as described in
:ref:`src_doc_nvs_init_results`.

.. _sensor_req_mass_storage_init:

SENSOR-REQ-003: Mass Storage Initialization
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

After the step specified by :ref:`sensor_req_nvs_init`, EASNFW-SENSOR shall
initialize Mass Storage, test if Mass Storage can be read from and written to,
and save the results as described in 

..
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

   SENSOR-REQ-006: Inter-Firmware Link (IFL) Initialization
   ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

   After the initialization step specified by :ref:`sensor_req_env_sensor_init`,
   EASNFW-SENSOR shall initialize the IFL UART port/device, test communication
   with EASNFW-CLOUD by trying to obtain EASNFW-CLOUD's version and the value of
   nRF9151's RESETREAS register through IFL up to 10 times, and save the results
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

   If LTE-M initialization and internet connection succeeds, EASNFW-SESNSOR shall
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
   and IFL initialization and mass storage initialization
   queue only!
   need to think about

   Operational Mode
   ----------------



   EASNFW-CLOUD Requirements
   =========================

   Inter-Firmware Link (IFL) Requirements
   ======================================

.. TBD