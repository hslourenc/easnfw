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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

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

:Test Case Type: Board

Procedure
"""""""""

#. Run ``error_handling_status sensor``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_common_req_019_tc_002:

EASNFW-COMMON-REQ-019-TC-002: verification handler - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``error_handling_status cloud``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_common_req_020_test_cases:

EASNFW-COMMON-REQ-020 Test Cases
--------------------------------

The native initialization tests also exercise initialization ordering and the
NVS mount-failure path using simulated flash.

.. _easnfw_common_req_020_tc_001:

EASNFW-COMMON-REQ-020-TC-001: NVS initialization - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Reset EASNFW-SENSOR using ``reset sensor``
#. Run ``nvs_status sensor``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_common_req_020_tc_002:

EASNFW-COMMON-REQ-020-TC-002: NVS initialization - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Reset EASNFW-CLOUD using ``reset cloud``
#. Run ``nvs_status cloud``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_common_req_023_test_cases:

EASNFW-COMMON-REQ-023 Test Cases
--------------------------------

.. _easnfw_common_req_023_tc_001:

EASNFW-COMMON-REQ-023-TC-001: secondary image slot protection
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Native

Procedure
"""""""""

Run the native initialization suite's
``fw_upgrade.test_pending_and_unconfirmed_images_preserve_secondary_slot`` test,
implemented in ``fw/shared/initialization/tests/src/fw_upgrade.c``. The test:

#. Writes an image to the simulated secondary slot as one client and attempts
   writes, an upgrade request and cancellation as a conflicting client.
#. Requests an upgrade, then attempts further writes, requests and cancellation.
#. Exercises writes and requests with an unconfirmed primary image and with
   revert, permanent and failed swap states, then reads the secondary slot.
#. Cancels the original client's upload after clearing the swap state, reads the
   slot, then repeats the client-conflict check with the other client as owner.

Expected Results
""""""""""""""""

The test passes: conflicting clients, unconfirmed images, pending swaps and
unknown swap state reject the exercised operations without changing the saved
secondary-slot contents. Cancellation fails during a pending swap.

.. _easnfw_common_req_021_test_cases:

EASNFW-COMMON-REQ-021 Test Cases
--------------------------------

The reset-history cases exercise calculations in RAM without triggering a
reset. The fatal injection cases use an isolated verification NVS entry.

.. _easnfw_common_req_021_tc_001:

EASNFW-COMMON-REQ-021-TC-001: reset history - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``reset_policy_test sensor``.

Expected Results
""""""""""""""""

The command succeeds and reports ``verified`` for the first five resets,
the equality and greater-than boundaries, and a corrupted history.

.. _easnfw_common_req_021_tc_002:

EASNFW-COMMON-REQ-021-TC-002: reset history - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``reset_policy_test cloud``.

Expected Results
""""""""""""""""

The command succeeds and reports ``verified`` for the first five resets,
the equality and greater-than boundaries, and a corrupted history.

.. _easnfw_common_req_021_tc_003:

EASNFW-COMMON-REQ-021-TC-003: diagnostic context - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the microphone, environmental sensor and SD card available:

Procedure
"""""""""

#. Run ``diagnostic_context sensor``.

Expected Results
""""""""""""""""

The command reports component ``1``, ready mass storage and sensors, a valid
initial cloud-readiness state, and acquisition not stopped.

.. _easnfw_common_req_021_tc_004:

EASNFW-COMMON-REQ-021-TC-004: fatal diagnostic - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Wait for EASNFW-SENSOR mass storage, sensors and EASNFW-CLOUD readiness.
#. Run ``fatal_test sensor inject`` and poll ``fatal_test sensor status``.
#. Run ``acquisition_status`` and poll ``fatal_delivery_status``.
#. Reset EASNFW-SENSOR and run ``fatal_test sensor clear``.

Expected Results
""""""""""""""""

The injected error is latched and stored with component ``1`` and acquisition
stopped. Acquisition reports stopped and the simulated debug delivery
acknowledges the event with peer context and no persistence or peer error.
The isolated diagnostic entry is cleared.

.. _easnfw_common_req_021_tc_005:

