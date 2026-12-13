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

Each case prepares its candidate automatically unless case-specific
preparation is skipped. See :ref:`easnfw_cli_usage` for the common stages and
options. The candidate build uses a separate copy of the application and shared
firmware sources with the version above and the signing key from the retained
common build.
Zephyr reads the application version from the source's ``VERSION`` file.
The slot sizes and flash alignment used for preparation are specific to the
current nRF5340 Audio DK and nRF9151 DK layouts. The SDK's default signing key
is for development only.

.. _easnfw_common_req_001_tc_001:

EASNFW-COMMON-REQ-001-TC-001: unsigned image - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Get EASNFW-SENSOR's version using ``print_fw_ver sensor``
#. Populate EASNFW-SENSOR's secondary slot with an unsigned image with a known
   version that is different than the currently running image's one using
   ``fw_img_data sensor DATA OFFSET`` for each image fragment
#. Request an EASNFW-SENSOR upgrade by marking the image in the secondary slot
   as pending using ``fw_upgrade sensor``
#. Reset EASNFW-SENSOR using ``reset sensor``
#. Get EASNFW-SENSOR's version using ``print_fw_ver sensor``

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

Follow the procedure and EASNFW-SENSOR-SHELL commands in
:ref:`easnfw_common_req_001_tc_001`, but use an image signed with the wrong key
instead of an unsigned image.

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

Follow the procedure and EASNFW-SENSOR-SHELL commands in
:ref:`easnfw_common_req_001_tc_001`, but use an image signed with the correct
key and with an incorrect magic number instead of an unsigned image.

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

Follow the procedure and EASNFW-SENSOR-SHELL commands in
:ref:`easnfw_common_req_001_tc_001`, but use a valid image (integrity and
security uncompromised) instead of an unsigned image.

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

Procedure
"""""""""

#. Get EASNFW-CLOUD's version using ``print_fw_ver cloud``
#. Populate EASNFW-CLOUD's secondary slot with an unsigned image with a known
   version different from the currently running image using
   ``fw_img_data cloud DATA OFFSET`` for each image fragment
#. Request an EASNFW-CLOUD upgrade using ``fw_upgrade cloud``
#. Reset EASNFW-CLOUD using ``reset cloud``
#. Get EASNFW-CLOUD's version using ``print_fw_ver cloud``

Expected Results
""""""""""""""""

EASNFW-CLOUD's version reported in the last step is the same as the one
reported in the first step.

Test Bench Preparation
""""""""""""""""""""""

Build an unsigned EASNFW-CLOUD candidate image with the version described
above. See :ref:`cloud_candidate_images`.

.. _easnfw_common_req_001_tc_006:

EASNFW-COMMON-REQ-001-TC-006: image signed with the wrong key - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure and EASNFW-SENSOR-SHELL commands in
:ref:`easnfw_common_req_001_tc_005`, but use an EASNFW-CLOUD image signed with
the wrong key instead of an unsigned image.

Expected Results
""""""""""""""""

The expected result is the same as in :ref:`easnfw_common_req_001_tc_005`.

Test Bench Preparation
""""""""""""""""""""""

Build an EASNFW-CLOUD candidate image with the version described above and
sign it with a temporary wrong key. See :ref:`cloud_candidate_images`.

.. _easnfw_common_req_001_tc_007:

EASNFW-COMMON-REQ-001-TC-007: image integrity compromised - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure and EASNFW-SENSOR-SHELL commands in
:ref:`easnfw_common_req_001_tc_005`, but use an EASNFW-CLOUD image signed with
the correct key and with an incorrect magic number instead of an unsigned
image.

Expected Results
""""""""""""""""

The expected result is the same as in :ref:`easnfw_common_req_001_tc_005`.

Test Bench Preparation
""""""""""""""""""""""

Build a signed EASNFW-CLOUD candidate image with the version described above
and corrupt its magic number. See :ref:`cloud_candidate_images`.

.. _easnfw_common_req_001_tc_008:

EASNFW-COMMON-REQ-001-TC-008: valid image - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

Follow the procedure and EASNFW-SENSOR-SHELL commands in
:ref:`easnfw_common_req_001_tc_005`, but use a valid EASNFW-CLOUD image
instead of an unsigned image.

Expected Results
""""""""""""""""

