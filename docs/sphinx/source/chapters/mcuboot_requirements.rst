********************
mcuboot Requirements
********************

mcuboot is included in both EASNFW-SENSOR and EASNFW-CLOUD, and its
requirements are common to both its instances.

See `mcuboot docs`_ for more information on how mcuboot works.

.. _mcuboot docs: https://docs.mcuboot.com/design.html

FUOTA Requirements
==================

MCUBOOT-REQ-001
---------------

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After a reset, if there is a pending firmware upgrade request in the image-slot
trailer, mcuboot shall validate the candidate image. If the candidate image
fails validation, mcuboot shall reject the candidate image and boot the
existing primary-slot image.

Verification
^^^^^^^^^^^^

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
^^^^^^^^

The mcuboot instance of EASNFW-CLOUD is expected to work just the same as the
one of EASNFW-SENSOR, hence only EASNFW-SENSOR's instance takes part in the
verification.
