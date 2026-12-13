// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/nginx/request_path_gate.h"

namespace pagespeed {
namespace {

// The value of an uppercase hex digit, or -1.  Lowercase digits are not
// accepted: the cache key spells escapes in uppercase.
int UpperHexDigitValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// The bytes a browser always sends percent-encoded in a path (the WHATWG
// path percent-encode set, apart from the space, '#' and '?', which cannot
// appear raw in a path).  Their escapes are the canonical spelling and get a
// key; the same byte sent raw does not, so the two never share one.
bool BrowserEscapesInPath(int byte) {
  return byte == '"' || byte == '<' || byte == '>' || byte == '`' ||
         byte == '{' || byte == '}';
}

}  // namespace

std::optional<std::string> RequestTargetKeyUrl(std::string_view raw_target,
                                               bool merge_slashes) {
  if (raw_target.empty() || raw_target.front() != '/' ||
      raw_target.find('#') != std::string_view::npos) {
    return std::nullopt;
  }
  // A space or control byte is never part of a request target nginx accepts;
  // refusing it here also keeps every client key free of the space that
  // starts the rewritten-target key parameter.
  for (char c : raw_target) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte <= 0x20 || byte == 0x7F) {
      return std::nullopt;
    }
  }
  std::string_view raw_path = raw_target;
  std::string_view query;
  const size_t question = raw_target.find('?');
  if (question != std::string_view::npos) {
    raw_path = raw_target.substr(0, question);
    query = raw_target.substr(question + 1);
  }

  std::string key;
  key.reserve(raw_target.size());
  // Start of the current segment in `key` (just after its '/').
  size_t segment_start = 0;
  for (size_t i = 0; i <= raw_path.size(); ++i) {
    // A segment ends at a '/' or at the end of the path; only a literal '/'
    // separates segments (an escaped one has no key, below).
    if (i == raw_path.size() || raw_path[i] == '/') {
      if (i > 0) {
        const std::string_view segment =
            std::string_view(key).substr(segment_start);
        if (segment == "." || segment == "..") {
          return std::nullopt;
        }
        if (segment.empty() && merge_slashes && i < raw_path.size()) {
          return std::nullopt;
        }
      }
      if (i == raw_path.size()) {
        break;
      }
      key.push_back('/');
      segment_start = key.size();
      continue;
    }
    char c = raw_path[i];
    if (BrowserEscapesInPath(static_cast<unsigned char>(c))) {
      return std::nullopt;
    }
    if (c == '%') {
      if (i + 2 >= raw_path.size()) {
        return std::nullopt;
      }
      const int hi = UpperHexDigitValue(raw_path[i + 1]);
      const int lo = UpperHexDigitValue(raw_path[i + 2]);
      if (hi < 0 || lo < 0) {
        return std::nullopt;
      }
      const int byte = (hi << 4) | lo;
      if (byte != 0x20 && byte < 0x80 && !BrowserEscapesInPath(byte)) {
        return std::nullopt;
      }
      c = static_cast<char>(byte);
      i += 2;
    }
    key.push_back(c);
  }

  if (!query.empty()) {
    key.push_back('?');
    key.append(query);
  }
  return key;
}

}  // namespace pagespeed