EASNFW-COMMON-REQ-021-TC-005: fatal diagnostic - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Wait for EASNFW-SENSOR mass storage, sensors and EASNFW-CLOUD readiness.
#. Run ``fatal_test cloud inject`` and poll ``fatal_test cloud status``.
#. Run ``acquisition_status`` and poll ``fatal_delivery_status``.
#. Reset EASNFW-CLOUD, run ``fatal_test cloud clear``, and reset EASNFW-SENSOR.

Expected Results
""""""""""""""""

The injected error is latched and stored with component ``2``.
EASNFW-SENSOR acquisition reports stopped and the simulated debug delivery
acknowledges the event with peer context and no persistence or peer error.
The isolated diagnostic entry is cleared.

.. _easnfw_common_req_021_tc_006:

EASNFW-COMMON-REQ-021-TC-006: recovery reset - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Check ``fatal_reset_test sensor status``.
#. Run ``fatal_reset_test sensor inject`` and wait for EASNFW-SENSOR to reboot.
#. Check ``fatal_reset_test sensor status`` and run ``fatal_reset_test sensor clear``.

Expected Results
""""""""""""""""

The initial test history is empty. The boot token changes after injection and
the isolated history contains one reset with error ``18``. Cleanup succeeds.

.. _easnfw_common_req_021_tc_007:

EASNFW-COMMON-REQ-021-TC-007: recovery reset - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Check ``fatal_reset_test cloud status``.
#. Run ``fatal_reset_test cloud inject`` and poll ``fatal_reset_test cloud status``.
#. Run ``fatal_reset_test cloud clear`` and reset EASNFW-SENSOR.

Expected Results
""""""""""""""""

The initial test history is empty. The boot token changes after injection and
the isolated history contains one reset with error ``18``. Cleanup succeeds.

.. _easnfw_common_req_022_test_cases:

EASNFW-COMMON-REQ-022 Test Cases
--------------------------------

These cases read live context; they do not write NVS or inject a fatal error.

.. _easnfw_common_req_022_tc_001:

EASNFW-COMMON-REQ-022-TC-001: diagnostic context - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``diagnostic_context cloud``.

Expected Results
""""""""""""""""

The command reports component ``2``, a valid connectivity state and UTC
validity flag, a connectivity error value, and no status-query error.

.. _easnfw_common_req_022_tc_002:

EASNFW-COMMON-REQ-022-TC-002: peer diagnostic context - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the microphone, environmental sensor and SD card available:

Procedure
"""""""""

#. Run ``diagnostic_context peer-sensor``.

Expected Results
""""""""""""""""

The command reports component ``1``, ready mass storage and sensors, a valid
initial cloud-readiness state, and acquisition not stopped.

.. _easnfw_common_req_024_test_cases:

EASNFW-COMMON-REQ-024 Test Cases
--------------------------------

The EASNFW-CLI prepares signed candidates with the version in
:ref:`easnfw_common_req_001_test_cases`. Failure candidates enable a
verification-only startup fault; healthy candidates do not. The slot write
checks also exercise :ref:`easnfw_common_req_023`. Post-execution restores the
retained verification image when necessary.

.. _easnfw_common_req_024_tc_001:

EASNFW-COMMON-REQ-024-TC-001: failed startup - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Record the EASNFW-SENSOR version, upload a readiness-start failure candidate,
   request a test upgrade, and reset EASNFW-SENSOR.
#. Read the candidate version, wait for sensors initialization, and read
   ``cloud_readiness_status``.
#. Attempt a secondary-slot write using ``fw_img_data sensor 00000000 0``.
#. Reset EASNFW-SENSOR and read its version.

Expected Results
""""""""""""""""

The candidate boots, readiness is ``start_failed``, and the slot write is
rejected. The original version runs after the second reset.

.. _easnfw_common_req_024_tc_002:

EASNFW-COMMON-REQ-024-TC-002: healthy startup - EASNFW-SENSOR
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Record the EASNFW-SENSOR version, upload a healthy candidate, request a
   test upgrade, and reset EASNFW-SENSOR.
#. Read the candidate version and attempt a secondary-slot write using
   ``fw_img_data sensor 00000000 0``, retrying until it succeeds or times out.
#. Reset EASNFW-SENSOR and read its version.

Expected Results
""""""""""""""""

