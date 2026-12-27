# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Tests of load_page, with a stand-in for the browser's page.

Run: python3 -m pytest tools/common/test_page_load.py
"""

import os
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from common.page_load import load_page

NETWORK_CHANGED = "Page.goto: net::ERR_NETWORK_CHANGED at http://localhost/"


class Page:
    """Raises the given errors, one for each load, and then loads."""

    def __init__(self, *errors):
        self.errors = list(errors)
        self.loads = []

    def goto(self, url, **options):
        self.loads.append((url, options))
        if self.errors:
            raise RuntimeError(self.errors.pop(0))
        return "response"


def test_loads_at_once():
    page = Page()
    assert load_page(page, "http://localhost/", wait_until="load") == "response"
    assert page.loads == [("http://localhost/", {"wait_until": "load"})]


def test_tries_again_when_the_network_changed(capsys):
    page = Page(NETWORK_CHANGED, NETWORK_CHANGED)
    assert load_page(page, "http://localhost/") == "response"
    assert len(page.loads) == 3
    out = capsys.readouterr().out
    assert "attempt 1 of 3" in out
    assert "attempt 2 of 3" in out


def test_gives_up_after_three_loads():
    page = Page(NETWORK_CHANGED, NETWORK_CHANGED, NETWORK_CHANGED)
    with pytest.raises(RuntimeError, match="ERR_NETWORK_CHANGED"):
        load_page(page, "http://localhost/")
    assert len(page.loads) == 3


def test_another_error_fails_at_once(capsys):
    page = Page("Page.goto: net::ERR_CONNECTION_REFUSED at http://localhost/")
    with pytest.raises(RuntimeError, match="ERR_CONNECTION_REFUSED"):
        load_page(page, "http://localhost/")
    assert len(page.loads) == 1
    assert capsys.readouterr().out == ""
