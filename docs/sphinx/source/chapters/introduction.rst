************
Introduction
************

Purpose
=======

The purpose of this document is to specify the requirements, architecture and
implementation details of the software product designated as Ecoacoustic
Sensing Node Firmware (EASNFW), which controls the hardware of a device
designated as Ecoacoustic Sensing Node (EASN).

Product Overview
================

Product Functions
-----------------

The intended product functions of EASNFW are:

* acquiring soundscape (audio) data;
* acquiring environmental measurements, including temperature, humidity,
  pressure and gas resistance (not VOC concentration);
* processing the acquired audio data; and
* transmitting the acquired and processed data to a cloud platform. The
  cloud-platform contract is tracked in :doc:`open_items`; verification
  builds use a simulated backend to exercise firmware paths without a live
  service. See :doc:`verification`.

Product Perspective
-------------------

EASNFW is intended to integrate a distributed ecoacoustic data acquisition
infrastructure. This infrastructure is composed of a set of EASNs and a cloud
platform.

The intended cloud platform stores data acquired by the sensing nodes and
provides support for visualizing and analyzing the collected data.

The hardware of EASN is based on the development kits nRF5340 Audio DK and
nRF9151 SMA DK from Nordic Semiconductor.

EASNFW is subdivided into two firmware components:

* *EASNFW-SENSOR* runs on the nRF5340 system on chip (SoC) of the nRF5340 Audio
  DK and is mainly responsible for acquiring audio and environmental data
  through the system sensors and processing the acquired audio data.
* *EASNFW-CLOUD* runs on the nRF9151 system in package (SiP) of the nRF9151 SMA
  DK and is mainly responsible for transmitting the acquired and processed data
  to the cloud.

EASNFW-SENSOR and EASNFW-CLOUD communicate over UART using a custom protocol
designated as Inter-Firmware Link (IFL).

Product Interfaces
------------------

Intended Cloud Interface
^^^^^^^^^^^^^^^^^^^^^^^^

The intended product interface uses HTTPS over LTE-M through the built-in
LTE-M modem of nRF9151. The cloud-platform contract is tracked in
:doc:`open_items`. Verification builds substitute an in-memory simulated
backend; this verifies firmware behavior against simulated responses but does
not demonstrate real-platform interoperability or durable storage. See
:doc:`verification`.

Logging Interfaces
^^^^^^^^^^^^^^^^^^

Both EASNFW-SENSOR and EASNFW-CLOUD deliver their logs through UART channels
exposed through the USB interfaces of their respective hardware.

Shell Interface
^^^^^^^^^^^^^^^

On verification builds of EASNFW-SENSOR, it exposes a shell through the same
UART channel used for logging on other types of builds. The shell implements
commands to support verification, debugging, on-demand data acquisition and
processing, and experimentation in general. EASNFW-SENSOR's logs are routed
to the shell backend when the shell is enabled.

System Architecture
===================

Figure :numref:`diagram_sys_arch` provides an overview of the system
architecture, showing the main blocks that build the system as well as how they
connect to each other and to external elements. Table
:numref:`table_sys_blocks` provides more detail on the main blocks that EASNFW
interacts with.

.. _diagram_sys_arch:

.. uml:: ../diagrams/sys_arch.puml
   :caption: System architecture overview

.. _table_sys_blocks:

.. list-table:: System blocks
   :header-rows: 1

   * - Block name
     - Part number
     - Connectivity
     - Built-in to the development kits
     - Responsible firmware component
     - Purpose
   * - Audio sensor
     - PUI Audio DMM-4026-B-I2S-R
     - I2S (initial baseline)
     - No
     - EASNFW-SENSOR
     - Acquire audio data.
   * - Environmental sensor
     - BME688
     - I2C
     - No
     - EASNFW-SENSOR
     - Acquire temperature, humidity, pressure and gas resistance. Gas
       resistance is not a VOC concentration.
   * - Mass storage
     - microSD card
     - SPI
     - Yes (SD card holder built-in to the nRF5340 Audio DK)
     - EASNFW-SENSOR
     - Store and persist ecoacoustic data.
   * - Non-volatile storage (NVS)
     - Internal nRF5340 flash
     - Memory-mapped
     - Yes
     - EASNFW-SENSOR
     - Store and persist miscellaneous data, such as details about a failure
       that led to a reset.

Hardware Connections
====================

Audio and Environmental Sensors
-------------------------------

The DMM-4026 microphone is connected to the nRF5340 Audio DK P10 external
codec header. The firmware selects the external I2S pins by driving the
board's codec-select signal high; the CS47L63 codec is not used.