The candidate boots, the slot write succeeds, and the candidate remains
running after the second reset.

.. _easnfw_common_req_024_tc_003:

EASNFW-COMMON-REQ-024-TC-003: failed startup - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Record the EASNFW-CLOUD version, upload a modem-initialization failure
   candidate, request a test upgrade, and reset EASNFW-CLOUD.
#. Read the candidate version and poll ``cloud_status``.
#. Attempt a secondary-slot write using ``fw_img_data cloud 00000000 0``.
#. Reset EASNFW-CLOUD and read its version.

Expected Results
""""""""""""""""

The candidate boots, ``cloud_status`` reports a modem initialization error,
and the slot write is rejected. The original version runs after the second
reset.

.. _easnfw_common_req_024_tc_004:

EASNFW-COMMON-REQ-024-TC-004: healthy startup - EASNFW-CLOUD
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Record the EASNFW-CLOUD version, upload a healthy candidate, request a test
   upgrade, and reset EASNFW-CLOUD.
#. Read the candidate version and attempt a secondary-slot write using
   ``fw_img_data cloud 00000000 0``, retrying until it succeeds or times out.
#. Reset EASNFW-CLOUD and read its version.

Expected Results
""""""""""""""""

The candidate boots, the slot write succeeds, and the candidate remains
running after the second reset.

EASNFW-SENSOR Requirement-based Test Cases
==========================================

.. _easnfw_sensor_req_002_test_cases:

EASNFW-SENSOR-REQ-002 Test Cases
--------------------------------

.. _easnfw_sensor_req_002_tc_001:

EASNFW-SENSOR-REQ-002-TC-001: mass storage initialization
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With an existing FAT filesystem on the SD card:

Procedure
"""""""""

#. Run ``mass_storage_status``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_sensor_req_003_test_cases:

EASNFW-SENSOR-REQ-003 Test Cases
--------------------------------

.. _easnfw_sensor_req_003_tc_001:

EASNFW-SENSOR-REQ-003-TC-001: sensor initialization
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the environmental sensor and microphone connected:

Procedure
"""""""""

#. Run ``sensors_status``

Expected Results
""""""""""""""""

The command succeeds and reports ``ready``.

.. _easnfw_sensor_req_004_test_cases:

EASNFW-SENSOR-REQ-004 Test Cases
--------------------------------

.. _easnfw_sensor_req_004_tc_001:

EASNFW-SENSOR-REQ-004-TC-001: environmental sample
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the environmental sensor connected:

Procedure
"""""""""

#. Run ``environment_sample``

Expected Results
""""""""""""""""

The command succeeds and reports temperature, pressure, relative humidity and
gas resistance. Temperature is between -100000 and 150000 milli-degrees
Celsius; pressure and gas resistance are positive; humidity is between 0 and
100000 milli-percent.

.. _easnfw_sensor_req_005_test_cases:

EASNFW-SENSOR-REQ-005 Test Cases
--------------------------------

.. _easnfw_sensor_req_005_tc_001:

EASNFW-SENSOR-REQ-005-TC-001: microphone block
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the microphone connected and powered:

Procedure
"""""""""

#. Run ``audio_sample``

Expected Results
""""""""""""""""

The command succeeds, reports a full block and a nonzero PCM16 peak.
This does not establish signal quality or validate the sample rate.

.. _easnfw_sensor_req_006_test_cases:

EASNFW-SENSOR-REQ-006 Test Cases
--------------------------------

.. _easnfw_sensor_req_006_tc_001:

EASNFW-SENSOR-REQ-006-TC-001: disposable record
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With an existing FAT filesystem on the SD card:

Procedure
"""""""""

#. Run ``record_storage_test``.

Expected Results
""""""""""""""""

The command succeeds and reports ``verified``.

.. _easnfw_sensor_req_006_tc_002:

EASNFW-SENSOR-REQ-006-TC-002: invalid product record cleanup
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Native

Procedure
"""""""""

Run ``record_store.test_cleanup_retains_valid_and_unsupported_records`` in
the native record-storage suite. The test creates valid, incomplete and
unsupported product records, attempts cleanup with an active writer and with
an injected unlink failure, then retries cleanup.

