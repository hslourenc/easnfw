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

The main functions of EASNFW are:

* acquiring soundscape (audio) data;
* acquiring environmental data, including temperature, humidity, pressure and
  volatile organic compound (VOC) levels;
* processing the acquired audio data; and
* transmitting the acquired/processed data to a cloud platform.

Product Perspective
-------------------

EASNFW is intended to integrate a distributed ecoacoustic data acquisition
infrastructure. This infrastructure is composed of a set of EASNs and a cloud
platform.

The cloud platform stores the data acquired by the sensing nodes and provides
support for visualizing and analyzing the collected data.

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

Cloud Interface
^^^^^^^^^^^^^^^

EASNFW-CLOUD communicates with the cloud using HTTPS over LTE-M through the
built-in LTE-M modem of nRF9151 to exchange data with the cloud platform.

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
     - Acquire environmental data: temperature, humidity, pressure and
       VOCs level.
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

The card appears to the firmware as disk ``SD`` and records are stored under
``/SD:/records``. The FAT format is retained for direct PC access.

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

Temperature, humidity, pressure and volatile organic compounds (VOCs), acquired
through the environmental sensor.

Payload
-------

A collection of data transmitted by EASNFW to the cloud in a single message.

.. _section_fw_images:

Firmware Images
===============

Build options provide different firmware images depending on intended usage.

Production Image
----------------

The image used for deployment. It executes all business logic automatically out
of reset, with logging and other debug-focused functionality disabled.

Development Image
-----------------

The image used for development. It is the same as the production image, but
with logging and other debug functionality enabled.

Debug Image
-----------

The image used for debugging. It is the same as the development image, but with
increased logging verbosity.

Verification Image
------------------

The image used for verification. Instead of automatically executing business
logic out of reset, it runs a shell that receives and parses commands through
UART, exposed through the USB interface of nRF5340 Audio DK, triggers specific
code paths, and returns results. Its purpose is to support tests and on-demand
data acquisition and processing for verification and experimentation.

.. _section_data_types:

Data Types
==========

Ecoacoustic Record
------------------

An ecoacoustic record is the canonical, persistent representation of one
acquisition event. It is assembled by EASNFW-SENSOR and comprises a unique
record identifier, the node and firmware identifiers, audio acquisition and
processing configuration, a processed audio track, environmental data,
quality/status flags, and timestamps indicating when acquisition began and
ended. It may also reference a locally stored raw audio track.

The record is complete only after all expected audio blocks and metadata have
been persisted and validated. Complete records are committed atomically to
mass storage and retained until the cloud platform confirms durable storage.

UART Transfer Frame
-------------------

A versioned and checksummed fragment used to transfer a complete ecoacoustic
record or another message between EASNFW-SENSOR and EASNFW-CLOUD. A record may
span multiple frames. Frames carry, at minimum, a message type, record
identifier, fragment index and count, payload length, and integrity check.

Cloud Payload
-------------

A single HTTPS request body transmitted by EASNFW-CLOUD. It contains record
data received from EASNFW-SENSOR and a transport envelope with schema version,
node identity, delivery attempt information, and relevant network metadata.
Cloud payload formatting is a transport concern and does not define the
canonical on-device ecoacoustic record format.