EASNFW-CLOUD's version reported in the last step differs from the one reported
in the first step and equals the candidate image's version.

Test Bench Preparation
""""""""""""""""""""""

Build a signed EASNFW-CLOUD candidate image with the version described above.
This case installs and confirms the candidate; restore the original verification
image afterward. See :ref:`cloud_candidate_images`.

.. _easnfw_common_req_002_test_cases:

EASNFW-COMMON-REQ-002 Test Cases
--------------------------------

.. _easnfw_common_req_002_tc_001:

EASNFW-COMMON-REQ-002-TC-001: synchronous request - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

The command succeeds and reports the recorded version.

.. _easnfw_common_req_002_tc_002:

EASNFW-COMMON-REQ-002-TC-002: synchronous request - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-CLOUD using ``reset cloud``
#. Run ``ifl_status cloud`` after the peer handshake has had time to complete

Expected Results
""""""""""""""""

The command reports ``request:1`` and ``tx:0``
(:c:enumerator:`IFL_TX_REQ_STATUS_SUCCESS`).

.. _easnfw_common_req_003_test_cases:

EASNFW-COMMON-REQ-003 Test Cases
--------------------------------

.. _easnfw_common_req_003_tc_001:

EASNFW-COMMON-REQ-003-TC-001: asynchronous request - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``, then run ``ifl_peer cloud`` and record its
   receive order
#. Run ``ifl_async_info sensor``
#. Run ``ifl_peer cloud`` after allowing time for transmission
#. Record the version of the EASNFW-SENSOR verification image

Expected Results
""""""""""""""""

``ifl_async_info sensor`` succeeds. The EASNFW-CLOUD peer snapshot is valid,
contains the recorded version and has a greater receive order.

.. _easnfw_common_req_003_tc_002:

EASNFW-COMMON-REQ-003-TC-002: asynchronous request - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``, then run ``ifl_peer sensor`` and record its
   receive order
#. Run ``ifl_async_info cloud``
#. Run ``ifl_peer sensor`` after allowing time for transmission
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

``ifl_async_info cloud`` succeeds. The EASNFW-SENSOR peer snapshot is valid,
contains the recorded version and has a greater receive order.

.. _easnfw_common_req_004_test_cases:

EASNFW-COMMON-REQ-004 Test Cases
--------------------------------

.. _easnfw_common_req_004_tc_001:

EASNFW-COMMON-REQ-004-TC-001: command transmission - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-SENSOR using ``reset sensor``
#. Run ``ifl_status sensor`` after the peer handshake has had time to complete

Expected Results
""""""""""""""""

The status reports ``ack_timeout:0``, ``acked:1``, ``accepted:1`` and
``response_timeout:0``.

.. _easnfw_common_req_004_tc_002:

EASNFW-COMMON-REQ-004-TC-002: command transmission - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-CLOUD using ``reset cloud``
#. Run ``ifl_status cloud`` after the peer handshake has had time to complete

Expected Results
""""""""""""""""

The status reports ``ack_timeout:0``, ``acked:1``, ``accepted:1`` and
``response_timeout:0``.

.. _easnfw_common_req_005_test_cases:

EASNFW-COMMON-REQ-005 Test Cases
--------------------------------

.. _easnfw_common_req_005_tc_001:

EASNFW-COMMON-REQ-005-TC-001: received command - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``, then run ``ifl_peer sensor`` and record its
   receive order
#. Reset EASNFW-CLOUD using ``reset cloud``
#. Run ``ifl_status cloud`` and ``ifl_peer sensor`` after the peer handshake
   has had time to complete
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

EASNFW-CLOUD reports ``acked:1``, ``accepted:1`` and ``response_timeout:0``.
The EASNFW-SENSOR peer snapshot is valid, its receive order increases and its
version matches the recorded version.

.. _easnfw_common_req_005_tc_002:

EASNFW-COMMON-REQ-005-TC-002: received command - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``, then run ``ifl_peer cloud`` and record its
   receive order
#. Run ``print_fw_ver cloud`` and then ``ifl_peer cloud``
#. Record the versions of the EASNFW-SENSOR and EASNFW-CLOUD verification images

Expected Results
""""""""""""""""