Expected Results
""""""""""""""""

The test passes: busy and unlink failures are reported, incomplete records are
removed on retry, and valid and unsupported records remain.

.. _easnfw_sensor_req_006_tc_003:

EASNFW-SENSOR-REQ-006-TC-003: defer validation during capture
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Native

Procedure
"""""""""

Run ``record_store.test_validation_defers_all_records_during_capture`` in
the native record-storage suite. The test completes one product record, opens
a second writer, injects a read error, attempts validation and cleanup, then
clears the injected error, completes the second record and retries.

Expected Results
""""""""""""""""

Validation of the older record and cleanup return ``-EBUSY`` while the writer
is active, without reaching the injected read error. Both records validate
successfully after the writer finishes, and cleanup succeeds.

.. _easnfw_sensor_req_010_test_cases:

EASNFW-SENSOR-REQ-010 Test Cases
--------------------------------

.. _easnfw_sensor_req_010_tc_001:

EASNFW-SENSOR-REQ-010-TC-001: send a disposable record
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With an existing FAT filesystem on the SD card and EASNFW-CLOUD registered
on LTE-M, the command uses the simulated backend, which does not create a
cloud copy.

Procedure
"""""""""

#. Run ``record_delivery_test``.

Expected Results
""""""""""""""""

The command succeeds and reports ``verified``.

.. _easnfw_sensor_req_011_test_cases:

EASNFW-SENSOR-REQ-011 Test Cases
--------------------------------

.. _easnfw_sensor_req_011_tc_001:

EASNFW-SENSOR-REQ-011-TC-001: simulated power-on delivery
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With IFL, LTE-M and UTC available, the mock does not create a cloud copy.

Procedure
"""""""""

#. Reset EASNFW-SENSOR.
#. Poll ``sensor_power_on_status`` until the payload is acknowledged or the
   configured readiness timeout expires.

Expected Results
""""""""""""""""

The command reports state ``2`` before the timeout.

.. _easnfw_sensor_req_001_test_cases:

EASNFW-SENSOR-REQ-001 Test Cases
--------------------------------

.. _easnfw_sensor_req_001_tc_001:

EASNFW-SENSOR-REQ-001-TC-001: nonfatal error logging
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Native

Procedure
"""""""""

Run the native error-handling suite's
``error_handling.test_yx_nonfatal_error_is_logged`` test, implemented in
``fw/shared/error_handling/tests/src/main.c``. The test:

#. Initializes error handling and enables the test log backend.
#. Reports ``ERR_IFL_RX_FRAME_INVALID`` and waits for the backend's message.
#. Inspects the captured log severity and text.

Expected Results
""""""""""""""""

The test passes: the shared Error Handling Thread logs the queued error and
its value at error severity.

.. _easnfw_cloud_req_001_test_cases:

EASNFW-CLOUD-REQ-001 Test Cases
-------------------------------

.. _easnfw_cloud_req_001_tc_001:

EASNFW-CLOUD-REQ-001-TC-001: nonfatal error logging
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Native

Procedure
"""""""""

Run the native error-handling suite's
``error_handling.test_yx_nonfatal_error_is_logged`` test, implemented in
``fw/shared/error_handling/tests/src/main.c``. The test:

#. Initializes error handling and enables the test log backend.
#. Reports ``ERR_IFL_RX_FRAME_INVALID`` and waits for the backend's message.
#. Inspects the captured log severity and text.

Expected Results
""""""""""""""""

The test passes: the shared Error Handling Thread logs the queued error and
its value at error severity.

.. _easnfw_cloud_req_007_test_cases:

EASNFW-CLOUD-REQ-007 Test Cases
-------------------------------

The native ``record_store.test_update_pause_protocol`` case also exercises
cleanup before a product-record scan, valid-record blocking and a cleanup
error blocking the reboot guard.

These cases require LTE-M registration, verification builds with compatible
trial watchdogs, and an EASNFW-CLOUD build with the coordinator and activation
option enabled. Use a disposable candidate with a newer numeric
version and the target's matching protected watchdog contract. Prepare
EASNFW-SENSOR without pending product records; do not remove existing records
to prepare the test. The source protocol and status fields are described in
:ref:`experimental_automatic_update`. Restore the original verification
images after the cases.

.. _easnfw_cloud_req_007_tc_001:

EASNFW-CLOUD-REQ-007-TC-001: valid EASNFW-SENSOR update
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``reset sensor`` and record both firmware versions.
#. Offer and stream a valid signed EASNFW-SENSOR candidate using
   ``cloud_mock_update HEX``.
#. Poll ``cloud_update_attempt`` and ``cloud_update_status`` until the
   attempt is resolved or the test timeout expires.
#. Run ``print_fw_ver sensor`` and ``update_peer_status``.

Expected Results
""""""""""""""""

