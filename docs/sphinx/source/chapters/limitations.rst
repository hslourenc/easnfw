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

The `DMM-4026-B-I2S-R microphone datasheet
<https://puiaudio.com/file/specs-DMM-4026-B-I2S-R.pdf>`__ does not define a
method to configure the audio bandwidth in the sensor itself, hence
configurable audio bandwidth is currently not specified nor implemented in this
project. Implementing such feature would require suitable filtering in
firmware, which may be specified as part of the audio processing algorithm
(:ref:`open_item_audio_processing`).

The datasheet lists a bandwidth of 20 Hz to 20 kHz and an 18 kHz passband at a
48 kHz sample rate. With the default 48-kHz sample rate
(``CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ``), the expected bandwidth of the
acquired audio signal is 20 Hz to 18 kHz. To measure the actual bandwidth of
the acquired signal, further validation through a controlled testbench such as
the one described in :ref:`open_item_sensor_acquisition_val` is needed.

Environmental Gas Measurement
-----------------------------

The BME688 measures the electrical resistance of a gas-sensitive element.
EASNFW-SENSOR records this resistance in ohms; it does not calculate a
concentration of volatile organic compounds (VOCs). The resistance responds
to multiple gases and is also affected by temperature and humidity, so it
cannot directly identify a gas or determine its concentration. See
:ref:`easnfw_sensor_req_004`.

An estimated VOC indicator could be obtained using a processing library such as
Bosch's BSEC, with its required sampling schedule, calibration state and
environmental inputs. Integration would require checking compatibility and
licensing, updating the recorded data and validating the estimate. The
estimates provided by BSEC are not direct measurements of total VOCs or of a
particular gas. Estimating a specific gas concentration would require
calibration and validation against known gas concentrations.

.. _limitation_acquisition_scheduling:

Acquisition Scheduling
----------------------

Periodic acquisition waits the configured inter-track interval after a
successful track, but the firmware does not guarantee a wall-clock acquisition
schedule. The exact start-to-start period depends on a number of variables:

* UTC time requests from EASNFW-SENSOR to EASNFW-CLOUD: a request is made
  before each track, and its response takes time to arrive.
* Capture operations: environmental sampling, microphone setup (warm-up
  samples) and audio capture take time before the inter-track wait begins.
* Storage operations: creating, writing and finishing the record take time,
  including time spent waiting for shared storage resources.
* Thread scheduling: the acquisition thread may not run immediately when its
  wait ends or when it becomes ready in reason of other higher-priority threads
  or interrupts.
* Firmware upgrades: new acquisitions may be blocked by firmware upgrades.

Missed intervals are not caught up. The firmware does not guarantee a
wall-clock acquisition schedule.

Unexpected EASNFW-SENSOR Resets
----------------------------------

An unexpected EASNFW-SENSOR reset was observed during a shortened-interval
natural verification run after record-validation contention was corrected.
Its cause has not been established. A subsequent normal-timing observation
completed a record without a reset or I2S error, but this does not establish
long-running reset-free operation. See :ref:`open_item_sensor_resets`.

.. _limitation_record_persistence:

Record Persistence
------------------

Record completion is indicated by a synced footer with the expected length
and CRC, rather than an atomic transition to a complete state. Validation
rejects records with a missing or incomplete footer, incorrect length or
detected corruption. This guards against most failures that leave a record
incomplete, but FAT and ``fs_sync`` do not guarantee recovery from every
power-loss or storage-device failure. Cleanup removes files identified as
invalid, but retains unsupported formats and files whose validity cannot be
established. See :ref:`easnfw_sensor_req_006`.

.. _limitation_record_id:

Record Identity
---------------

New records have a persistent random 128-bit identity. Assuming a healthy
random-number source, accidental collisions are extremely unlikely, but
global uniqueness is not guaranteed. A collision could cause the cloud
platform to mistake one record for another during deduplication. Identity
scope and collision handling are part of the cloud platform contract; see
:ref:`easnfw_sensor_req_006` and :ref:`open_item_cloud_contract`.

Records Blocking Updates
------------------------

Valid undelivered or unsupported product records and cleanup errors can
prevent automatic update activation. See :ref:`easnfw_sensor_req_006` and
:ref:`experimental_automatic_update`.

Connectivity and Time
=====================

Acquisition readiness initially depends on EASNFW-CLOUD connectivity and valid
UTC. The Nordic date-time library's NTP fallback is not authenticated. See
:ref:`easnfw_cloud_req_002` and :ref:`easnfw_sensor_req_008`.

.. _limitation_ifl_rx_queue:

IFL Receive Queue
-----------------

The default IFL UART RX Chunk Queue holds 32 receive events. Its depth has
not been justified against worst-case parser scheduling delay or sustained
traffic, and a full queue causes a chunk to be dropped. After a loss, the
parser discards partial data and resynchronizes; affected commands can be
retried, but persistent loss can exhaust retries. Chunks can have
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

The largest observed queue occupancy was 3 of 32 events. The test frames bypass
normal command handling after parsing, and the verification instrumentation
itself changes timing. The measurements are not worst-case bounds and do not
demonstrate safety under different interrupt loads, active cellular traffic,
longer bursts, or sustained arrival rates exceeding parser service.

.. _limitation_time_source:

Timestamp Synchronization Source
--------------------------------

The recorded synchronization source is best-effort. The Nordic date-time
library updates its clock before notifying the application, so a timestamp read
during synchronization can be associated with the previous source. The source
is unknown until a synchronization event is observed. See
:ref:`easnfw_cloud_req_002` and :ref:`easnfw_sensor_req_007`.

.. _limitations_recovery_trial_wd:

Recovery and Trial Watchdog
===========================

The bounded reset policy relies on reset history stored in NVS. If that history
is lost or reverts to an older value without detection, the firmware may exceed
the configured reset limit. Repeated loss or rollback could allow continued
resets while a fatal condition persists. Reported history read or write
failures prevent the recovery reset. This residual risk is accepted in the
current design: NVS is designed to tolerate interrupted writes, and the history
has an integrity check, so undetected loss or rollback is expected to be
uncommon on healthy hardware. See :ref:`easnfw_common_req_021`.

The trial watchdog depends on compatible firmware and does not prove that
signed compatibility metadata reflects actual behavior. It cannot recover every
bootloader failure and does not detect a hung confirmed application. See
:ref:`experimental_automatic_update` for the detailed watchdog constraints.

.. _limitation_gcc_analysis:

GCC Static Analysis Coverage
=============================

The optional :ref:`firmware_build_script` analysis mode covers project-owned
application/shared C sources, not SDK/generated C sources, MCUboot or TF-M.
SDK headers included by application code must still be parsed, and their
inline definitions can contribute diagnostics. A successful application
analysis does not establish that the SDK is free of defects.

Static analysis does not prove thread/interrupt synchronization or real-time
behavior, and does not replace requirement-linked tests or hardware runs.