``print_fw_ver cloud`` succeeds and reports the recorded EASNFW-CLOUD version.
The EASNFW-CLOUD peer snapshot is valid, its receive order increases and its
version matches the recorded EASNFW-SENSOR version.

.. _easnfw_common_req_006_test_cases:

EASNFW-COMMON-REQ-006 Test Cases
--------------------------------

.. _easnfw_common_req_006_tc_001:

EASNFW-COMMON-REQ-006-TC-001: receive data - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

The command succeeds and reports the recorded version.

.. _easnfw_common_req_006_tc_002:

EASNFW-COMMON-REQ-006-TC-002: receive data - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud`` and then ``ifl_peer cloud``
#. Record the version of the EASNFW-SENSOR verification image

Expected Results
""""""""""""""""

Both commands succeed and the EASNFW-CLOUD peer snapshot is valid and contains
the recorded version.

.. _easnfw_common_req_007_test_cases:

EASNFW-COMMON-REQ-007 Test Cases
--------------------------------

.. _easnfw_common_req_007_tc_001:

EASNFW-COMMON-REQ-007-TC-001: receive buffer request - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_buffers sensor`` and record ``given``
#. Run ``print_fw_ver cloud`` 32 times
#. Run ``ifl_uart_buffers sensor`` again

Expected Results
""""""""""""""""

The firmware-information commands succeed and ``given`` has changed.

.. _easnfw_common_req_007_tc_002:

EASNFW-COMMON-REQ-007-TC-002: receive buffer request - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_buffers cloud`` and record ``given``
#. Run ``print_fw_ver cloud`` 32 times
#. Run ``ifl_uart_buffers cloud`` again

Expected Results
""""""""""""""""

The firmware-information commands succeed and ``given`` has changed.

.. _easnfw_common_req_008_test_cases:

EASNFW-COMMON-REQ-008 Test Cases
--------------------------------

.. _easnfw_common_req_008_tc_001:

EASNFW-COMMON-REQ-008-TC-001: receive buffer release - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_buffers sensor`` and record ``released`` and ``reused``
#. Run ``print_fw_ver cloud`` 32 times
#. Run ``ifl_uart_buffers sensor`` again

Expected Results
""""""""""""""""

The firmware-information commands succeed and both counters have changed.

.. _easnfw_common_req_008_tc_002:

EASNFW-COMMON-REQ-008-TC-002: receive buffer release - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_buffers cloud`` and record ``released`` and ``reused``
#. Run ``print_fw_ver cloud`` 32 times
#. Run ``ifl_uart_buffers cloud`` again

Expected Results
""""""""""""""""

The firmware-information commands succeed and both counters have changed.

.. _easnfw_common_req_009_test_cases:

EASNFW-COMMON-REQ-009 Test Cases
--------------------------------

.. _easnfw_common_req_009_tc_001:

EASNFW-COMMON-REQ-009-TC-001: receive stopped - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_event sensor stopped``

Expected Results
""""""""""""""""

The command succeeds, reporting that the simulated event increased the loss
count and queued the UART error.

.. _easnfw_common_req_009_tc_002:

EASNFW-COMMON-REQ-009-TC-002: receive stopped - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_event cloud stopped``

Expected Results
""""""""""""""""

The command succeeds, reporting that the simulated event increased the loss
count and queued the UART error.

.. _easnfw_common_req_010_test_cases:

EASNFW-COMMON-REQ-010 Test Cases
--------------------------------

.. _easnfw_common_req_010_tc_001:

EASNFW-COMMON-REQ-010-TC-001: receive disabled - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_event sensor disabled``

Expected Results
""""""""""""""""