The attempt is confirmed, and EASNFW-SENSOR reports the candidate version and
a confirmed running image.

.. _easnfw_cloud_req_007_tc_002:

EASNFW-CLOUD-REQ-007-TC-002: rejected EASNFW-SENSOR update
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

Follow :ref:`easnfw_cloud_req_007_tc_001` with an otherwise valid candidate
whose signed image payload was altered after signing.

Expected Results
""""""""""""""""

The attempt is not installed, and EASNFW-SENSOR reports its original version
and a confirmed running image.

.. _easnfw_cloud_req_007_tc_003:

EASNFW-CLOUD-REQ-007-TC-003: EASNFW-SENSOR trial rollback
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

Follow :ref:`easnfw_cloud_req_007_tc_001` with a signed candidate configured
to fail EASNFW-SENSOR startup before confirmation.

Expected Results
""""""""""""""""

The attempt is not installed or rolled back, and EASNFW-SENSOR reports its
original version and a confirmed running image.

.. _easnfw_cloud_req_007_tc_004:

EASNFW-CLOUD-REQ-007-TC-004: interrupted EASNFW-SENSOR transfer
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``reset sensor`` and record EASNFW-SENSOR's version.
#. Offer a valid EASNFW-SENSOR candidate and send one block using
   ``cloud_mock_update HEX``.
#. Poll ``cloud_update_attempt`` until the transfer is recorded, then run
   ``reset cloud``.
#. Poll ``cloud_update_attempt`` and ``update_peer_status`` until recovery
   finishes or the test timeout expires.
#. Run ``print_fw_ver sensor``.

Expected Results
""""""""""""""""

The attempt is not installed, the receiver is idle and confirmed, and
EASNFW-SENSOR reports its original version.

.. _easnfw_cloud_req_007_tc_005:

EASNFW-CLOUD-REQ-007-TC-005: valid EASNFW-CLOUD update
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

Follow :ref:`easnfw_cloud_req_007_tc_001` with a valid signed EASNFW-CLOUD
candidate, ``print_fw_ver cloud`` and ``update_local_status``.

Expected Results
""""""""""""""""

The attempt is confirmed, and EASNFW-CLOUD reports the candidate version and
a confirmed running image.

.. _easnfw_cloud_req_007_tc_006:

EASNFW-CLOUD-REQ-007-TC-006: rejected EASNFW-CLOUD update
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

Follow :ref:`easnfw_cloud_req_007_tc_005` with an otherwise valid candidate
whose signed image payload was altered after signing.

Expected Results
""""""""""""""""

The attempt is not installed, and EASNFW-CLOUD reports its original version
and a confirmed running image.

.. _easnfw_cloud_req_007_tc_007:

EASNFW-CLOUD-REQ-007-TC-007: EASNFW-CLOUD trial rollback
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

Follow :ref:`easnfw_cloud_req_007_tc_005` with a signed candidate configured
to fail EASNFW-CLOUD startup before confirmation.

Expected Results
""""""""""""""""

The attempt is not installed or rolled back, and EASNFW-CLOUD reports its
original version and a confirmed running image.

.. _easnfw_cloud_req_007_tc_008:

EASNFW-CLOUD-REQ-007-TC-008: interrupted EASNFW-CLOUD transfer
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

Follow :ref:`easnfw_cloud_req_007_tc_004` with an EASNFW-CLOUD candidate,
``update_local_status`` and ``print_fw_ver cloud``.

