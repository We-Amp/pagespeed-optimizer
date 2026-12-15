# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""The CPU throttling check's verdict (no browser needed)."""

from perfab.runner import cpu_throttle_suspect


def test_unthrottled_profile_is_never_suspect():
    assert cpu_throttle_suspect(1, None) is False
    assert cpu_throttle_suspect(1, 1.0) is False


def test_slowdown_that_took_effect_passes():
    assert cpu_throttle_suspect(4, 3.8) is False
    assert cpu_throttle_suspect(4, 2.5) is False
    assert cpu_throttle_suspect(2, 1.6) is False


def test_slowdown_that_did_not_take_effect_is_suspect():
    assert cpu_throttle_suspect(4, 1.0) is True
    assert cpu_throttle_suspect(4, 2.4) is True
    assert cpu_throttle_suspect(2, 1.1) is True


def test_missing_measurement_on_a_throttled_profile_is_suspect():
    assert cpu_throttle_suspect(4, None) is True
