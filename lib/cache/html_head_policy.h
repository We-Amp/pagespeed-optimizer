// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#ifndef PAGESPEED_LIB_CACHE_HTML_HEAD_POLICY_H_
#define PAGESPEED_LIB_CACHE_HTML_HEAD_POLICY_H_

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace pagespeed {

// Does an HTML page state a Content-Security-Policy with a nonce in a <meta>
// element?  Such a page is made for one response, like a page that sends the
// policy as a header (headers_sidecar.h), so no shared cache may keep it.
//
// One check for every path that stores HTML.  It answers with a named verdict
// and refuses nothing itself: the caller decides, and anything but kNone means
// "do not store".
enum class HeadPolicyVerdict : uint8_t {
  kNone = 0,         // the head was read and has no such policy
  kNonceInMeta = 1,  // a <meta> policy with a nonce
  kHeadUnread = 2,   // the bytes ran out before the head ended
};

// "none", "nonce_csp" or "head_unread".
std::string_view HeadPolicyVerdictName(HeadPolicyVerdict verdict);

// How much of a page is read at most.  A page whose head is longer gets
// kHeadUnread.
inline constexpr size_t kHeadPolicyScanBytes = size_t{1024} * 1024;

// `body_prefix` is the start of the page and `body_bytes` the size of the whole
// page.  Pass the whole body, or at least its first kHeadPolicyScanBytes.
//
// Browsers apply a <meta> policy only inside the head, so reading stops where
// an HTML parser ends the head: at text, at <body>, at </body> or </html>, or
// at any element that cannot stand in a head.  `</head>` does not end it: a
// <meta> between </head> and the body still goes into the head.  Comments,
// scripts, styles and titles are skipped the way a parser skips them, so a
// policy written inside one does not count.  Inside <template> and <noscript>
// a policy counts although not every browser setting applies it.
//
// Linear in the bytes read.  Copies only a page in UTF-16.
HeadPolicyVerdict ClassifyHeadPolicy(std::string_view body_prefix,
                                     uint64_t body_bytes);

}  // namespace pagespeed

#endif  // PAGESPEED_LIB_CACHE_HTML_HEAD_POLICY_H_
