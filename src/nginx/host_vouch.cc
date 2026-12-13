// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/nginx/host_vouch.h"

namespace pagespeed {

namespace {

char LowerAscii(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (LowerAscii(a[i]) != LowerAscii(b[i])) return false;
  }
  return true;
}

}  // namespace

std::string AuthorityHost(std::string_view authority) {
  std::string_view host = authority;
  if (!host.empty() && host.front() == '[') {
    size_t close = host.find(']');
    host = (close == std::string_view::npos) ? std::string_view()
                                             : host.substr(0, close + 1);
  } else {
    size_t colon = host.find(':');
    if (colon != std::string_view::npos) host = host.substr(0, colon);
  }
  std::string out;
  out.reserve(host.size());
  for (char c : host) out.push_back(LowerAscii(c));
  if (!out.empty() && out.back() == '.') out.pop_back();
  return out;
}

bool ServerNameMatchesHost(std::string_view server_name,
                           std::string_view host) {
  if (server_name.empty() || host.empty() || server_name == "_") return false;
  if (server_name.size() > 2 && server_name.substr(0, 2) == "*.") {
    // "*.example.com": at least one label before ".example.com".
    std::string_view suffix = server_name.substr(1);  // ".example.com"
    return host.size() > suffix.size() &&
           EqualsIgnoreCase(host.substr(host.size() - suffix.size()), suffix);
  }
  if (server_name.size() > 1 && server_name.front() == '.') {
    // ".example.com": example.com itself, or any name below it.
    std::string_view base = server_name.substr(1);
    if (EqualsIgnoreCase(host, base)) return true;
    return host.size() > server_name.size() &&
           EqualsIgnoreCase(host.substr(host.size() - server_name.size()),
                            server_name);
  }
  // A trailing wildcard ("www.example.*") names nothing: it matches the
  // prefix under any domain, including one the operator does not control.
  if (server_name.ends_with(".*")) return false;
  return EqualsIgnoreCase(server_name, host);
}

bool ServerNameCanVouch(std::string_view server_name) {
  return !server_name.empty() && server_name != "_" &&
         server_name.front() != '~' && !server_name.ends_with(".*");
}

bool VouchHostEntryIsValid(std::string_view entry, std::string* why) {
  auto refuse = [why](const char* reason) {
    if (why != nullptr) *why = reason;
    return false;
  };
  if (entry.empty()) return refuse("an empty name");
  if (entry.front() == '~') {
    return refuse("a regular expression never vouches; list the names");
  }
  if (entry == "_") return refuse("the catch-all name names no host");
  if (entry == "*" || entry.ends_with(".*") || entry.ends_with("*")) {
    return refuse("a trailing wildcard never vouches; list the names");
  }
  std::string_view name = entry;
  bool wildcard = false;
  if (name.starts_with("*.")) {
    name.remove_prefix(2);
    wildcard = true;
  } else if (name.front() == '.') {
    name.remove_prefix(1);
    wildcard = true;
  }
  if (name.empty() || name.front() == '.' ||
      name.find("..") != std::string_view::npos) {
    return refuse("not a host name");
  }
  if (!HostnameIsAuthority(name)) return refuse("not a host name");
  if (name.front() == '[') {
    if (wildcard) return refuse("a wildcard over an address is not a name");
    if (name.back() != ']') return refuse("a port does not belong here");
  } else if (name.find(':') != std::string_view::npos) {
    return refuse("a port does not belong here");
  }
  if (wildcard) {
    std::string_view base = name;
    if (base.back() == '.') base.remove_suffix(1);
    const size_t last_dot = base.rfind('.');
    if (last_dot == std::string_view::npos) {
      return refuse("a wildcard over a single label is not a name");
    }
    // A last label of digits only makes the name a dotted IPv4 address.
    const std::string_view last = base.substr(last_dot + 1);
    bool digits = !last.empty();
    for (char c : last) digits = digits && c >= '0' && c <= '9';
    if (digits) return refuse("a wildcard over an address is not a name");
  }
  return true;
}

bool HostAliasesName(
    const std::unordered_map<std::string, std::string>& host_aliases,
    std::string_view hostname) {
  if (hostname.empty()) return false;
  for (const auto& [alias, target] : host_aliases) {
    if (alias == hostname || target == hostname) return true;
  }
  return false;
}

}  // namespace pagespeed
