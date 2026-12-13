// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "lib/base/authority_host.h"

namespace pagespeed {

namespace {

bool IsAlpha(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool IsDigit(char c) { return c >= '0' && c <= '9'; }

bool IsHexDigit(char c) {
  return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool IsRegNameByte(char c) {
  return IsAlpha(c) || IsDigit(c) || c == '-' || c == '.' || c == '_';
}

bool IsIpLiteralByte(char c) { return IsHexDigit(c) || c == ':' || c == '.'; }

}  // namespace

bool HostnameIsAuthority(std::string_view hostname) {
  size_t i = 0;
  if (!hostname.empty() && hostname.front() == '[') {
    i = 1;
    while (i < hostname.size() && IsIpLiteralByte(hostname[i])) ++i;
    if (i == 1 || i >= hostname.size() || hostname[i] != ']') return false;
    ++i;
  } else {
    while (i < hostname.size() && IsRegNameByte(hostname[i])) ++i;
    if (i == 0) return false;
  }
  if (i == hostname.size()) return true;
  if (hostname[i] != ':') return false;
  const std::string_view port = hostname.substr(i + 1);
  if (port.empty() || port.size() > 5) return false;
  for (char c : port) {
    if (!IsDigit(c)) return false;
  }
  return true;
}

std::optional<std::string> ComposeOrigin(std::string_view scheme,
                                         std::string_view hostname) {
  if (scheme.empty() || !IsAlpha(scheme.front())) return std::nullopt;
  for (char c : scheme) {
    if (!(IsAlpha(c) || IsDigit(c) || c == '+' || c == '-' || c == '.')) {
      return std::nullopt;
    }
  }
  if (!HostnameIsAuthority(hostname)) return std::nullopt;
  std::string origin;
  origin.reserve(scheme.size() + 3 + hostname.size());
  origin.append(scheme);
  origin.append("://");
  origin.append(hostname);
  return origin;
}

}  // namespace pagespeed