The command succeeds, reporting that the driver event increased the loss count
and reception was enabled again.

.. _easnfw_common_req_010_tc_002:

EASNFW-COMMON-REQ-010-TC-002: receive disabled - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_event cloud disabled``

Expected Results
""""""""""""""""

The command succeeds, reporting that the driver event increased the loss count
and reception was enabled again.

.. _easnfw_common_req_015_test_cases:

EASNFW-COMMON-REQ-015 Test Cases
--------------------------------

.. _easnfw_common_req_015_tc_001:

EASNFW-COMMON-REQ-015-TC-001: parse response - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``, then run ``ifl_peer sensor`` and record its
   receive order
#. Run ``print_fw_ver cloud`` and then ``ifl_peer sensor``
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

``print_fw_ver cloud`` reports the recorded version. The EASNFW-SENSOR peer
snapshot is valid, contains the recorded version and has a greater receive
order than the one recorded before the transmission.

.. _easnfw_common_req_015_tc_002:

EASNFW-COMMON-REQ-015-TC-002: parse command - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``, then run ``ifl_peer cloud`` and record its
   receive order
#. Run ``print_fw_ver cloud`` and then ``ifl_peer cloud``
#. Record the version of the EASNFW-SENSOR verification image

Expected Results
""""""""""""""""

The EASNFW-CLOUD peer snapshot is valid, contains the recorded version and has
a greater receive order than the one recorded before the transmission.

.. _easnfw_common_req_016_test_cases:

EASNFW-COMMON-REQ-016 Test Cases
--------------------------------

.. _easnfw_common_req_016_tc_001:

EASNFW-COMMON-REQ-016-TC-001: transmit frame - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

The command succeeds and reports the recorded version.

.. _easnfw_common_req_016_tc_002:

EASNFW-COMMON-REQ-016-TC-002: transmit frame - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

The command succeeds and reports the recorded version.

.. _easnfw_common_req_017_test_cases:

EASNFW-COMMON-REQ-017 Test Cases
--------------------------------

.. _easnfw_common_req_017_tc_001:

EASNFW-COMMON-REQ-017-TC-001: completed transmission - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

The command succeeds and reports the recorded version.

.. _easnfw_common_req_017_tc_002:

EASNFW-COMMON-REQ-017-TC-002: completed transmission - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

The command succeeds and reports the recorded version.

.. _easnfw_common_req_018_test_cases:

EASNFW-COMMON-REQ-018 Test Cases
--------------------------------

.. _easnfw_common_req_018_tc_001:

EASNFW-COMMON-REQ-018-TC-001: aborted transmission - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_status sensor`` until the peer handshake has finished
#. Run ``ifl_uart_event sensor aborted``

Expected Results
""""""""""""""""

The command succeeds, reporting that the simulated event was recorded and the
transmission event semaphore was given.

.. _easnfw_common_req_018_tc_002:

EASNFW-COMMON-REQ-018-TC-002: aborted transmission - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``ifl_uart_event cloud aborted``

Expected Results
""""""""""""""""

The command succeeds, reporting that the simulated event was recorded and the
transmission event semaphore was given.

.. _easnfw_common_req_011_test_cases:

EASNFW-COMMON-REQ-011 Test Cases
--------------------------------

.. _easnfw_common_req_011_tc_001:

EASNFW-COMMON-REQ-011-TC-001: error handling initialized - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-SENSOR using ``reset sensor``
#. Get the initialization status using ``error_handling_status sensor``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_common_req_011_tc_002:

EASNFW-COMMON-REQ-011-TC-002: error handling initialized - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-CLOUD using ``reset cloud``
#. Get the initialization status using ``error_handling_status cloud``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_common_req_012_test_cases:

EASNFW-COMMON-REQ-012 Test Cases
--------------------------------

.. _easnfw_common_req_012_tc_001:

EASNFW-COMMON-REQ-012-TC-001: successful initialization - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-SENSOR using ``reset sensor``
#. Run ``ifl_status sensor``

