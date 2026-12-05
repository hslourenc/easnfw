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

The expectation for the implementation of this requirement's test cases is that
the images used as candidate images for firmware upgrade will be pre-created
images with known versions to allow EASNFW-CLI to compare expected versus
actual versions and determine the results of the test cases. With that purpose,
those images are created with the following values for the different version
information fields of the application-root ``VERSION`` file:

.. code-block::

   VERSION_MAJOR = 1
   VERSION_MINOR = 2
   PATCHLEVEL = 3
   VERSION_TWEAK = 4
   EXTRAVERSION = mcubootreq001

This should yield an ``APP_VERSION_STRING`` value of ``1.2.3-mcubootreq001``.

See `Application version management`_ for more information on application
versioning.

.. _Application version management: https://docs.zephyrproject.org/4.4.2/build/version/index.html

* :ref:`mcuboot_verif_req001_tc001`
* :ref:`mcuboot_verif_req001_tc002`
* :ref:`mcuboot_verif_req001_tc003`
* :ref:`mcuboot_verif_req001_tc004`
* :ref:`mcuboot_verif_req001_tc005`
* :ref:`mcuboot_verif_req001_tc006`
* :ref:`mcuboot_verif_req001_tc007`
* :ref:`mcuboot_verif_req001_tc008`
