# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")

# POSIX compatibility layer (cross-platform open/write/close/rename/unlink)
cc_library(
    name = "posix_compat",
    hdrs = ["posix_compat.h"],
    visibility = ["//:internal"],
)

# Atomic file writer (write-to-temp + fsync + rename)
cc_library(
    name = "atomic_file_writer",
    srcs = ["atomic_file_writer.cc"],
    hdrs = ["atomic_file_writer.h"],
    visibility = ["//:internal"],
    deps = [":posix_compat"],
)

# Whether a request hostname, put after "scheme://", is exactly that URL's
# authority (an allowlist, no dependencies): shared by the nginx module's host
# vouch and the worker's notification intake.
cc_library(
    name = "authority_host",
    srcs = ["authority_host.cc"],
    hdrs = ["authority_host.h"],
    visibility = ["//:internal"],
)

# URL parsing and resolution as browsers do it (ResolveUrl, UrlHostname),
# on the ada WHATWG URL parser.
cc_library(
    name = "url_util",
    srcs = ["url_util.cc"],
    hdrs = ["url_util.h"],
    visibility = ["//:internal"],
    deps = ["@ada"],
)

# Fuzz harness for ResolveUrl and the other url_util functions (they run on
# untrusted references from pages and stylesheets). Mirror of
# //lib/cache:html_cache_policy_fuzz. DEFAULT-OFF via the `manual` tag:
# excluded from every `//...` wildcard.
#   bazel run -c opt --config=asan //lib/base:url_util_fuzz -- FILE...
# For coverage-guided mode, add -DURL_UTIL_LIBFUZZER + -fsanitize=fuzzer
# (see the file header).
cc_binary(
    name = "url_util_fuzz",
    srcs = [
        "url_util_fuzz.cc",
        "url_util_fuzz.h",
    ],
    tags = ["manual"],
    visibility = ["//:internal"],
    deps = [":url_util"],
)

# The same harness without an entry point, for the seed-replay test.
cc_library(
    name = "url_util_fuzz_harness",
    testonly = True,
    srcs = ["url_util_fuzz.cc"],
    hdrs = ["url_util_fuzz.h"],
    local_defines = ["URL_UTIL_FUZZ_NO_MAIN"],
    visibility = ["//:internal"],
    deps = [":url_util"],
)

# Basic types and macros
cc_library(
    name = "basictypes",
    hdrs = ["basictypes.h"],
    visibility = ["//:internal"],
)

# Scoped pointer compatibility (maps to std::unique_ptr)
cc_library(
    name = "scoped_ptr",
    hdrs = ["scoped_ptr.h"],
    visibility = ["//:internal"],
)

# Printf format string annotations
cc_library(
    name = "printf_format",
    hdrs = ["printf_format.h"],
    visibility = ["//:internal"],
)

# Intrusive singly-linked list
cc_library(
    name = "inline_slist",
    hdrs = ["inline_slist.h"],
    visibility = ["//:internal"],
)

# String utilities - unique functions beyond C++23 and abseil
cc_library(
    name = "string_util",
    srcs = ["string_util.cc"],
    hdrs = ["string_util.h"],
    visibility = ["//:internal"],
)

# Message handler interface
cc_library(
    name = "message_handler",
    srcs = ["message_handler.cc"],
    hdrs = ["message_handler.h"],
    visibility = ["//:internal"],
)

# Keeps the last warning or error, for an operation that returns only a code
cc_library(
    name = "last_problem_handler",
    hdrs = ["last_problem_handler.h"],
    visibility = ["//:internal"],
    deps = [":message_handler"],
)

# JSON structured message handler
cc_library(
    name = "json_message_handler",
    srcs = ["json_message_handler.cc"],
    hdrs = ["json_message_handler.h"],
    visibility = ["//:internal"],
    deps = [
        ":message_handler",
        ":string_util",
    ],
)

# Tee message handler - delegates + callback
cc_library(
    name = "tee_message_handler",
    srcs = ["tee_message_handler.cc"],
    hdrs = ["tee_message_handler.h"],
    visibility = ["//:internal"],
    deps = [":message_handler"],
)

# Arena memory allocator
cc_library(
    name = "arena",
    hdrs = ["arena.h"],
    visibility = ["//:internal"],
)

# Writer interface for output streams
cc_library(
    name = "writer",
    srcs = ["writer.cc"],
    hdrs = ["writer.h"],
    visibility = ["//:internal"],
)

# String writer implementation
cc_library(
    name = "string_writer",
    srcs = ["string_writer.cc"],
    hdrs = ["string_writer.h"],
    visibility = ["//:internal"],
    deps = [":writer"],
)

# Null writer (discards output)
cc_library(
    name = "null_writer",
    srcs = ["null_writer.cc"],
    hdrs = ["null_writer.h"],
    visibility = ["//:internal"],
    deps = [":writer"],
)

# Atom: Interned string representation
cc_library(
    name = "atom",
    hdrs = ["atom.h"],
    visibility = ["//:internal"],
)

# Symbol table: String interning
cc_library(
    name = "symbol_table",
    srcs = ["symbol_table.cc"],
    hdrs = ["symbol_table.h"],
    visibility = ["//:internal"],
    deps = [
        ":atom",
        ":basictypes",
    ],
)

# Combined base library for convenience
cc_library(
    name = "base",
    visibility = ["//:internal"],
    deps = [
        ":arena",
        ":atom",
        ":atomic_file_writer",
        ":basictypes",
        ":inline_slist",
        ":json_message_handler",
        ":message_handler",
        ":null_writer",
        ":posix_compat",
        ":printf_format",
        ":scoped_ptr",
        ":string_util",
        ":string_writer",
        ":symbol_table",
        ":writer",
    ],
)
