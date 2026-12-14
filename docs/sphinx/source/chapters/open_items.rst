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
