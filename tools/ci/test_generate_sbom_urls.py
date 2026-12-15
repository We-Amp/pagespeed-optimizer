#!/usr/bin/env python3
# Copyright 2026 We-Amp B.V.
# SPDX-License-Identifier: Apache-2.0
"""Self-test for the download-URL reader in tools/generate-sbom.py."""

import contextlib
import importlib.util
import io
import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SPEC = importlib.util.spec_from_file_location(
    "generate_sbom", os.path.join(HERE, "..", "generate-sbom.py")
)
gen = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(gen)


def archive(name, body):
    return f'http_archive(\n    name = "{name}",\n{body}\n)\n'


def parse(text, name):
    block = gen._extract_balanced_block(text, text.rindex("http_archive(", 0, text.index(f'name = "{name}"')))
    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        url = gen.archive_download_url(name, block)
    return url, err.getvalue()


class ArchiveUrlTest(unittest.TestCase):
    def test_one_line(self):
        t = archive("a", '    urls = ["https://x/a.tgz"],')
        self.assertEqual(parse(t, "a"), ("https://x/a.tgz", ""))

    def test_one_line_two_entries_takes_first(self):
        t = archive("a", '    urls = ["https://x/a.tgz", "https://y/a.tgz"],')
        self.assertEqual(parse(t, "a")[0], "https://x/a.tgz")

    def test_multi_line_mirrors(self):
        t = archive(
            "a",
            '    urls = [\n        "https://x/a.tgz",\n        "https://y/a.tgz",\n    ],',
        )
        self.assertEqual(parse(t, "a"), ("https://x/a.tgz", ""))

    def test_trailing_comma_single_entry(self):
        t = archive("a", '    urls = [\n        "https://x/a.tgz",\n    ],')
        self.assertEqual(parse(t, "a")[0], "https://x/a.tgz")

    def test_comments_inside_list(self):
        t = archive(
            "a",
            '    urls = [\n        # primary "mirror"\n        "https://x/a.tgz",  # ok\n'
            '        # "https://no/a.tgz",\n        "https://y/a.tgz",\n    ],',
        )
        self.assertEqual(parse(t, "a")[0], "https://x/a.tgz")

    def test_comment_before_first_entry(self):
        t = archive(
            "a", '    urls = [\n        # primary\n        "https://x/a.tgz",\n    ],'
        )
        self.assertEqual(parse(t, "a")[0], "https://x/a.tgz")

    def test_hash_in_url_kept(self):
        t = archive("a", '    urls = ["https://x/a.tgz#frag"],')
        self.assertEqual(parse(t, "a")[0], "https://x/a.tgz#frag")

    def test_url_key(self):
        t = archive("a", '    url = "https://x/a.tgz",')
        self.assertEqual(parse(t, "a")[0], "https://x/a.tgz")

    def test_adjacent_archives_do_not_bleed(self):
        t = archive("a", '    urls = [\n        "https://x/a.tgz",\n    ],') + archive(
            "b", '    urls = ["https://x/b.tgz"],'
        )
        self.assertEqual(parse(t, "a")[0], "https://x/a.tgz")
        self.assertEqual(parse(t, "b")[0], "https://x/b.tgz")

    def test_no_url_key_is_silent(self):
        t = archive("a", '    sha256 = "00",')
        self.assertEqual(parse(t, "a"), ("", ""))

    def test_unparseable_urls_warns(self):
        t = archive("a", "    urls = MIRRORS,") + archive(
            "b", '    urls = ["https://x/b.tgz"],'
        )
        url, err = parse(t, "a")
        self.assertEqual(url, "")
        self.assertIn("WARNING: a:", err)
        self.assertEqual(parse(t, "b")[1], "")


if __name__ == "__main__":
    unittest.main()
