**********
Open Items
**********

.. _open_item_cloud_contract:

Cloud Platform Contract and Integration
=======================================

Define the cloud platform contract, including payload schemas, authenticated
transport, durable acknowledgments, retry and deduplication semantics,
firmware-update discovery, authorization and download, and the local
record-retention policy after delivery. Verification builds use in-memory
simulated delivery and update backends to exercise firmware paths without a
live service; their acknowledgments create no cloud copy and do not establish
durable storage.

Once the contract is available, implement the real interface and its security
and recovery behavior, update the affected requirements and payload
definitions, and verify interoperability, failure handling and durable
delivery against a representative platform. See
:ref:`easnfw_sensor_req_010`, :ref:`easnfw_cloud_req_004` and
:ref:`easnfw_cloud_req_007`.

.. _open_item_audio_processing:

Audio Processing Algorithm
==========================

The audio processing algorithm has not been specified. Both normal and
verification builds currently use a PCM16 pass-through placeholder; verification
images do not automatically acquire product records. The existing cases check
capture and sample handling rather than the result of an actual processing
algorithm.

When the algorithm and its input/output contract are available, define its
requirements, implement and integrate it, and verify its results against
known inputs and reference outputs. See :ref:`easnfw_sensor_req_005` and
:ref:`easnfw_sensor_req_007`.

.. _open_item_sensor_acquisition_val:

Sensor Data Acquisition Validation
===================================

Validate EASNFW-SENSOR data acquisition on a testbench that can compare
measurements with validated instrumentation or feed known inputs to the
sensors. Cover environmental channels, audio signal quality, sample rate and
the acquisition/processing path. Establish suitable reference conditions and
acceptance tolerances, and investigate deviations: they can arise from sensor
limitations or the test setup as well as firmware.

Current board cases check sensor initialization, environmental reads,
microphone blocks and disposable record capture; native tests exercise
conversion, sample handling and failure paths. These do not establish
measurement accuracy, audio quality or sample rate. The eventual audio
algorithm requires separate validation. See :ref:`easnfw_sensor_req_003`,
:ref:`easnfw_sensor_req_004`, :ref:`easnfw_sensor_req_005` and
:ref:`easnfw_sensor_req_007`.

.. _open_item_sensor_resets:

Unexpected EASNFW-SENSOR Resets
==================================

Investigate the remaining unexpected reset observed during natural
verification after the storage-validation contention fix. Correlate complete
boot logs and reset-cause flags with reset-line, power-supply and host/probe
activity; separate uncommanded resets from intentional flashing and recovery.
The subsequent reset-free normal-timing observation does not establish the
cause of the earlier reset or long-running stability.

.. _open_item_nonfunctional_objectives:

Non-functional Objectives
=========================

The :doc:`nonfunctional_objectives` chapter currently identifies an energy
objective without a consumption limit or measurement method. It also does not
specify an idle energy-saving state. Verification builds provide isolated
acquisition and storage workloads for external power profiling; see
:ref:`special_verification_commands`. Existing functional cases do not validate
energy behavior. Define measurable targets, representative hardware, power
supply and operating scenarios, required idle behavior and a repeatable
measurement procedure; then measure and evaluate the results against those
targets. Apply the same approach to any additional non-functional objectives
before claiming they are validated.
