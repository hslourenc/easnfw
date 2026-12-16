*************************************************
Pre-alpha v5 to Pre-alpha v6 Requirements Mapping
*************************************************

This comparison uses `the v5 requirements at d59b65b
<https://github.com/hslourenc/easnfw/blob/d59b65b7d98c9182a35e7b3c159a8c9b6328a61f/docs/sphinx/source/chapters/requirements.rst>`__.
That revision numbers requirements 001--016 and 018--021; there is no
REQ-017. Each v5 requirement is mapped to the v6 requirement or requirements
that cover its behavior. Only material differences are noted below.

Cloud-facing requirements describe the product interface with a cloud
platform. Verification mocks exercise firmware paths without a live service
and do not define product behavior. The cloud platform contract remains an
open item (:ref:`open_item_cloud_contract`), not a v5-to-v6 requirements gap.

REQ-001: Self-test sequence
---------------------------

**V6:** :ref:`easnfw_common_req_020`, :ref:`easnfw_sensor_req_002`,
:ref:`easnfw_sensor_req_003`, :ref:`easnfw_sensor_req_008`,
:ref:`easnfw_common_req_012`, :ref:`easnfw_common_req_013`.

V6 specifies module-owned startup checks rather than one reset-triggered
system self-test.

REQ-002: Power-on log payload transmission
------------------------------------------

**V6:** :ref:`easnfw_cloud_req_005`, :ref:`easnfw_sensor_req_011`.

V6 does not condition power-on payload transmission on an aggregate self-test
result; self-test was replaced with per-module initialization. Relevant
initialization states are included in fatal diagnostic snapshots and debug
payloads when those are produced; see :ref:`easnfw_common_req_021` and
:ref:`easnfw_cloud_req_006`.

REQ-003: Pending ecoacoustic data transmission
----------------------------------------------

**V6:** :ref:`easnfw_sensor_req_008`, :ref:`easnfw_sensor_req_010`,
:ref:`easnfw_sensor_req_012`.

V5 required pending transmissions to be paused or deferred when necessary to
avoid postponing a scheduled acquisition. V6 starts delivery and acquisition
independently but does not specify that scheduling guarantee. V5 scheduled
pending records after power-on payload transmission; v6 does so after queueing
the payload. The acquisition scheduling guarantee limitation is documented in
:ref:`limitation_acquisition_scheduling`.

REQ-004: Self-test sequence failure
-----------------------------------

**V6:** :ref:`easnfw_common_req_021`, :ref:`easnfw_sensor_req_001`,
:ref:`easnfw_sensor_req_013`, :ref:`easnfw_cloud_req_001`,
:ref:`easnfw_cloud_req_003`, :ref:`easnfw_cloud_req_006`.

V6 uses module-specific error reporting and the shared fatal-error policy
rather than collecting and classifying the results of an aggregate self-test.

REQ-005: Audio and environmental data sampling
----------------------------------------------

**V6:** :ref:`easnfw_sensor_req_004`, :ref:`easnfw_sensor_req_005`,
:ref:`easnfw_sensor_req_007`, :ref:`easnfw_sensor_req_012`.

V6 uses periodic acquisition rather than the alternative
transmission-completion trigger, stores one capture UTC value rather than both
audio-boundary timestamps, and does not specify the v5 audio bandwidth. The
audio bandwidth limitation is documented in :ref:`limitation_audio_bw`.

REQ-006: Audio data processing
------------------------------

**V6:** :ref:`easnfw_sensor_req_007`.

The audio processing algorithm remains an open item; see
:ref:`open_item_audio_processing`.

REQ-007: Audio data persistence
-------------------------------

**V6:** :ref:`easnfw_sensor_req_006`, :ref:`easnfw_sensor_req_007`.

V5 required an atomic transition to complete. V6 uses a completion footer
instead; its protection and limitations are documented in
:ref:`limitation_record_persistence`.

REQ-008: Environmental data and timestamps persistence
------------------------------------------------------

**V6:** :ref:`easnfw_sensor_req_007`.

