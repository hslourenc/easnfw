**********
Test Cases
**********

EASNFW-COMMON Requirement-based Test Cases
==========================================

Each requirement's test cases are grouped under its own section. Test cases of
a common requirement that target different firmware images are separate test
cases, identified by the firmware image in their titles.

.. _easnfw_common_req_001_test_cases:

EASNFW-COMMON-REQ-001 Test Cases
--------------------------------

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

Each EASNFW-SENSOR case prepares its candidate automatically unless case-specific
preparation is skipped. See :ref:`easnfw_cli_usage` for the common stages and
options. The candidate build uses a separate copy of the application source
with the version above and the signing key from the retained common build.
Zephyr reads the application version from the source's ``VERSION`` file.
The slot size and flash alignment used for preparation are specific to the
current nRF5340 Audio DK layout. The SDK's default signing key is for
development only.

.. _easnfw_common_req_001_tc_001:

EASNFW-COMMON-REQ-001-TC-001: unsigned image - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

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

.. _easnfw_common_req_001_tc_001_tb_prep:

Test Bench Preparation
""""""""""""""""""""""

Build an unsigned candidate image and save it to
``tools/easnfwcli/build/candidates/easnfw-common-req-001-tc-001.bin``. Use the
candidate build's ``app/zephyr/zephyr.bin`` as input to MCUboot imgtool to
produce the unsigned MCUboot-formatted image.

.. _easnfw_common_req_001_tc_002:

EASNFW-COMMON-REQ-001-TC-002: image signed with the wrong key - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`easnfw_common_req_001_tc_001`, but use an image
signed with the wrong key instead of an unsigned image.

Expected Results
""""""""""""""""

The expected result is the same as in :ref:`easnfw_common_req_001_tc_001`.

Test Bench Preparation
""""""""""""""""""""""

Build a candidate image, sign the candidate build's
``app/zephyr/zephyr.bin`` with a temporary wrong key using MCUboot imgtool, and
save it to ``tools/easnfwcli/build/candidates/easnfw-common-req-001-tc-002.bin``.

.. _easnfw_common_req_001_tc_003:

EASNFW-COMMON-REQ-001-TC-003: image integrity compromised - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`easnfw_common_req_001_tc_001`, but use an image
signed with the correct key and with an incorrect magic number instead of an
unsigned image.

Expected Results
""""""""""""""""

The expected result is the same as in :ref:`easnfw_common_req_001_tc_001`.

Test Bench Preparation
""""""""""""""""""""""

Build a signed candidate image, corrupt the magic number in the candidate
build's ``app/zephyr/zephyr.signed.bin``, and save it to
``tools/easnfwcli/build/candidates/easnfw-common-req-001-tc-003.bin``.

.. _easnfw_common_req_001_tc_004:

EASNFW-COMMON-REQ-001-TC-004: valid image - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure in :ref:`easnfw_common_req_001_tc_001`, but use a valid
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
``tools/easnfwcli/build/candidates/easnfw-common-req-001-tc-004.bin``. This case
installs and confirms the candidate, relying on the common post-execution stage
to restore the official verification image.

.. _easnfw_common_req_001_tc_005:

EASNFW-COMMON-REQ-001-TC-005: unsigned image - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Counterpart of :ref:`easnfw_common_req_001_tc_001` for EASNFW-CLOUD.

.. TODO

.. _easnfw_common_req_001_tc_006:

EASNFW-COMMON-REQ-001-TC-006: image signed with the wrong key - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Counterpart of :ref:`easnfw_common_req_001_tc_002` for EASNFW-CLOUD.

.. TODO

.. _easnfw_common_req_001_tc_007:

EASNFW-COMMON-REQ-001-TC-007: image integrity compromised - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Counterpart of :ref:`easnfw_common_req_001_tc_003` for EASNFW-CLOUD.

.. TODO

.. _easnfw_common_req_001_tc_008:

EASNFW-COMMON-REQ-001-TC-008: valid image - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Counterpart of :ref:`easnfw_common_req_001_tc_004` for EASNFW-CLOUD.

.. TODO


EASNFW-SENSOR Requirement-based Test Cases
==========================================



EASNFW-CLOUD Requirement-based Test Cases
=========================================



