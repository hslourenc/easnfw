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
