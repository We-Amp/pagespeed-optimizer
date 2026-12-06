// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - URL utility functions

#include "lib/base/url_util.h"

#include <string>
#include <string_view>
#include <vector>

namespace pagespeed {

namespace {

bool IsAsciiAlpha(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool IsAsciiDigit(char c) { return c >= '0' && c <= '9'; }

char AsciiLower(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool EqualsIgnoreAsciiCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (AsciiLower(a[i]) != AsciiLower(b[i])) return false;
  }
  return true;
}

// Where the path of `url` starts (its first '/'), with `rooted` set when ".."
// may not go above it (it is the host's root, or a root-relative path's).
// npos when `url` has no path to normalize.
size_t PathStart(std::string_view url, bool* rooted) {
  *rooted = true;
  size_t authority = std::string_view::npos;
  size_t after_scheme = 0;
  if (UrlHasScheme(url)) {
    after_scheme = UrlScheme(url).size() + 1;
    if (url.substr(after_scheme).starts_with("//")) {
      authority = after_scheme + 2;
    }
  } else if (url.starts_with("//")) {
    authority = 2;
  }
  if (authority != std::string_view::npos) {
    const size_t path = url.find_first_of("/?#", authority);
    if (path == std::string_view::npos || url[path] != '/') {
      return std::string_view::npos;
    }
    return path;
  }
  if (after_scheme < url.size() && url[after_scheme] == '/') {
    return after_scheme;
  }
  // A path without a root: its first segment stays as it is.
  *rooted = false;
  const size_t slash = url.find_first_of("/?#", after_scheme);
  if (slash == std::string_view::npos || url[slash] != '/') {
    return std::string_view::npos;
  }
  return slash;
}

// A single-dot path segment as the URL parser reads it: "." or "%2e".
bool IsSingleDotSegment(std::string_view segment) {
  return segment == "." || EqualsIgnoreAsciiCase(segment, "%2e");
}

// A double-dot path segment: "..", ".%2e", "%2e." or "%2e%2e".
bool IsDoubleDotSegment(std::string_view segment) {
  return segment == ".." || EqualsIgnoreAsciiCase(segment, ".%2e") ||
         EqualsIgnoreAsciiCase(segment, "%2e.") ||
         EqualsIgnoreAsciiCase(segment, "%2e%2e");
}

}  // namespace

std::string RemoveUrlDotSegments(std::string_view url) {
  bool rooted = true;
  const size_t start = PathStart(url, &rooted);
  if (start == std::string_view::npos) return std::string(url);
  size_t end = url.find_first_of("?#", start);
  if (end == std::string_view::npos) end = url.size();

  std::vector<std::string_view> segments;
  size_t pos = start + 1;
  for (;;) {
    size_t next = url.find('/', pos);
    if (next == std::string_view::npos || next > end) next = end;
    const std::string_view segment = url.substr(pos, next - pos);
    const bool last = next == end;
    if (IsDoubleDotSegment(segment)) {
      if (!segments.empty() &&
          (rooted || !IsDoubleDotSegment(segments.back()))) {
        segments.pop_back();
      } else if (!rooted) {
        segments.push_back(segment);  // above the first segment: kept
      }
      if (last) segments.emplace_back();
    } else if (IsSingleDotSegment(segment)) {
      if (last) segments.emplace_back();
    } else {
      segments.push_back(segment);
    }
    if (last) break;
    pos = next + 1;
  }

  std::string result(url.substr(0, start));
  result.reserve(url.size());
  if (segments.empty()) result.push_back('/');
  for (std::string_view segment : segments) {
    result.push_back('/');
    result.append(segment);
  }
  result.append(url.substr(end));
  return result;
}

bool UrlSchemeIsSpecial(std::string_view scheme) {
  for (std::string_view special :
       {"http", "https", "ws", "wss", "ftp", "file"}) {
    if (EqualsIgnoreAsciiCase(scheme, special)) return true;
  }
  return false;
}

std::string_view UrlDirectory(std::string_view url) {
  // Strip query string and fragment.
  size_t q = url.find('?');
  if (q != std::string_view::npos) url = url.substr(0, q);
  q = url.find('#');
  if (q != std::string_view::npos) url = url.substr(0, q);

  size_t last_slash = url.rfind('/');
  if (last_slash == std::string_view::npos) return {};
  return url.substr(0, last_slash + 1);
}

bool UrlHasScheme(std::string_view url) {
  if (url.empty() || !IsAsciiAlpha(url[0])) return false;
  for (size_t i = 1; i < url.size(); ++i) {
    const char c = url[i];
    if (c == ':') return true;
    if (!IsAsciiAlpha(c) && !IsAsciiDigit(c) && c != '+' && c != '-' &&
        c != '.') {
      return false;
    }
  }
  return false;
}

std::string_view UrlScheme(std::string_view url) {
  if (!UrlHasScheme(url)) return {};
  return url.substr(0, url.find(':'));
}

std::string CleanUrlReference(std::string_view reference,
                              std::string_view base_scheme) {
  // Leading and trailing C0 control or space.
  while (!reference.empty() &&
         static_cast<unsigned char>(reference.front()) <= 0x20) {
    reference.remove_prefix(1);
  }
  while (!reference.empty() &&
         static_cast<unsigned char>(reference.back()) <= 0x20) {
    reference.remove_suffix(1);
  }
  std::string result;
  result.reserve(reference.size());
  for (char c : reference) {
    if (c != '\t' && c != '\n' && c != '\r') result.push_back(c);
  }
  const std::string_view scheme =
      UrlHasScheme(result) ? UrlScheme(result) : base_scheme;
  if (scheme.empty() || UrlSchemeIsSpecial(scheme)) {
    // In a special URL a '\' before the query is a '/'; in the query and the
    // fragment it is itself.
    const size_t end = result.find_first_of("?#");
    for (size_t i = 0; i < result.size() && i < end; ++i) {
      if (result[i] == '\\') result[i] = '/';
    }
  }
  return result;
}

std::string ResolvePath(std::string_view base_dir, std::string_view relative) {
  if (relative.empty()) return std::string(base_dir);

  // A URL with a scheme, a root- or a protocol-relative path: as it is.
  if (relative[0] == '/' || UrlHasScheme(relative)) {
    return std::string(relative);
  }

  std::string result(base_dir);
  result.append(relative);
  return RemoveUrlDotSegments(result);
}

std::string_view UrlHostname(std::string_view url) {
  // Only a URL that starts with "scheme://" has a host.
  if (!UrlHasScheme(url)) return {};
  const size_t scheme_end = UrlScheme(url).size();
  if (url.substr(scheme_end).substr(0, 3) != "://") return {};

  // Host starts after "://".
  size_t host_start = scheme_end + 3;
  if (host_start >= url.size()) return {};

  // Host ends at next '/', '?', '#', or end of string.
  size_t host_end = url.find_first_of("/?#", host_start);
  if (host_end == std::string_view::npos) host_end = url.size();

  // Strip userinfo (user:pass@) if present.
  size_t at = url.find('@', host_start);
  if (at != std::string_view::npos && at < host_end) {
    host_start = at + 1;
  }

  return url.substr(host_start, host_end - host_start);
}

}  // namespace pagespeed
