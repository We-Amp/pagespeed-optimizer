# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Page load for the browser tests."""

# Chromium drops a load that is under way when a network interface of the
# machine comes or goes. That says nothing about the page.
NETWORK_CHANGED = "net::ERR_NETWORK_CHANGED"
LOAD_ATTEMPTS = 3


def load_page(page, url: str, **options):
    """page.goto(url, **options), tried again when the network changed.

    Any other error, and the third one of this kind, is raised as it is.
    """
    for attempt in range(1, LOAD_ATTEMPTS + 1):
        try:
            return page.goto(url, **options)
        except Exception as error:
            if NETWORK_CHANGED not in str(error) or attempt == LOAD_ATTEMPTS:
                raise
            print(
                f"load_page: {NETWORK_CHANGED} for {url}, "
                f"attempt {attempt} of {LOAD_ATTEMPTS}; trying again"
            )
