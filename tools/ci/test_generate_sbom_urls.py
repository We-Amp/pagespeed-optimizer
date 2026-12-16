#!/usr/bin/env python3
# Copyright 2026 We-Amp B.V.
# SPDX-License-Identifier: Apache-2.0
"""Self-test for the download-URL reader in tools/generate-sbom.py."""

import contextlib
import importlib.util
import io
import os
import sys
import tempfile
import unittest
from unittest import mock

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

    def test_url_comparison_is_not_a_key(self):
        t = archive("a", '    sha256 = "00" if url == x else "11",')
        self.assertEqual(parse(t, "a"), ("", ""))

    def test_list_plus_mirrors_takes_first(self):
        t = archive("a", '    urls = ["https://x/a.tgz"] + MIRRORS,')
        self.assertEqual(parse(t, "a")[0], "https://x/a.tgz")

    def test_unreadable_forms_raise(self):
        cases = {
            "variable": "    urls = MIRRORS,",
            "variable url": "    url = URL,",
            "concat before list": '    urls = MIRRORS + ["https://x/a.tgz"],',
            "percent": '    urls = ["https://x/%s.tgz" % V],',
            "format": '    urls = ["https://x/{}.tgz".format(V)],',
            "plus inside": '    urls = ["https://x/" + V],',
            "adjacent": '    urls = ["https://x/" "a.tgz"],',
            "adjacent multi-line": '    urls = [\n        "https://x/"\n        "a.tgz",\n    ],',
            "single quotes": "    urls = ['https://x/a.tgz'],",
            "single quote url": "    url = 'https://x/a.tgz',",
            "empty list": "    urls = [],",
            "url format": '    url = "https://x/%s" % V,',
        }
        for label, body in cases.items():
            with self.subTest(label):
                t = archive("a", body)
                with self.assertRaises(gen.UnreadableUrlError) as cm:
                    parse(t, "a")
                self.assertIn("a: http_archive has a url/urls key", str(cm.exception))

    def test_unreadable_does_not_poison_other_archives(self):
        t = archive("a", "    urls = MIRRORS,") + archive(
            "b", '    urls = ["https://x/b.tgz"],'
        )
        self.assertEqual(parse(t, "b"), ("https://x/b.tgz", ""))


class GeneratorExitTest(unittest.TestCase):
    """The generator itself exits non-zero, in every mode."""

    def run_main(self, module_text, *argv):
        name = next(iter(gen.LICENSE_MAP))
        module_text = module_text.replace("@NAME@", name)
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "MODULE.bazel")
            with open(path, "w") as f:
                f.write(module_text)
            old = gen.MODULE_BAZEL
            gen.MODULE_BAZEL = path
            err = io.StringIO()
            try:
                with mock.patch.object(sys, "argv", ["generate-sbom.py", *argv]):
                    with contextlib.redirect_stderr(err), contextlib.redirect_stdout(
                        io.StringIO()
                    ):
                        with self.assertRaises(SystemExit) as cm:
                            gen.main()
            finally:
                gen.MODULE_BAZEL = old
        return cm.exception.code, err.getvalue()

    BAD = 'http_archive(\n    name = "@NAME@",\n    urls = MIRRORS,\n)\n'

    def test_verify_fails(self):
        code, err = self.run_main(self.BAD, "--verify")
        self.assertEqual(code, 1)
        self.assertIn("ERROR: ", err)
        self.assertIn(
            "http_archive has a url/urls key the SBOM generator cannot read; "
            "write it as a literal list of strings",
            err,
        )

    def test_generate_fails_once(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "x.spdx.json")
            code, err = self.run_main(self.BAD, "--name", "n", "--output", out)
            self.assertFalse(os.path.exists(out))
        self.assertEqual(code, 1)
        self.assertEqual(err.count("ERROR: "), 1)


if __name__ == "__main__":
    unittest.main()
