// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/* The public header compiled as C (C11, pedantic, warnings as errors), the
 * language floor the header states: a C embedder that includes it must
 * build. It checks a few layouts with C's own tools, so a header that is
 * only valid C++ fails here. */

#include <stddef.h>

#include "lib/pagespeed/pagespeed.h"

_Static_assert(offsetof(ps_html_serve_request_t, markdown_encoding) ==
                   offsetof(ps_html_serve_request_t, reserved),
               "markdown_encoding and reserved are one word");
_Static_assert(sizeof(size_t) != 8 || sizeof(ps_html_serve_request_t) == 96,
               "the serve request is 96 bytes on 64-bit targets");
_Static_assert(sizeof(size_t) != 8 || sizeof(ps_html_stored_facts_t) == 120,
               "the stored facts are 120 bytes on 64-bit targets");
_Static_assert(sizeof(size_t) != 8 || sizeof(ps_html_serve_verdict_t) == 80,
               "the serve verdict is 80 bytes on 64-bit targets");
_Static_assert(offsetof(ps_html_serve_verdict_t, stale_s) + sizeof(uint32_t) ==
                   sizeof(ps_html_serve_verdict_t),
               "the verdict has no implicit tail padding");
_Static_assert(offsetof(ps_html_stored_facts_t, reserved_1_18) +
                       sizeof(uint32_t) ==
                   sizeof(ps_html_stored_facts_t),
               "the facts have no implicit tail padding");

int main(void) {
  ps_html_serve_request_t request = {0};
  request.markdown_encoding = PS_MARKDOWN_ENCODING_BR;
  return request.reserved == PS_MARKDOWN_ENCODING_BR ? 0 : 1;
}