V6 stores one environmental sample and one capture UTC value, rather than both
audio-boundary timestamps after processing the track.

REQ-009: Ecoacoustic data transmission
--------------------------------------

**V6:** :ref:`easnfw_sensor_req_010`, :ref:`easnfw_cloud_req_004`.

REQ-010: Ecoacoustic data retention and removal
-----------------------------------------------

**V6:** :ref:`easnfw_sensor_req_010`.

V6 removes a delivered record only after durable-storage confirmation, but does
not specify v5's configurable delivered-record count or storage watermarks. The
local retention policy remains as a dependency of the open item documented in
:ref:`open_item_cloud_contract`.

REQ-011: Payload transmission error handling
--------------------------------------------

**V6:** :ref:`easnfw_sensor_req_010`, :ref:`easnfw_sensor_req_011`,
:ref:`easnfw_cloud_req_005`, :ref:`easnfw_cloud_req_006`.

V6 uses worker-specific retry intervals rather than v5's shared error
classification, randomized backoff and transmission-window policy.

REQ-012: Save energy while idle
--------------------------------

**V6:** :doc:`nonfunctional_objectives`.

V6 does not specify the v5 idle energy-saving behavior or separate HIL
energy-characterization tasks. This is an open item documented in
:ref:`open_item_nonfunctional_objectives`.

REQ-013: Logging
-----------------

**V6:** :ref:`easnfw_sensor_req_001`, :ref:`easnfw_cloud_req_001`,
:ref:`easnfw_common_req_021`.

V6 specifies logging at defined failure and diagnostic points, not exhaustive
operational logging for every subsystem.

REQ-014: Canonical ecoacoustic record assembly
----------------------------------------------

**V6:** :ref:`easnfw_sensor_req_006`, :ref:`easnfw_sensor_req_010`.

V6 uses a random persistent 128-bit record identity but does not guarantee
global uniqueness or store explicit acquisition-configuration and
processing-algorithm versions. This limitation is documented in
:ref:`limitation_record_id` and :ref:`limitation_record_versions`.

REQ-015: Inter-component transfer integrity
-------------------------------------------

**V6:** :ref:`easnfw_common_req_015`, :ref:`easnfw_common_req_016`,
:ref:`easnfw_sensor_req_010`, :ref:`easnfw_cloud_req_004`.

V6 specifies IFL frame integrity and record validation. The cloud transport
details remain part of the external contract, an open item documented in
:ref:`open_item_cloud_contract`.

REQ-016: Idempotent cloud delivery
----------------------------------

**V6:** :ref:`easnfw_sensor_req_010`, :ref:`easnfw_cloud_req_004`.

V6 requires the persistent record identity to accompany delivery and requires
durable-storage confirmation before removal. Remote deduplication semantics
remain part of the cloud platform contract, documented as an open item in
:ref:`open_item_cloud_contract`.

REQ-018: Time validity
----------------------

**V6:** :ref:`easnfw_cloud_req_002`, :ref:`easnfw_sensor_req_007`.

V6 stores UTC as milliseconds since the Unix epoch, rather than as an ISO 8601
string with synchronization-source metadata. The missing source information
is a limitation described in :ref:`limitation_time_source`. If a different
timestamp format is required, it should be specified by the cloud platform
contract; see :ref:`open_item_cloud_contract`.

REQ-019: OTA firmware update
-----------------------------

**V6:** :ref:`easnfw_cloud_req_007`.

V6 coordinates an update when the cloud platform offers a newer candidate; it
does not specify v5's update check after each completed record transmission.

REQ-020: OTA firmware rollback
-------------------------------

**V6:** :ref:`easnfw_common_req_001`, :ref:`easnfw_common_req_024`.

REQ-021: Bounded automatic recovery resets
------------------------------------------

**V6:** :ref:`easnfw_common_req_021`.

In favor of a simpler design, V6 uses a recent-reset history and
aggregate-uptime threshold instead of v5's per-fault counter, reset window and
stable-cycle clearing. History loss or rollback risk is described in
:ref:`limitations_recovery_trial_wd`.
