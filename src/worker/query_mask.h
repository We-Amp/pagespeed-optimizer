// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_WORKER_QUERY_MASK_H_
#define PAGESPEED_SRC_WORKER_QUERY_MASK_H_

#include <string>
#include <string_view>

#include "absl/strings/ascii.h"

namespace pagespeed {

// What stands in the place of a query value in a masked URL.
inline constexpr std::string_view kMaskedQueryValue = "***";

// The length of the "name=" that MaskQueryValues may show of one part of a
// query, or 0 when the part is not clearly a name and a value.
inline size_t ShownQueryNameLength(std::string_view part) {
  constexpr size_t kMaxNameLength = 32;
  const size_t equals = part.find('=');
  if (equals == std::string_view::npos || equals == 0 ||
      equals > kMaxNameLength) {
    return 0;
  }
  // "abc=" and "abc==" may be one value that ends in padding.
  if (equals + 1 == part.size() || part[equals + 1] == '=') return 0;
  if (!absl::ascii_isalpha(static_cast<unsigned char>(part[0])) &&
      part[0] != '_') {
    return 0;
  }
  constexpr std::string_view kOtherNameChars = "_-.~[]";
  for (const char c : part.substr(0, equals)) {
    if (!absl::ascii_isalnum(static_cast<unsigned char>(c)) &&
        kOtherNameChars.find(c) == std::string_view::npos) {
      return 0;
    }
  }
  return equals + 1;
}

// `url` for a reader without the API token: every part of the query, split at
// '&' and ';', is replaced by kMaskedQueryValue.  The name of a parameter stays
// when the part is clearly a name and a value; in doubt the whole part is
// replaced.  The path stays.  Identity for a URL without a query.
//
// For display only.  A masked URL names no cache entry.
inline std::string MaskQueryValues(std::string_view url) {
  const size_t query = url.find('?');
  if (query == std::string_view::npos) return std::string(url);
  std::string out(url.substr(0, query + 1));
  std::string_view rest = url.substr(query + 1);
  while (!rest.empty()) {
    const size_t end = rest.find_first_of("&;");
    const std::string_view part = rest.substr(0, end);
    if (!part.empty()) {
      out.append(part.substr(0, ShownQueryNameLength(part)));
      out.append(kMaskedQueryValue);
    }
    if (end == std::string_view::npos) break;
    out.push_back(rest[end]);
    rest.remove_prefix(end + 1);
  }
  return out;
}

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_WORKER_QUERY_MASK_H_
