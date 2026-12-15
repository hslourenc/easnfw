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
