**********
Test Cases
**********

mcuboot Test Cases for FUOTA Requirements
=========================================

.. _mcuboot_verif_req001:

MCUBOOT-REQ-001 Test Cases
--------------------------

The expectation for the implementation of these test cases is that the images
used as candidate images for firmware upgrade will be pre-created images with
known versions to allow EASNFW-CLI to compare expected versus actual versions
and determine the results of the test cases. With that purpose, those images
are created with the following values for the different version information
fields of the application-root ``VERSION`` file:

.. code-block::

   VERSION_MAJOR = 1
   VERSION_MINOR = 2
   PATCHLEVEL = 3
   VERSION_TWEAK = 4
   EXTRAVERSION = mcubootreq001

This should yield an ``APP_VERSION_STRING`` value of ``1.2.3-mcubootreq001``.

See `Application version management`_ for more information on application
versioning.

.. _Application version management: https://docs.zephyrproject.org/4.4.2/build/version/index.html

Each SENSOR case prepares its candidate automatically unless case-specific
preparation is skipped. See :ref:`easnfw_cli_usage` for the common stages and
options. The candidate build uses a separate copy of the application source
with the version above and the signing key from the retained common build.
Zephyr reads the application version from the source's ``VERSION`` file.
The slot size and flash alignment used for preparation are specific to the
current nRF5340 Audio DK layout. The SDK's default signing key is for
development only.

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

.. _mcuboot_verif_req001_tc001_tb_prep:

Test Bench Preparation
""""""""""""""""""""""

Build an unsigned candidate image and save it to
``tools/easnfwcli/build/candidates/mcuboot-req-001-tc001.bin``. Use the
candidate build's ``app/zephyr/zephyr.bin`` as input to MCUboot imgtool to
produce the unsigned MCUboot-formatted image.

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

Test Bench Preparation
""""""""""""""""""""""

Build a candidate image, sign the candidate build's
``app/zephyr/zephyr.bin`` with a temporary wrong key using MCUboot imgtool, and
save it to ``tools/easnfwcli/build/candidates/mcuboot-req-001-tc002.bin``.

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

Test Bench Preparation
""""""""""""""""""""""

Build a signed candidate image, corrupt the magic number in the candidate
build's ``app/zephyr/zephyr.signed.bin``, and save it to
``tools/easnfwcli/build/candidates/mcuboot-req-001-tc003.bin``.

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

Test Bench Preparation
""""""""""""""""""""""

Build a signed candidate image and save the candidate build's
``app/zephyr/zephyr.signed.bin`` to
``tools/easnfwcli/build/candidates/mcuboot-req-001-tc004.bin``. This case
installs and confirms the candidate, relying on the common post-execution stage
to restore the official verification image.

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



