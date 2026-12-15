.. _chapter_limitations:

***********
Limitations
***********

This chapter describes constraints of the current firmware and verification
evidence. Work needed to remove or investigate them is tracked separately in
:doc:`open_items`.

Cloud Delivery and Updates
==========================

Normal builds have no working cloud backend. Product records are retained
locally rather than acknowledged by a real platform, and firmware updates
cannot be discovered from one. Storage can consequently fill during continued
acquisition. Verification builds use a simulated backend: its acknowledgments
do not establish a durable cloud copy and its update offers are not a
production authorization mechanism. See :ref:`easnfw_sensor_req_010` and
:ref:`easnfw_cloud_req_007`.

Acquisition and Storage
=======================

The current audio processing is a PCM16 pass-through, not a scientific
processing algorithm. The environmental gas measurement is resistance, not a
VOC concentration. Board and native cases establish the documented functional
checks but do not establish measurement accuracy, audio quality or sample
rate. See :ref:`easnfw_sensor_req_004`, :ref:`easnfw_sensor_req_005` and
:ref:`easnfw_sensor_req_007`.

Completed records have a checked length, CRC and commit footer; incomplete or
invalid files are retained rather than sent. The use of a FAT filesystem and
``fs_sync`` is not proof of survival across every power-loss or storage-device
failure. External writers must not modify the filesystem while it is mounted.
Invalid, incomplete and older-format product records can also prevent
automatic update activation. See :ref:`easnfw_sensor_req_006` and
:ref:`experimental_automatic_update`.

Connectivity and Time
=====================

Acquisition readiness initially depends on EASNFW-CLOUD connectivity and
valid UTC. Registration can be delayed or denied by the network, and a valid
UTC value may remain available after connectivity is lost. The Nordic
date-time library's NTP fallback is not authenticated. See
:ref:`easnfw_cloud_req_002` and :ref:`easnfw_sensor_req_008`.

Recovery and Trial Watchdog
===========================

Reset-history NVS loss or rollback cannot always be distinguished from first
boot; its consequences are described in :doc:`open_items`. The trial watchdog
depends on compatible firmware and does not prove that signed compatibility
metadata reflects actual behavior. It cannot recover every bootloader
failure and does not detect a hung confirmed application. See
:ref:`experimental_automatic_update` for the detailed watchdog constraints.

Verification Coverage
=====================

Board cases using simulated faults do not reproduce all electrical faults,
timing conditions or sustained overload. Native tests use simulated or
substituted dependencies and do not establish physical-device behavior.
Verification images intentionally disable automatic product acquisition and
delivery; their disposable records and simulated backend must not be treated as
evidence of product data delivery. See :doc:`verification`.
