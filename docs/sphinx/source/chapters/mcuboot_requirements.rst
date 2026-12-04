********************
mcuboot Requirements
********************

mcuboot is included in both EASNFW-SENSOR and EASNFW-CLOUD, and its
requirements are common to both its instances.

See `mcuboot docs`_ for more information on how mcuboot works.

.. _mcuboot docs: https://docs.mcuboot.com/design.html

FUOTA Requirements
==================

MCUBOOT-REQ-001
---------------

Requirement Statement
^^^^^^^^^^^^^^^^^^^^^

After a reset, if there is a pending firmware upgrade request in the image-slot
trailer, mcuboot shall validate the candidate image. If the candidate image
fails validation, mcuboot shall reject the candidate image and boot the
existing primary-slot image.

Verification
^^^^^^^^^^^^

* :ref:`mcuboot_verif_req001_tc001`
* :ref:`mcuboot_verif_req001_tc002`
* :ref:`mcuboot_verif_req001_tc003`
* :ref:`mcuboot_verif_req001_tc004`