Expected Results
""""""""""""""""

The attempt is not installed, the receiver is idle and confirmed, and
EASNFW-CLOUD reports its original version.

.. _easnfw_cloud_req_006_test_cases:

EASNFW-CLOUD-REQ-006 Test Cases
-------------------------------

With working IFL and LTE-M registration, the simulated backend creates no
cloud copy. These cases use synthetic snapshots and do not write NVS.

.. _easnfw_cloud_req_006_tc_001:

EASNFW-CLOUD-REQ-006-TC-001: EASNFW-SENSOR debug event
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``debug_delivery_test sensor``.
#. Poll ``debug_delivery_status`` until the event is acknowledged or the
   configured readiness timeout expires.

Expected Results
""""""""""""""""

#. The first command reports ``queued``.
#. Before the timeout, the status reports ``match:1``, ``source:1``,
   ``peer:1``, ``payload:1`` and ``peer_error:0``.

.. _easnfw_cloud_req_006_tc_002:

EASNFW-CLOUD-REQ-006-TC-002: EASNFW-CLOUD debug event
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``debug_delivery_test cloud``.
#. Poll ``debug_delivery_status`` until the event is acknowledged or the
   configured readiness timeout expires.

Expected Results
""""""""""""""""

#. The first command reports ``queued``.
#. Before the timeout, the status reports ``match:1``, ``source:2``,
   ``peer:1``, ``payload:1`` and ``peer_error:0``.

.. _easnfw_sensor_req_012_test_cases:

EASNFW-SENSOR-REQ-012 Test Cases
--------------------------------

.. _easnfw_sensor_req_012_tc_001:

EASNFW-SENSOR-REQ-012-TC-001: capture with UTC
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the microphone, environmental sensor, SD card, IFL, LTE-M and UTC
available:

Procedure
"""""""""

#. Reset EASNFW-SENSOR.
#. Poll ``cloud_readiness_status`` until it reports ``ready``.
#. Run ``periodic_capture_test``.

Expected Results
""""""""""""""""

The command reports a positive UTC timestamp, the best-effort UTC source and
the algorithm revision. The stored source, configuration fingerprint and
algorithm revision match the capture metadata, and the sample count equals the
reported sample rate multiplied by the configured track duration.

.. _easnfw_sensor_req_007_test_cases:

EASNFW-SENSOR-REQ-007 Test Cases
--------------------------------

.. _easnfw_sensor_req_007_tc_001:

EASNFW-SENSOR-REQ-007-TC-001: capture disposable record
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the microphone, environmental sensor and SD card available:

Procedure
"""""""""

#. Run ``record_capture_test``.

Expected Results
""""""""""""""""

The command succeeds and reports a sample count equal to its sample rate.

.. _easnfw_sensor_req_007_tc_002:

EASNFW-SENSOR-REQ-007-TC-002: capture a configured track
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the microphone, environmental sensor and SD card available:

Procedure
"""""""""

#. Run ``record_capture_test full``.

Expected Results
""""""""""""""""

The command succeeds and reports a sample count equal to the sample rate
multiplied by the configured duration.

.. _easnfw_sensor_req_007_tc_003:

EASNFW-SENSOR-REQ-007-TC-003: record metadata
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Native

Procedure
"""""""""

Run ``record_store.test_periodic_capture_requires_utc_and_stores_timestamp``
in the native record-storage suite. The test captures and validates a
disposable record using a simulated NTP-synchronized timestamp.

Expected Results
""""""""""""""""

The test passes: the stored timestamp, source, processing revision,
configuration fingerprint and audio length are present.

.. _easnfw_sensor_req_008_test_cases:

EASNFW-SENSOR-REQ-008 Test Cases
--------------------------------

.. _easnfw_sensor_req_008_tc_001:

EASNFW-SENSOR-REQ-008-TC-001: initial cloud readiness
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the IFL, modem and LTE-M service available:

Procedure
"""""""""

#. Reset EASNFW-SENSOR.
#. Poll ``cloud_readiness_status`` until it reports ``ready``.

Expected Results
""""""""""""""""

The command reports ``ready`` after EASNFW-CLOUD registration and UTC
readiness have been observed.

.. _easnfw_sensor_req_009_test_cases:

EASNFW-SENSOR-REQ-009 Test Cases
--------------------------------

.. _easnfw_sensor_req_009_tc_001:

EASNFW-SENSOR-REQ-009-TC-001: stop acquisition through IFL
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With the microphone, environmental sensor, SD card and IFL available:

Procedure
"""""""""

