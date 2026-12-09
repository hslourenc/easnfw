"""Prepare the damaged candidate for EASNFW-SENSOR-REQ-001-TC-003."""

import candidate


def prepare(output, version, custom_image=False, log_dir=None):
    candidate.prepare("bad-magic", output, version, custom_image, log_dir=log_dir)
