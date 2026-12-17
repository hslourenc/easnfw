.. _chapter_limitations:

***********
Limitations
***********

This chapter describes constraints of the current firmware and verification
evidence. Work needed to remove or investigate them is tracked separately in
:doc:`open_items`.

Acquisition and Storage
=======================

Audio Processing
----------------

The current audio processing is a PCM16 pass-through, not a scientific
processing algorithm. On-demand capture cannot run the pending processing
algorithm; see :ref:`open_item_audio_processing` and
:ref:`easnfw_sensor_req_007`.

.. _limitation_audio_bw:

Audio Bandwidth
---------------

The usable audio frequency range of the complete acquisition path has not been
specified or validated. The `DMM-4026-B-I2S-R microphone datasheet
<https://puiaudio.com/file/specs-DMM-4026-B-I2S-R.pdf>`__ lists a frequency
range of 20 Hz to 20 kHz and an 18 kHz passband at a 48 kHz sample rate,
meaning that, with the default 48-kHz sample rate
(``CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ``), the expected frequency range of the
acquired audio signal is 20 Hz - 18 kHz.

The defined Kconfig range for ``CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ`` does not
establish that every value is supported by the microphone and I2S hardware.

Configurable bandwidth would require implementing suitable filtering, including
appropriate anti-aliasing.

Environmental Gas Measurement
-----------------------------

The environmental gas measurement is resistance, not a VOC concentration.
See :ref:`easnfw_sensor_req_004`.

Acquisition Validation
----------------------

Board and native cases establish the documented functional checks but do not
establish measurement accuracy, audio quality or sample rate. See
:ref:`easnfw_sensor_req_004`, :ref:`easnfw_sensor_req_005` and
:ref:`easnfw_sensor_req_007`.

.. _limitation_acquisition_scheduling:

Acquisition Scheduling
----------------------

Periodic acquisition waits the configured inter-track interval after a
successful track; it does not schedule track starts against wall-clock time.
Readiness, UTC status requests, capture, storage, thread scheduling and retries
can extend the actual start-to-start period. Initial readiness or missing UTC
can wait without a deadline, and missed intervals are not caught up. Therefore
the firmware cannot guarantee a requested wall-clock acquisition schedule.
Record delivery and acquisition use separate threads, but share storage
resources; the firmware does not guarantee that delivery will be paused or
deferred to prevent an acquisition delay. See
:ref:`design_acquisition_scheduling`, :ref:`easnfw_sensor_req_008` and
:ref:`easnfw_sensor_req_012`.

.. _limitation_record_persistence:

Record Persistence
------------------

Record completion is indicated by a synced footer with the expected length
and CRC, rather than an atomic transition to a complete state. Validation
rejects records with a missing or incomplete footer, incorrect length or
detected corruption. This guards against most failures that leave a record
incomplete, but FAT and ``fs_sync`` do not guarantee recovery from every
power-loss or storage-device failure. Incomplete or invalid files are retained
rather than sent. See :ref:`easnfw_sensor_req_006`.

.. _limitation_record_id:

Record Identity
---------------

New records have a persistent random 128-bit identity. Assuming a healthy
random-number source, accidental collisions are extremely unlikely, but
global uniqueness is not guaranteed. A collision could cause the cloud
platform to mistake one record for another during deduplication. Identity
scope and collision handling are part of the cloud platform contract; see
:ref:`easnfw_sensor_req_006` and :ref:`open_item_cloud_contract`.

.. _limitation_record_versions:

Record Configuration and Algorithm Versions
-------------------------------------------

Records do not include explicit acquisition-configuration or
processing-algorithm versions. After configuration or algorithm changes,
record metadata alone may not identify which settings or algorithm were used,
making interpretation or comparison of stored data more difficult. See
:ref:`record_storage_objects` and :ref:`open_item_audio_processing`.

External Filesystem Access
--------------------------

External writers must not modify the filesystem while it is mounted. See
:ref:`easnfw_sensor_req_006`.

Records Blocking Updates
------------------------

Invalid or incomplete product records can prevent automatic update
activation. See :ref:`easnfw_sensor_req_006` and
:ref:`experimental_automatic_update`.

Connectivity and Time
=====================

Acquisition readiness initially depends on EASNFW-CLOUD connectivity and
valid UTC. Registration can be delayed or denied by the network, and a valid
UTC value may remain available after connectivity is lost. The Nordic
date-time library's NTP fallback is not authenticated. See
:ref:`easnfw_cloud_req_002` and :ref:`easnfw_sensor_req_008`.

.. _limitation_ifl_rx_queue:

IFL Receive Queue
-----------------

