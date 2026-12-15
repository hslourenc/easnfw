*************************************************
Pre-alpha v5 to Pre-alpha v6 Requirements Mapping
*************************************************

This migration analysis uses `the V5 requirements at d59b65b
<https://github.com/hslourenc/easnfw/blob/d59b65b7d98c9182a35e7b3c159a8c9b6328a61f/docs/sphinx/source/chapters/requirements.rst>`__.
That revision numbers requirements 001--016 and 018--021; there is no
REQ-017. Each clause is assessed below against the current V6 requirements.
The links describe specified behavior, not proof of implementation or
successful verification. The implementation and verification sections of the
linked requirements give the corresponding code and test boundaries.

**Partial** means that some, but not all, of the V5 clause is specified.
**Gap** means that the stated V5 behavior has no equivalent V6 requirement.
**Out of scope** means that the actor is outside the firmware requirements; it
does not imply that the behavior exists. A simulated acknowledgment is not a
cloud durable-storage acknowledgment. The production backend is unavailable
(``fw/easnfw-cloud/app/src/backend_unavailable.c`` and
``fw/easnfw-sensor/app/src/backend_unavailable.c``).

REQ-001: Self-test sequence
===========================

* **Partial:** NVS initialization, storage mounting, sensor initialization and
  IFL startup/handshake are specified by :ref:`easnfw_common_req_020`,
  :ref:`easnfw_sensor_req_002`, :ref:`easnfw_sensor_req_003`,
  :ref:`easnfw_common_req_012` and :ref:`easnfw_common_req_013`.
* **Gap G01:** These are not a reset-triggered self-test that writes and reads
  NVS and mass storage, samples both sensors, verifies communication and
  verifies actual cloud transmission. Connectivity status
  (:ref:`easnfw_cloud_req_002`) is not a cloud transmission test.

REQ-002: Power-on log payload transmission
==========================================

* **Partial:** :ref:`easnfw_cloud_req_005` and
  :ref:`easnfw_sensor_req_011` queue and retry power-on payloads through a
  simulated delivery path.
* **Gap G02:** V6 does not specify actual cloud transmission conditioned on
  the V5 self-test outcome or on whether failures block transmission.

REQ-003: Pending ecoacoustic data transmission
==============================================

* **Partial:** :ref:`easnfw_sensor_req_010` scans and retries valid version 2
  records, and :ref:`easnfw_sensor_req_012` starts periodic acquisition after
  scheduling. The readiness thread queues the power-on payload but does not
  wait for its acknowledgment before starting those threads
  (``fw/easnfw-sensor/app/src/cloud_readiness.c``).
* **Gap G03:** V6 does not require the V5 self-test and power-on transmission
  ordering, actual cloud delivery, or transmission pause/deferral to prevent
  a scheduled acquisition from being postponed. Starting independent threads
  does not establish that scheduling guarantee.

REQ-004: Self-test sequence failure
===================================

* **Partial:** :ref:`easnfw_common_req_021` latches a first fatal error,
  applies a reset policy and, in the specified cases, attempts a diagnostic
  snapshot; :ref:`easnfw_sensor_req_013` and :ref:`easnfw_cloud_req_006`
  describe simulated diagnostic publication.
* **Gap G04:** There is no post-power-on-step collection and storage of all
  failed self-tests or classification into the four V5 acquisition-blocking,
  transient transmission-blocking, permanent transmission-blocking and
  non-blocking categories. The V5 classification-dependent recovery and
  conditional NVS details for the complete set of failures are not specified.
  The reset-policy differences are also identified under REQ-021.

REQ-005: Audio and environmental data sampling
==============================================

* **Partial:** :ref:`easnfw_sensor_req_012`, :ref:`easnfw_sensor_req_004`,
  :ref:`easnfw_sensor_req_005` and :ref:`easnfw_sensor_req_007` cover periodic
  capture, environmental sampling and mono PCM16 capture. The default sample
  rate, duration and inter-track interval are 48 kHz, 60 s and 840 s in
  ``fw/easnfw-sensor/app/Kconfig``; configured values can differ.