#. Run ``acquisition_status``.
#. Run ``peer_stop_test``.
#. Run ``acquisition_status`` and ``record_capture_test``.
#. Reset EASNFW-SENSOR and run ``acquisition_status``.

Expected Results
""""""""""""""""

#. The first status is ``ready``.
#. The peer stop test succeeds and reports ``verified``.
#. The next status is ``stopped`` and the capture command fails.
#. After reset, the status is ``ready``.

EASNFW-CLOUD Requirement-based Test Cases
=========================================

.. _easnfw_cloud_req_002_test_cases:

EASNFW-CLOUD-REQ-002 Test Cases
-------------------------------

.. _easnfw_cloud_req_002_tc_001:

EASNFW-CLOUD-REQ-002-TC-001: connectivity status
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

Procedure
"""""""""

#. Run ``cloud_status``

Expected Results
""""""""""""""""

The command succeeds and reports a recognized registration state, a
non-positive setup error, UTC validity and a UTC value. If UTC is invalid, the
value is zero.

.. _easnfw_cloud_req_002_tc_002:

EASNFW-CLOUD-REQ-002-TC-002: LTE and UTC readiness
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With an active LTE-M subscription and network coverage:

Procedure
"""""""""

#. Run ``cloud_status`` periodically until LTE and UTC are ready or the
   configured readiness timeout expires

Expected Results
""""""""""""""""

The status reports registered LTE and a valid, positive UTC value before the
timeout.

.. _easnfw_cloud_req_002_tc_003:

EASNFW-CLOUD-REQ-002-TC-003: synchronization source
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Native

Procedure
"""""""""

Run ``cloud_connectivity.test_setup_retry_registration_and_utc`` and
``cloud_connectivity.test_status_wire_validation`` in the native
initialization suite. The tests inject synchronization events and exercise
status encoding and decoding.

Expected Results
""""""""""""""""

The tests pass: modem, NTP, external and unknown sources are reported; a failed
refresh preserves a still-valid source, and malformed source values are rejected.

.. _easnfw_cloud_req_002_tc_004:

EASNFW-CLOUD-REQ-002-TC-004: modem initialization recovery
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Native

Procedure
"""""""""

#. Run ``cloud_connectivity.test_setup_retry_registration_and_utc`` in the
   native initialization suite with its default configuration.
#. Build the suite with ``CONFIG_EASNFW_TEST_MODEM_INIT_ERROR=-5`` and run
   ``cloud_connectivity.test_modem_init_terminal_failure``. Repeat with
   ``-1`` (already initialized), ``-22`` (invalid configuration) and ``-1234``
   (unexpected failure), as described in :doc:`verification`.
#. Repeat the ``-5`` case with ``CONFIG_EASNFW_VERIF_FAIL_MODEM_INIT=y``.
#. Run ``error_handling.test_classification`` and
   ``error_handling.test_modem_failure_persists_without_reset`` in the
   native error-handling suite.

Expected Results
""""""""""""""""

The tests pass: timeout and retryable-update failures preserve modem-error
status and delay subsequent attempts by the configured interval without
fatal reporting, power-on queueing, LTE setup or image confirmation.
Successful initialization resumes setup and clears the error after setup
completes. Terminal and unexpected errors are reported once with their
connectivity context, without retries or dependent startup.
The verification failure hook bypasses modem initialization and likewise
prevents image confirmation.
The terminal modem error has the non-reset fatal classification; handling it
notifies the peer, persists and publishes its diagnostic, and does not request
an application reset.

.. _easnfw_cloud_req_005_test_cases:

EASNFW-CLOUD-REQ-005 Test Cases
-------------------------------

.. _easnfw_cloud_req_005_tc_001:

EASNFW-CLOUD-REQ-005-TC-001: simulated power-on delivery
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

:Test Case Type: Board

With an active LTE-M subscription and network coverage, the mock does not
create a cloud copy.

Procedure
"""""""""

#. Run ``cloud_power_on_status`` periodically until the payload is acknowledged
   or the configured readiness timeout expires.

Expected Results
""""""""""""""""

The command reports state ``2`` before the timeout.
