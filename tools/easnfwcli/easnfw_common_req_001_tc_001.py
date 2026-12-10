"""Prepare the unsigned candidate for EASNFW-COMMON-REQ-001-TC-001."""

import candidate


def prepare(output, version, custom_image=False, log_dir=None):
    candidate.prepare("unsigned", output, version, custom_image, log_dir=log_dir)