The default IFL UART RX Chunk Queue holds 32 receive events. Its depth has
not been justified against worst-case parser scheduling delay or sustained
traffic, and a full queue causes a chunk to be dropped. Chunks can have
different lengths, so the queue depth does not imply a fixed amount of
buffered data. Although the UART uses RTS/CTS, the firmware does not control
flow based on this software queue's occupancy. If the parser remains slower
than reception, any finite queue can fill. See :ref:`easnfw_common_req_006`
and :ref:`easnfw_common_req_015`.

A burst test used nRF5340 Audio DK and nRF9151 DK verification images
(``0.1.0-official``), with IFL at 1 Mbaud and 256-byte RX buffers. In each
direction it sent sequence-numbered, CRC-checked frames for 15 seconds, with
64-byte and 1,024-byte payloads, both without and with the bounded
high-priority receiver load described under ``ifl_stress`` in
:doc:`verification`. The priority-2 load worker busy-waited for 5 ms, then
slept for 15 ms per iteration; across the loaded runs it performed 813--1,216
iterations, spending a measured 4.65--6.63 seconds in busy waits, including
interruptions. The following table reports sent frames, peak queued events
and maximum UART-callback-to-parser-dequeue delay, respectively:

.. list-table::
   :header-rows: 1
   :widths: 23 14 31 32

   * - Direction
     - Payload
     - Without added load
     - With added load
   * - EASNFW-SENSOR to EASNFW-CLOUD
     - 1,024 bytes
     - 1,186 frames; 0 events; 122 us
     - 1,186 frames; 3 events; 6,195 us
   * - EASNFW-SENSOR to EASNFW-CLOUD
     - 64 bytes
     - 13,096 frames; 0 events; 122 us
     - 13,101 frames; 2 events; 6,103 us
   * - EASNFW-CLOUD to EASNFW-SENSOR
     - 1,024 bytes
     - 1,166 frames; 0 events; 91 us
     - 1,166 frames; 2 events; 5,950 us
   * - EASNFW-CLOUD to EASNFW-SENSOR
     - 64 bytes
     - 12,812 frames; 0 events; 91 us
     - 12,816 frames; 2 events; 5,798 us

The large-frame runs delivered approximately 79.6--81.0 kB/s of payload,
excluding framing. Every sent frame was received in order with the expected
data, parser error and receive-loss counts remained zero, and neither
firmware reset. During the loaded EASNFW-CLOUD-to-EASNFW-SENSOR large-frame
run, EASNFW-SENSOR also acquired and stored a 60-second, 48 kHz audio
record. During the loaded large-frame run in the opposite direction,
EASNFW-CLOUD handled 15 connectivity-status requests, but its LTE status was
disconnected; active cellular traffic was not exercised.

The largest observed queue occupancy was 3 of 32 events, so the default was
retained for these workloads. The test frames bypass normal command handling
after parsing, and the verification instrumentation itself changes timing.
The measurements are not worst-case bounds and do not demonstrate safety
under different interrupt loads, active cellular traffic, longer bursts, or
sustained arrival rates exceeding parser service.

.. _limitation_time_source:

Timestamp Synchronization Source
--------------------------------

Records contain a UTC timestamp but do not identify the source used to
synchronize it. The source cannot be recovered from the timestamp alone,
which limits later assessment of its provenance. See
:ref:`easnfw_cloud_req_002` and :ref:`easnfw_sensor_req_007`.

.. _limitations_recovery_trial_wd:

Recovery and Trial Watchdog
===========================

The bounded reset policy depends on one NVS entry containing recent
application-triggered reset uptimes and the latest cause. An absent history is
treated as first boot, and NVS can discard a corrupted entry or expose an older
valid one after corruption. Without an independent monotonic indication,
undetected loss or rollback can allow additional automatic resets, so the
configured reset bound cannot be guaranteed in those cases. A single loss
does not by itself create an indefinite reset loop, but repeated undetected
loss or rollback while a recoverable fatal condition persists could permit
continued resets without reaching the intended limit. Reported history
read/write failures prevent the recovery reset. This residual risk is accepted
in the current design. See :ref:`easnfw_common_req_021`.

The trial watchdog depends on compatible firmware and does not prove that
signed compatibility metadata reflects actual behavior. It cannot recover
every bootloader failure and does not detect a hung confirmed application. See
:ref:`experimental_automatic_update` for the detailed watchdog constraints.

Verification Coverage
=====================

The available :ref:`special_verification_commands` cannot profile scientific
audio processing or real cloud transmission because the audio algorithm and
cloud contract remain open; see :ref:`open_item_audio_processing` and
:ref:`open_item_cloud_contract`. Isolated acquisition and storage workloads
are approximations, and shell events and background activity affect measured
power.

Board cases using simulated faults do not reproduce all electrical faults,
timing conditions or sustained overload. Native tests use simulated or
substituted dependencies and do not establish physical-device behavior.
Verification images intentionally disable automatic product acquisition and
delivery; their disposable records and simulated backend must not be treated as
evidence of product data delivery. See :doc:`verification`.
