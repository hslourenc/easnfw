"""Prepare the wrong-key candidate for EASNFW-SENSOR-REQ-001-TC-002."""

import candidate


def prepare(output, version, custom_image=False, log_dir=None):
    candidate.prepare("wrong-key", output, version, custom_image, log_dir=log_dir)
