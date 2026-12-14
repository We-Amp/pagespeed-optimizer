#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Entry point: python3 tools/perf-ab/perf_ab.py {run,analyze} ...

See README.md in this directory.
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from perfab.cli import main

if __name__ == "__main__":
    sys.exit(main())
