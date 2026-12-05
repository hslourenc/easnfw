**********
Test Cases
**********

mcuboot Requirements Test Cases
===============================

FUOTA
-----

.. _mcuboot_verif_req001_tc001:

MCUBOOT-REQ-001-TC-001: unsigned image - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Get EASNFW-SENSOR's version
#. Populate EASNFW-SENSOR's secondary slot with an unsigned image with a known
   version that is different than the currently running image's one
#. Request an EASNFW-SENSOR upgrade by marking the image in the secondary slot
   as pending
#. Reset EASNFW-SENSOR
#. Get EASNFW-SENSOR's version

Expected Results
""""""""""""""""

EASNFW-SENSOR's version reported in the last step is the same as the one
reported in the first step.

.. _mcuboot_verif_req001_tc002:

MCUBOOT-REQ-001-TC-002: image signed with the wrong key - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`mcuboot_verif_req001_tc001`, but use an image
signed with the wrong key instead of an unsigned image.

Expected Results
""""""""""""""""

The expected result is the same as in :ref:`mcuboot_verif_req001_tc001`.

.. _mcuboot_verif_req001_tc003:

MCUBOOT-REQ-001-TC-003: image integrity compromised - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`mcuboot_verif_req001_tc001`, but use an image
signed with the correct key and with an incorrect magic number instead of an
unsigned image.

Expected Results
""""""""""""""""

The expected result is the same as in :ref:`mcuboot_verif_req001_tc001`.

.. _mcuboot_verif_req001_tc004:

MCUBOOT-REQ-001-TC-004: valid image - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`mcuboot_verif_req001_tc001`, but use a valid
image (integrity and security uncompromised) instead of an unsigned image.

Expected Results
""""""""""""""""

EASNFW-SENSOR's version reported in the last step is different than the one
reported in the first step and equal to the version of the image put in the
secondary slot.

.. _mcuboot_verif_req001_tc005:

MCUBOOT-REQ-001-TC-005: unsigned image - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Same as :ref:`mcuboot_verif_req001_tc001` but targeting EASNFW-CLOUD.

.. _mcuboot_verif_req001_tc006:

MCUBOOT-REQ-001-TC-006: image signed with the wrong key - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Same as :ref:`mcuboot_verif_req001_tc002` but targeting EASNFW-CLOUD.

.. _mcuboot_verif_req001_tc007:

MCUBOOT-REQ-001-TC-007: image integrity compromised - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Same as :ref:`mcuboot_verif_req001_tc003` but targeting EASNFW-CLOUD.

.. _mcuboot_verif_req001_tc008:

MCUBOOT-REQ-001-TC-008: valid image - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Same as :ref:`mcuboot_verif_req001_tc004` but targeting EASNFW-CLOUD.

EASNFW-SENSOR Requirement-based Test Cases
==========================================



EASNFW-CLOUD Requirement-based Test Cases
=========================================



