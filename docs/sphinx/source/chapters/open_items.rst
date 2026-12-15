**********
Open Items
**********

IFL UART RX Chunk Queue Sizing
==============================

Measure the worst parser scheduling delay and UART event rate under load, then
size the IFL UART RX Chunk Queue for the resulting backlog with a safety margin.
Test sustained traffic as well: no finite queue can compensate for a parser
that is consistently slower than reception. Verify whether RTS/CTS provides
backpressure based on queue space. See :ref:`easnfw_common_req_006`.

Reset History Loss and Rollback
===============================

Determine whether the product can use a monotonic or otherwise independently
protected indication of reset-history initialization and updates. NVS may
discard or roll back an entry after corruption, so the current first-boot
bootstrap cannot distinguish every history loss from a new device. See
:ref:`easnfw_common_req_021`.

A monotonic indication could use a counter that cannot decrease when NVS
rolls back. An independently protected indication could use separate storage
that does not lose the same evidence when the history is corrupted.

Flash failure, corruption or accidental erasure can cause history loss.
Writes interrupted by unstable power can leave an older entry visible, although
NVS is designed to tolerate interruptions. If history is repeatedly lost or
rolled back while a recoverable fatal error persists, the device may reset rather than
reaching the reset limit, remain unavailable and fail to record the final
diagnostic. A single loss can permit additional resets, but does not by itself
cause an indefinite reset loop. Reported history read or write failures prevent
the recovery reset. The likelihood of repeated undetected loss or rollback has
not been quantified.

Cloud Platform Contract and Integration
=======================================

Define the cloud platform contract, including payload schemas, authenticated
transport, durable acknowledgments, retry and deduplication semantics, and
firmware-update discovery, authorization and download. Verification builds
currently use an in-memory simulated delivery and update backend; an
acknowledgment creates no cloud copy. Normal builds have no backend: delivery
and update discovery are unavailable, and product records are retained.

Once the contract is available, implement the real interface and its security
and recovery behavior, update the affected requirements and payload
definitions, and verify interoperability, failure handling and durable
delivery against a representative platform. See
:ref:`easnfw_sensor_req_010`, :ref:`easnfw_cloud_req_004` and
:ref:`easnfw_cloud_req_007`.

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

Non-functional Objectives
=========================

The :doc:`nonfunctional_objectives` chapter currently identifies an energy
objective without a consumption limit or measurement method. The existing
functional cases do not validate it. Define measurable targets, representative
hardware, power supply and operating scenarios, and a repeatable measurement
procedure; then measure and evaluate the results against those targets.
Apply the same approach to any additional non-functional objectives before
claiming they are validated.

Gaps relative to Pre-alpha v5
=============================

The clause-by-clause comparison and evidence are in
:doc:`v5_v6_requirements_mapping`. These items identify differences from the
v5 specification, not necessarily defects in the intended v6 design. For each,
decide whether to adopt or deliberately retire the v5 behavior; where adopted,
specify, implement and verify it, and update the mapping.

* **G01 - Self-tests:** v6 initialization does not specify the complete v5
  read/write, sampling, communication and real cloud-transmission self-tests.
* **G02 - Power-on ordering:** v6 does not specify real power-on transmission
  conditioned on the v5 self-test outcome.
* **G03 - Pending-record ordering:** v6 does not specify v5 self-test and
  power-on transmission ordering or the transmission-deferral guarantee for
  scheduled acquisition.
* **G04 - Self-test failures:** v6 does not specify collection, persistence,
  classification and recovery for the complete set of v5 self-test failures.
* **G05 - Sampling:** v6 does not specify all v5 triggers, both audio-boundary
  timestamps or the requested audio bandwidth.
* **G06 - Processing:** no defined audio algorithm or algorithm-specific block
  requirement replaces the v5 TBD behavior; see Audio Processing Algorithm.
* **G07 - Record completion:** v6 does not require the v5 atomic completion
  semantics or a defined processed result.
* **G08 - Metadata timing:** v6 does not require both audio-boundary
  timestamps to be stored after processing the full track.
* **G09 - Cloud record delivery:** v6 does not require transmission of each
  stored ecoacoustic record to an actual cloud platform.
* **G10 - Retention policy:** v6 lacks the v5 durable-acknowledgment-based
  configurable retention and storage-watermark policies.
* **G11 - Transmission errors:** v6 does not specify the v5 error classes,
  retry/backoff, persistence, requeue and degraded-state behaviors in full.
* **G12 - Idle energy:** v6 has an energy objective but not the v5 idle-state
  requirement and all four isolated HIL measurement paths; see
  Non-functional Objectives.
* **G13 - Logging:** v6 does not require the full v5 operational and
  diagnostic logging observable from a host over USB.
* **G14 - Record identity and versions:** v6 does not require guaranteed
  global uniqueness or explicit acquisition-configuration and
  processing-algorithm versions.
* **G15 - Transfer integrity:** v6 does not specify the full v5 production
  inter-component record protocol and rejection/acknowledgment contract.
* **G16 - Cloud idempotence:** v6 does not require every real cloud record
  transmission to carry its record identity. The remote platform's
  deduplication and durable acknowledgment remain a cloud-contract matter.
* **G17 - Time metadata:** v6 does not require ISO 8601 timestamps with UTC
  offset and synchronization source on each record.
* **G18 - OTA discovery:** v6 does not require the v5 real-cloud update check
  and latest-version selection after each complete record transmission.
* **G19 - OTA rollback:** v6 does not explicitly specify every v5 invalid,
  unsigned and wrong-key OTA case for both firmware components.
* **G20 - Recovery resets:** the v6 cumulative-uptime policy differs from
  the v5 per-fault counter, window, stable-cycle clearing and recovery release.