* **Gap G05:** V6 does not specify the alternative V5 trigger based on
  completion of power-on and pending transmissions, nor start and end
  timestamps captured at the audio sampling boundaries, nor the required
  audio bandwidth. ``fw/easnfw-sensor/app/src/periodic_acquisition.c`` obtains
  one UTC value before capture; this is not both boundary timestamps.

REQ-006: Audio data processing
==============================

* **Partial:** :ref:`easnfw_sensor_req_007` describes a placeholder PCM16 copy
  on blocks. V5 leaves the algorithm and block size TBD.
* **Gap G06:** No defined ecoacoustic processing algorithm or algorithm-specific
  processing-block requirement replaces the V5 TBD behavior.

REQ-007: Audio data persistence
===============================

* **Partial:** :ref:`easnfw_sensor_req_006` and
  :ref:`easnfw_sensor_req_007` append blocks and write a synced commit footer
  after expected audio; :ref:`easnfw_sensor_req_010` validates records before
  simulated delivery.
* **Gap G07:** V6 does not require atomic completion or power-loss-safe
  persistence on mass storage, nor persistence of a defined processed result.
  The record-store API explicitly disclaims FAT power-loss safety
  (``fw/easnfw-sensor/app/include/record_store.h``).

REQ-008: Environmental data and timestamps persistence
======================================================

* **Partial:** :ref:`easnfw_sensor_req_007` writes the environmental sample
  with the record, and :ref:`easnfw_sensor_req_006` specifies metadata
  persistence.
* **Gap G08:** V6 does not require storage of both audio-boundary timestamps
  after processing the full track. The record header contains one UTC value
  and is written before the audio
  (``fw/easnfw-sensor/app/src/record_store.c``).

REQ-009: Ecoacoustic data transmission
======================================

* **Partial:** :ref:`easnfw_sensor_req_010` schedules valid stored records for
  simulated delivery and retries failures.
* **Gap G09:** V6 has no requirement to transmit each stored ecoacoustic
  record to an actual cloud platform.

REQ-010: Ecoacoustic data retention and removal
===============================================

* **Partial:** :ref:`easnfw_sensor_req_010` retains unsuccessful transfers and
  removes a version 2 record only after its simulated completion
  acknowledgment and identity check. That acknowledgment is not durable
  cloud storage.
* **Gap G10:** V6 has no durable-cloud-acknowledged delivered state; no
  configurable count-based oldest-first retention, zero-count behavior,
  high/low-watermark cleanup excluding undelivered records, or validated
  persistent NVS retention configuration.

REQ-011: Payload transmission error handling
============================================

* **Partial:** :ref:`easnfw_sensor_req_010`, :ref:`easnfw_sensor_req_011`,
  :ref:`easnfw_cloud_req_005` and :ref:`easnfw_cloud_req_006` describe
  fixed-interval simulated delivery retries and retention of unsuccessful
  records.
* **Gap G11:** V6 does not specify the V5 three-way transmission-error
  classification; bounded immediate retries and the specified randomized
  exponential delay; persistence and requeue to a later window; record-specific
  cloud notification and NVS details; degraded-state handling for record-specific
  and transmission-blocking errors; or the guarantee that connectivity loss
  alone neither resets the system nor stops scheduled acquisition. Initial
  acquisition waits for registration and UTC under
  :ref:`easnfw_sensor_req_008`.

REQ-012: Save energy while idle
===============================

* **Partial:** :doc:`nonfunctional_objectives` records energy as an objective,
  not an acceptance criterion.
* **Gap G12:** No V6 requirement specifies an idle energy-saving state or all
  four isolated HIL measurement paths (acquisition, processing, storage and
  complete transmission cycle). Acceptance limits and measurement method
  remain unspecified.

REQ-013: Logging
================