.. list-table:: DMM-4026-B-I2S-R to nRF5340 Audio DK
   :header-rows: 1
   :widths: 22 40 38

   * - Microphone pin
     - Audio DK connection
     - Comments
   * - 3, VDD
     - 1.8 V or 3.3 V supply
     - Keep within microphone and DK I/O limits.
   * - 4, GND
     - GND
     - Common ground.
   * - 6, SCK/BCLK
     - P10 BCLK, P0.14
     - 3.072 MHz at 48 kHz sampling.
   * - 5, WS/LRCLK
     - P10 FSYNC, P0.16
     - 48 kHz frame clock.
   * - 7, SD
     - P10 DOUT, P0.15
     - Microphone output to nRF5340 I2S SDIN.
   * - 1, L/R
     - GND
     - Select the left channel slot.
   * - 2, CONFIG
     - GND
     - Normal single-microphone mode.

.. attention::

   Do not hot-plug the microphone while the board is powered. The microphone
   signal voltage must not exceed the Audio DK I/O supply.

The external BME688-compatible sensor uses I2C1: SDA is P1.02 and SCL is P1.03.
Its configured address is ``0x76``. Sensor power and ground must be wired to
the compatible nRF5340 Audio DK supply and common ground.

Mass Storage
------------

The nRF5340 Audio DK built-in microSD holder is connected through SPI4:

.. list-table:: Audio DK microSD interface
   :header-rows: 1
   :widths: 28 32 40

   * - Signal
     - SoC pin
     - Description
   * - SCK
     - P0.08
     - SPI clock.
   * - MOSI
     - P0.09
     - Controller output, card input.
   * - MISO
     - P0.10
     - Card output, controller input.
   * - CS
     - P0.11
     - Chip select for the SD slot.

The card appears to the firmware as disk ``SD`` and uses separate directories
for product and verification data:

* product records are stored under ``/SD:/EASNFW``;
* verification records are stored under ``/SD:/EASNTST``.

Verification records are disposable and must not be mixed with product
records. The FAT format is retained for direct PC access; see
:ref:`record_storage_objects` for the record format and cleanup behavior.

Definitions
===========

Audio track
-----------

An ordered collection of audio samples captured sequentially over a continuous
period of time.

Audio processing algorithm
---------------------------

The algorithm used to process recorded audio tracks.

Processed audio track
---------------------

The output, or collection of outputs, produced by the audio processing
algorithm for a given audio track.

Environmental data
------------------

Temperature, relative humidity, pressure and gas resistance, acquired through
the environmental sensor. EASNFW does not convert gas resistance into a VOC
concentration.

Payload
-------

An intended collection of data for transmission by EASNFW to the cloud in a
single message.

.. _section_fw_images:

Firmware Images
===============

The image choices differ between firmware components. EASNFW-SENSOR supports
production, development, debug and verification images. EASNFW-CLOUD has a
normal non-verification build and an optional verification build; it does not
have the same four named image configurations.

Production Image
----------------

The EASNFW-SENSOR image intended for deployment. It runs the normal application
flow and disables Zephyr logging.

Development Image
-----------------

The default EASNFW-SENSOR image. It runs the normal application flow with
logging enabled at the configured default level.

Debug Image
-----------

The EASNFW-SENSOR development image with increased logging verbosity.

Verification Image
------------------

The EASNFW-SENSOR image used for interactive verification. It exposes
EASNFW-SENSOR-SHELL over the nRF5340 Audio DK USB serial interface rather than
starting the normal automatic acquisition flow. EASNFW-CLOUD verification
builds enable instrumentation and simulated services; they do not expose this
shell.

.. _section_data_types:

Data Types
==========

Ecoacoustic Record
------------------

An ecoacoustic record is EASNFW-SENSOR's persistent representation of one
acquisition. The current record contains a local identifier, sample rate, one
UTC timestamp, environmental measurements and PCM16 audio. Versions 2 and 3
have a persistent random identity; version 3 also records configuration,
processing and best-effort time-source metadata. See
:ref:`record_storage_objects` for the implemented format and limitations.

The record is considered complete only after the expected audio blocks and
metadata have been written and the commit footer and CRC validate. Records are
written incrementally, so an interrupted write can leave a recognized
incomplete file. The intended delivery policy retains complete product records
until the cloud platform confirms durable storage.

UART Transfer Frame
-------------------

A checksummed, COBS-delimited frame carrying a command, acknowledgement or
response between EASNFW-SENSOR and EASNFW-CLOUD. A large ecoacoustic record may
span multiple frames. See :ref:`ifl_wire_format` for the frame format.

Cloud Payload
-------------

The intended transport representation for sending record data to a cloud
service. It is expected to contain record data received from EASNFW-SENSOR and
a transport envelope with schema version, node identity, delivery attempt
information, and relevant network metadata. This is a design-level data type,
not a description of a currently implemented HTTPS request. Cloud payload
formatting is a transport concern and does not define the canonical on-device
ecoacoustic record format.