Expected Results
""""""""""""""""

The command reports ``init:1`` (:c:enumerator:`IFL_INIT_STATUS_SUCCESS`).

.. _easnfw_common_req_012_tc_002:

EASNFW-COMMON-REQ-012-TC-002: successful initialization - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-CLOUD using ``reset cloud``
#. Run ``ifl_status cloud`` after the peer handshake has had time to complete

Expected Results
""""""""""""""""

The command reports ``init:1`` (:c:enumerator:`IFL_INIT_STATUS_SUCCESS`).

.. _easnfw_common_req_013_test_cases:

EASNFW-COMMON-REQ-013 Test Cases
--------------------------------

.. _easnfw_common_req_013_tc_001:

EASNFW-COMMON-REQ-013-TC-001: peer handshake - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-SENSOR using ``reset sensor``
#. Run ``ifl_status sensor`` after the peer handshake has had time to complete
#. Run ``ifl_peer sensor``
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

The status reports ``handshake:1`` (:c:enumerator:`PEER_HANDSHAKE_STATUS_SUCCESS`),
``request:1``, ``tx:0`` (:c:enumerator:`IFL_TX_REQ_STATUS_SUCCESS`),
``ack_timeout:0``, ``acked:1``, ``accepted:1`` and ``response_timeout:0``.
The peer snapshot is valid, contains the recorded EASNFW-CLOUD version and
includes a reset-cause field.

.. _easnfw_common_req_013_tc_002:

EASNFW-COMMON-REQ-013-TC-002: peer handshake - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Reset EASNFW-CLOUD using ``reset cloud``
#. Run ``ifl_status cloud`` after the peer handshake has had time to complete
#. Run ``ifl_peer cloud``
#. Record the version of the EASNFW-SENSOR verification image

Expected Results
""""""""""""""""

The status reports ``handshake:1`` (:c:enumerator:`PEER_HANDSHAKE_STATUS_SUCCESS`),
``request:1``, ``tx:0`` (:c:enumerator:`IFL_TX_REQ_STATUS_SUCCESS`),
``ack_timeout:0``, ``acked:1``, ``accepted:1`` and ``response_timeout:0``.
The peer snapshot is valid, contains the recorded EASNFW-SENSOR version and
includes a reset-cause field.

.. _easnfw_common_req_014_test_cases:

EASNFW-COMMON-REQ-014 Test Cases
--------------------------------

.. _easnfw_common_req_014_tc_001:

EASNFW-COMMON-REQ-014-TC-001: firmware information handling - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``, then run ``ifl_peer sensor`` and record its
   receive order
#. Reset EASNFW-CLOUD using its reset button or a debug-probe pin reset
#. Run ``ifl_peer sensor`` after EASNFW-CLOUD's peer handshake
#. Record the version of the EASNFW-CLOUD verification image

Expected Results
""""""""""""""""

The peer snapshot is valid, its receive order increases, its version matches
the recorded version, and bit 0 of its reset cause is set.

.. _easnfw_common_req_014_tc_002:

EASNFW-COMMON-REQ-014-TC-002: firmware information handling - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``print_fw_ver cloud``
#. Run ``ifl_peer cloud``
#. Record the version of the EASNFW-CLOUD verification image
#. Record the version of the EASNFW-SENSOR verification image

Expected Results
""""""""""""""""

``print_fw_ver cloud`` reports the recorded version. The peer snapshot is valid,
contains the recorded EASNFW-SENSOR version and includes a reset-cause field.

.. _easnfw_common_req_019_test_cases:

EASNFW-COMMON-REQ-019 Test Cases
--------------------------------

.. _easnfw_common_req_019_tc_001:

EASNFW-COMMON-REQ-019-TC-001: verification handler - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``error_handling_status sensor``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_common_req_019_tc_002:

EASNFW-COMMON-REQ-019-TC-002: verification handler - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Procedure
"""""""""

#. Run ``error_handling_status cloud``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

EASNFW-SENSOR Requirement-based Test Cases
==========================================



EASNFW-CLOUD Requirement-based Test Cases
=========================================