* **Partial:** :ref:`easnfw_sensor_req_001`,
  :ref:`easnfw_cloud_req_001` and :ref:`easnfw_common_req_021` specify logging
  for selected errors and failures.
* **Gap G13:** V6 does not require comprehensive operation/diagnostic logging
  observable in real time from a host PC through USB.

REQ-014: Canonical ecoacoustic record assembly
==============================================

* **Partial:** :ref:`easnfw_sensor_req_006` assigns a random persistent
  128-bit identity and specifies the record format; record headers encode a
  format version and sample rate in ``fw/easnfw-sensor/app/src/record_store.c``.
* **Gap G14:** V6 does not require guaranteed global uniqueness or explicit
  acquisition-configuration and processing-algorithm versions for the
  canonical record. A random identifier alone is not a uniqueness guarantee.

REQ-015: Inter-component transfer integrity
===========================================

* **Partial:** :ref:`easnfw_common_req_015` and
  :ref:`easnfw_common_req_016` cover framed IFL integrity;
  :ref:`easnfw_sensor_req_010` and :ref:`easnfw_cloud_req_004` specify
  bounded record blocks and simulated completion validation.
* **Gap G15:** These specify the simulated delivery protocol rather than a
  production, versioned fragmented record protocol with the full V5
  rejection/no-successful-acknowledgment contract for corrupted, incomplete
  and unsupported frames. See ``fw/shared/ifl/mock_delivery_protocol.h``.

REQ-016: Idempotent cloud delivery
==================================

* **Partial:** :ref:`easnfw_sensor_req_010` reuses a version 2 record identity
  across simulated transfers.
* **Gap G16:** V6 does not require every actual cloud transmission to carry
  its record identity.
* **Out of scope:** V5's cloud-side idempotence and repeated-delivery durable
  acknowledgment are cloud-platform behavior; no such platform contract is
  established by a simulated firmware acknowledgment.

REQ-018: Time validity
======================

* **Partial:** :ref:`easnfw_sensor_req_012` requires UTC before capture and
  :ref:`easnfw_cloud_req_002` supplies UTC validity.
* **Gap G17:** V6 does not require ISO 8601 timestamps with UTC offset or
  record the synchronization source on every record. The record stores UTC
  milliseconds (``fw/easnfw-sensor/app/src/record_store.c``).

REQ-019: OTA firmware update
============================

* **Partial:** :ref:`easnfw_cloud_req_007` specifies a simulated source,
  newer-candidate selection, transfer, acquisition pause, activation and
  recovery. :ref:`easnfw_common_req_023` protects the secondary slot.
* **Gap G18:** V6 does not require checking the actual cloud platform after
  each complete cloud record transmission, selecting the latest available
  versions for both components, or performing that real update after the
  current recording cycle. A simulated candidate and an unavailable normal
  backend do not establish an OTA service.

REQ-020: OTA firmware rollback
==============================

* **Partial:** :ref:`easnfw_common_req_001` specifies MCUboot rejection of an
  invalid candidate and booting the existing primary image;
  :ref:`easnfw_common_req_024` addresses confirmation of a test image. Both
  applications select ECDSA-P256 signature verification in their
  ``sysbuild.conf`` files.
* **Gap G19:** V6 does not explicitly require rejection for each V5 case
  (invalid, unsigned and wrong-key image) as an OTA rollback requirement for
  both firmware versions. The existing verification observes the running
  version rather than establishing the reason for rejection.

REQ-021: Bounded automatic recovery resets
==========================================

* **Partial:** :ref:`easnfw_common_req_021` persists reset history and cause
  before an allowed reset, limits repeated resets and attempts a diagnostic
  snapshot when reset is not permitted.
* **Gap G20:** Its five-entry cumulative-uptime policy is not the V5
  configurable reset count within a reset window. V6 does not specify
  clearing a per-fault counter after self-test and the configured number of
  stable operating cycles, nor the V5 explicit maintenance/configured
  recovery-condition release of a degraded state. The V6 history can also
  be lost or rolled back by NVS as documented in its context.
